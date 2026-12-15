#include <cstring>
#include "test_util.hpp"
#include "recoverx/pdf.hpp"
#include "recoverx/report.hpp"
#include <gtest/gtest.h>
#include <sqlite3.h>
using namespace rx;
namespace fs = std::filesystem;

namespace {
// tiny strict JSON validator (objects, arrays, strings, numbers, literals)
struct JsonCheck {
  const std::string& s; std::size_t i = 0;
  explicit JsonCheck(const std::string& str) : s(str) {}
  void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r')) ++i; }
  bool str() {
    if (s[i] != '"') return false;
    for (++i; i < s.size(); ++i) {
      unsigned char c = static_cast<unsigned char>(s[i]);
      if (c == '"') { ++i; return true; }
      if (c < 0x20) return false;
      if (c == '\\') { ++i; if (i >= s.size()) return false; if (s[i] == 'u') i += 4; }
    }
    return false;
  }
  bool val() {
    ws();
    if (i >= s.size()) return false;
    if (s[i] == '{') {
      ++i; ws();
      if (s[i] == '}') { ++i; return true; }
      for (;;) { ws(); if (!str()) return false; ws(); if (s[i++] != ':') return false; if (!val()) return false; ws(); if (s[i] == ',') { ++i; continue; } if (s[i] == '}') { ++i; return true; } return false; }
    }
    if (s[i] == '[') {
      ++i; ws();
      if (s[i] == ']') { ++i; return true; }
      for (;;) { if (!val()) return false; ws(); if (s[i] == ',') { ++i; continue; } if (s[i] == ']') { ++i; return true; } return false; }
    }
    if (s[i] == '"') return str();
    for (auto lit : {"true", "false", "null"}) if (s.compare(i, std::strlen(lit), lit) == 0) { i += std::strlen(lit); return true; }
    std::size_t st = i;
    while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
    return i > st;
  }
  bool valid() { bool ok = val(); ws(); return ok && i == s.size(); }
};

std::unique_ptr<SessionStore> store(const std::string& n) {
  auto p = rxt::tmpPath(n + ".db");
  for (auto e : {"", "-wal", "-shm"}) fs::remove(p + e);
  return SessionStore::open(p);
}

Finding mk(std::uint64_t id, const std::string& name, bool orig = true) {
  Finding f; f.id = id; f.name = name; f.path = "Dir"; f.nameIsOriginal = orig; f.fileType = "jpg"; f.size = 1000 + id; f.sourceOffset = id * 4096;
  f.extents = {{f.sourceOffset, f.size}}; f.state = FileState::Deleted; f.completeness = Completeness::Uncertain; f.confidence = Confidence::Medium;
  f.method = Method::Metadata; return f;
}

std::string populate(SessionStore& s, std::size_t nFindings = 3) {
  auto id = s.createSession(SessionMode::Forensic, "Case laptop", "Dana Examiner", "CASE-9", "EV-42");
  s.setSource(id, "C:/evidence/disk.img", 41082880, std::string(64, 'c'));
  AcquireReport r; r.status = AcqStatus::CompleteWithErrors; r.startedAt = "2026-12-15T10:00:00Z"; r.finishedAt = "2026-12-15T10:02:00Z"; r.rangeEnd = 5000;
  r.bytesAcquired = 4488; r.bytesUnreadable = 512; r.sectorSize = 512; r.blockSize = 4096; r.imageSha256 = std::string(64, 'd'); r.totalRetries = 2;
  r.events.push_back({1024, 512, ErrorCode::IoError, 2, "2026-12-15T10:01:00Z", "unreadable after bounded retries"});
  s.recordAcquisition(id, r, "C:/out/disk.img", "C:/out/disk.img.rxmap", "retries=2");
  auto j = s.beginJob(id, "scan", "fs=on;carving=on");
  s.finishJob(j, "completed", "findings");
  std::vector<Finding> fs;
  for (std::size_t i = 1; i <= nFindings; ++i) fs.push_back(mk(i, "photo" + std::to_string(i) + ".jpg", i % 2));
  s.saveFindings(id, fs);
  ExportRecord er; er.findingId = 1; er.ok = true; er.outputPath = "D:/rec/photo1.jpg"; er.size = 1001; er.sha256 = std::string(64, 'e'); er.validation = "uncertain";
  s.recordExport(id, "D:/rec", er);
  s.addNote(id, "Seal intact on arrival", "Dana Examiner");
  return id;
}

// validates xref table offsets of a produced PDF
bool pdfStructureValid(const std::string& pdf, int* pages = nullptr) {
  if (pdf.rfind("%PDF-1.4", 0) != 0) return false;
  if (pdf.size() < 6 || pdf.compare(pdf.size() - 6, 6, "%%EOF\n") != 0) return false;
  auto sx = pdf.rfind("startxref\n");
  if (sx == std::string::npos) return false;
  std::size_t xrefOff = std::strtoull(pdf.c_str() + sx + 10, nullptr, 10);
  if (pdf.compare(xrefOff, 5, "xref\n") != 0) return false;
  std::size_t p = xrefOff + 5;
  std::size_t count = std::strtoull(pdf.c_str() + pdf.find(' ', p) + 1, nullptr, 10);
  p = pdf.find('\n', p) + 1;
  p += 20;                                              // skip free entry
  for (std::size_t n = 1; n < count; ++n, p += 20) {
    std::size_t off = std::strtoull(pdf.c_str() + p, nullptr, 10);
    std::string expect = std::to_string(n) + " 0 obj\n";
    if (pdf.compare(off, expect.size(), expect) != 0) return false;
  }
  auto c = pdf.find("/Count ");
  if (pages && c != std::string::npos) *pages = std::atoi(pdf.c_str() + c + 7);
  // stream lengths must match their /Length
  for (std::size_t at = 0; (at = pdf.find("/Length ", at)) != std::string::npos; ++at) {
    std::size_t len = std::strtoull(pdf.c_str() + at + 8, nullptr, 10);
    auto st = pdf.find("stream\n", at);
    if (pdf.compare(st + 7 + len, 9, "endstream") != 0) return false;
  }
  return true;
}
}  // namespace

// FR-REP-001
TEST(Pdf, ProducesStructurallyValidMultiPageDocument) {
  PdfDocument d("T", "footer");
  d.heading("Title");
  for (int i = 0; i < 200; ++i) d.paragraph("Line number " + std::to_string(i) + " with some words to fill the page.");
  int pages = 0;
  auto pdf = d.finish();
  EXPECT_TRUE(pdfStructureValid(pdf, &pages));
  EXPECT_GT(pages, 2);
  EXPECT_EQ(pages, d.pageCount());
  EXPECT_NE(pdf.find("Page 1 of " + std::to_string(pages)), std::string::npos);
  EXPECT_NE(pdf.find("Line number 199"), std::string::npos);
}
TEST(Pdf, EscapesAndSanitizesUntrustedText) {
  EXPECT_EQ(PdfDocument::escape("a(b)c\\d"), "a\\(b\\)c\\\\d");
  EXPECT_EQ(PdfDocument::sanitize("na\xC3\xAFve\x01 \xE2\x82\xAC"), "na?ve ?");
  PdfDocument d("T", "f");
  d.paragraph("evil) Tj /F1 99 Tf (injected \\ ( unbalanced");
  auto pdf = d.finish();
  EXPECT_TRUE(pdfStructureValid(pdf));
  EXPECT_NE(pdf.find("evil\\) Tj"), std::string::npos);   // parenthesis escaped => cannot break out of the string
}
TEST(Pdf, WrapsLongLinesWithinThePage) {
  PdfDocument d("T", "f");
  d.paragraph(std::string(400, 'x') + " " + std::string(400, 'y'));
  d.mono(std::string(500, 'z'));
  auto pdf = d.finish();
  EXPECT_TRUE(pdfStructureValid(pdf));
  // no single content line carries more characters than fit between the margins
  for (std::size_t at = 0; (at = pdf.find("Tm (", at)) != std::string::npos; ++at) {
    auto end = pdf.find(") Tj", at);
    EXPECT_LE(end - at - 4, 120u);
  }
}

// FR-REP-003 / FR-REP-004 / FR-REP-005
TEST(Report, PdfContainsRequiredSectionsFactsAndLimitations) {
  auto s = store("rep_pdf");
  auto id = populate(*s);
  auto d = collectReport(*s, id);
  ASSERT_TRUE(d);
  auto pdf = reportToPdf(*d);
  EXPECT_TRUE(pdfStructureValid(pdf));
  for (auto needle : {"Examination Report", id.c_str(), "Dana Examiner", "CASE-9", "EV-42", "C:/evidence/disk.img", "Bytes unreadable: 512", "[observed]", "[user-entered]",
                      "[derived]", "[inferred]", "Findings summary", "Audit trail", "Limitations", "Hash chain: intact", "photo1.jpg", "Seal intact"})
    EXPECT_NE(pdf.find(needle), std::string::npos) << needle;
  EXPECT_NE(pdf.find(std::string(64, 'd')), std::string::npos);               // image hash
  for (auto& l : reportLimitations()) EXPECT_NE(pdf.find(PdfDocument::escape(l.substr(0, 40))), std::string::npos) << l;
  EXPECT_NE(pdf.find("photo2.jpg *"), std::string::npos);                      // inferred names are marked
  EXPECT_EQ(pdf.find("photo1.jpg *"), std::string::npos);
}
TEST(Report, PdfStatesWhenAuditTrailWasTamperedWith) {
  auto s = store("rep_tamper");
  auto id = populate(*s);
  sqlite3_exec(s->handle(), "DROP TRIGGER audit_no_update", nullptr, nullptr, nullptr);
  sqlite3_exec(s->handle(), "UPDATE audit_events SET details='forged' WHERE seq=2", nullptr, nullptr, nullptr);
  auto d = collectReport(*s, id);
  EXPECT_EQ(d->auditBrokenAt, 2u);
  EXPECT_NE(reportToPdf(*d).find("BROKEN at event 2"), std::string::npos);
  auto json = reportToJson(*d);
  EXPECT_NE(json.find("\"auditChainIntact\":false"), std::string::npos);
  EXPECT_NE(json.find("\"auditChainBrokenAtSeq\":2"), std::string::npos);
}
TEST(Report, PdfTruncatesLargeFindingListsAndSaysSo) {
  auto s = store("rep_big");
  auto id = populate(*s, 50);
  auto d = collectReport(*s, id);
  PdfOptions o; o.maxFindingRows = 10;
  auto pdf = reportToPdf(*d, o);
  EXPECT_NE(pdf.find("40 more findings are in the JSON and CSV exports"), std::string::npos);
  EXPECT_TRUE(pdfStructureValid(pdf));
}
TEST(Report, UnavailableFieldsAreMarkedNotInvented) {
  auto s = store("rep_empty");
  auto id = s->createSession(SessionMode::Recovery, "", "", "");
  auto pdf = reportToPdf(*collectReport(*s, id));
  EXPECT_NE(pdf.find("\\(unavailable\\)"), std::string::npos);   // parentheses are escaped inside PDF strings
  EXPECT_NE(pdf.find("No acquisition was performed"), std::string::npos);
  EXPECT_NE(pdf.find("No files were exported"), std::string::npos);
  EXPECT_FALSE(collectReport(*s, "missing").has_value());
}

// FR-REP-002
TEST(Report, JsonIsValidAndCarriesProvenanceAndAllFindings) {
  auto s = store("rep_json");
  auto id = populate(*s, 30);
  auto d = collectReport(*s, id);
  auto json = reportToJson(*d);
  JsonCheck c(json);
  EXPECT_TRUE(c.valid()) << "invalid JSON near offset " << c.i;
  for (auto k : {"\"schema\":\"recoverx.report/1\"", "\"fieldBasis\"", "\"acquisitions\"", "\"findings\"", "\"auditTrail\"", "\"limitations\"", "\"auditChainIntact\":true",
                 "\"nameBasis\":\"inferred\"", "\"nameBasis\":\"observed\"", "\"coverage\"", "\"totalFindings\":30"})
    EXPECT_NE(json.find(k), std::string::npos) << k;
  std::size_t n = 0;
  for (std::size_t at = 0; (at = json.find("\"scanMethod\"", at)) != std::string::npos; ++at) ++n;
  EXPECT_EQ(n, 30u);
}
TEST(Report, JsonEscapesHostileNamesFromUntrustedMedia) {
  auto s = store("rep_json2");
  auto id = s->createSession(SessionMode::Recovery, "t", "", "");
  auto f = mk(1, "quote\" back\\slash\nnewline\x01.txt");
  s->saveFindings(id, {f});
  auto json = reportToJson(*collectReport(*s, id));
  EXPECT_TRUE(JsonCheck(json).valid());
}
TEST(Csv, QuotingAndFormulaInjectionNeutralised) {
  EXPECT_EQ(csvEscape("plain"), "plain");
  EXPECT_EQ(csvEscape("a,b"), "\"a,b\"");
  EXPECT_EQ(csvEscape("say \"hi\""), "\"say \"\"hi\"\"\"");
  EXPECT_EQ(csvEscape("line1\nline2"), "\"line1\nline2\"");
  EXPECT_EQ(csvEscape("=cmd|' /C calc'!A0"), "'=cmd|' /C calc'!A0");     // not executable as a spreadsheet formula
  EXPECT_EQ(csvEscape("+1+1"), "'+1+1");
  EXPECT_EQ(csvEscape("@SUM(A1)"), "'@SUM(A1)");
  EXPECT_EQ(csvEscape("-2+3"), "'-2+3");
}
TEST(Csv, FindingsExportHasHeaderAndOneRowPerFinding) {
  std::vector<Finding> v = {mk(1, "a.jpg"), mk(2, "=HYPERLINK(\"http://x\")", false), mk(3, "c,d.jpg")};
  auto csv = findingsToCsv(v);
  EXPECT_EQ(csv.rfind("id,method,state,completeness", 0), 0u);
  std::size_t lines = 0;
  for (char ch : csv) if (ch == '\n') ++lines;
  EXPECT_EQ(lines, 4u);
  EXPECT_NE(csv.find("'=HYPERLINK"), std::string::npos);
  EXPECT_NE(csv.find("\"c,d.jpg\""), std::string::npos);
  EXPECT_NE(csv.find(",inferred,"), std::string::npos);
}
TEST(Report, FileWritesNeverOverwrite) {
  auto p = rxt::tmpPath("rep_out.json");
  fs::remove(p);
  std::string err;
  ASSERT_TRUE(writeFileExclusive(p, "one", &err)) << err;
  EXPECT_FALSE(writeFileExclusive(p, "two", &err));
  EXPECT_EQ(rxt::readFile(p), rx::Bytes({'o', 'n', 'e'}));
}
