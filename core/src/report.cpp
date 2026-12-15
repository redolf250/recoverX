#include "recoverx/report.hpp"
#include "recoverx/json.hpp"
#include "recoverx/pdf.hpp"
#include <algorithm>
#include <cstdio>
#include <map>

namespace rx {

const std::vector<std::string>& reportLimitations() {
  static const std::vector<std::string> v = {
      "A hash verifies byte identity for the stated scope only; it does not by itself prove the truth or completeness of an acquisition.",
      "Software read-only access is not equivalent to a hardware write blocker. Use a hardware write blocker for evidence where possible.",
      "Unreadable ranges are stored as zero bytes in the image file; the acquisition map and this report are authoritative about which bytes were read.",
      "Confidence labels are evidence-based estimates, not calibrated probabilities. 'High' means strong structural evidence, not guaranteed semantic correctness.",
      "Files recovered by content carving have no original names, folders or timestamps; names shown for them are generated.",
      "For deleted files the filesystem erases the allocation chain; recovery assumes contiguous storage and is labelled uncertain.",
      "Metadata recovery is implemented for FAT32 only; other filesystems are identified and searched by content carving.",
      "Deleted data may be unrecoverable (overwritten, securely erased, SSD TRIM). RecoverX does not bypass encryption.",
      "This report does not replace examiner procedure and cannot guarantee admissibility.",
  };
  return v;
}

std::optional<ReportData> collectReport(const SessionStore& store, const std::string& id) {
  auto s = store.session(id);
  if (!s) return std::nullopt;
  ReportData d;
  d.session = *s;
  d.jobs = store.jobs(id);
  d.acquisitions = store.acquisitions(id);
  d.findings = store.loadFindings(id);
  d.exports = store.exports(id);
  d.audit = store.auditTrail(id);
  d.auditBrokenAt = store.verifyAuditChain(id);
  d.generatedAt = utcNowIso();
  d.generator = std::string("RecoverX ") + s->engineVersion;
  return d;
}

namespace {
double coverage(const AcquisitionRecord& a) {
  auto t = a.bytesAcquired + a.bytesUnreadable + a.bytesPending;
  return t ? double(a.bytesAcquired) / double(t) : 0.0;
}
std::string human(std::uint64_t n) {
  char b[40];
  const char* u[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  double v = double(n); int i = 0;
  while (v >= 1024 && i < 4) { v /= 1024; ++i; }
  if (i == 0) std::snprintf(b, sizeof b, "%llu B", (unsigned long long)n); else std::snprintf(b, sizeof b, "%.2f %s", v, u[i]);
  return b;
}
std::map<std::string, int> countBy(const std::vector<Finding>& fs, std::string (*key)(const Finding&)) {
  std::map<std::string, int> m;
  for (auto& f : fs) ++m[key(f)];
  return m;
}
}  // namespace

// ---------------- JSON ----------------
std::string reportToJson(const ReportData& d) {
  JsonWriter j;
  j.beginObject();
  j.kv("schema", "recoverx.report/1").kv("generated", d.generatedAt).kv("generator", d.generator);
  j.key("session").beginObject()
      .kv("id", d.session.id).kv("mode", toString(d.session.mode)).kv("status", d.session.status).kv("created", d.session.createdAt).kv("updated", d.session.updatedAt)
      .kv("engineVersion", d.session.engineVersion).kv("signaturePack", d.session.signaturePack).kv("schemaVersion", d.session.schemaVersion)
      .key("userEntered").beginObject().kv("title", d.session.title).kv("operator", d.session.operatorName).kv("caseId", d.session.caseId)
      .kv("evidenceId", d.session.evidenceId).kv("notes", d.session.notes).endObject()
      .key("source").beginObject().kv("identity", d.session.sourceIdentity).kv("sizeBytes", d.session.sourceSize).kv("sha256AtStart", d.session.sourceSha256).endObject()
      .kv("retentionLock", d.session.retentionLock)
      .endObject();
  j.key("fieldBasis").beginObject()
      .kv("userEntered", "title, operator, caseId, evidenceId, notes")
      .kv("observed", "source identity and size, hashes, timestamps, error offsets, acquisition byte counts, audit events")
      .kv("derived", "coverage, finding counts, summaries")
      .kv("inferred", "reconstructed file names/paths, contiguity assumptions for deleted files, confidence labels")
      .endObject();
  j.key("acquisitions").beginArray();
  for (auto& a : d.acquisitions) {
    j.beginObject().kv("status", a.status).kv("started", a.startedAt).kv("finished", a.finishedAt).kv("image", a.imagePath).kv("map", a.mapPath)
        .kv("rangeBegin", a.rangeBegin).kv("rangeEnd", a.rangeEnd).kv("sectorSize", static_cast<std::uint64_t>(a.sectorSize)).kv("blockSize", static_cast<std::uint64_t>(a.blockSize))
        .kv("bytesAcquired", a.bytesAcquired).kv("bytesUnreadable", a.bytesUnreadable).kv("bytesPending", a.bytesPending).kv("retries", a.totalRetries)
        .kv("coverage", coverage(a)).kv("imageSha256", a.imageSha256).kv("sourceStreamSha256", a.sourceStreamSha256).kv("settings", a.settings);
    j.key("warnings").beginArray(); for (auto& w : a.warnings) j.value(w); j.endArray();
    j.key("errors").beginArray();
    for (auto& e : a.events) j.beginObject().kv("offset", a.rangeBegin + e.offset).kv("length", e.length).kv("code", toString(e.code)).kv("retries", static_cast<std::uint64_t>(e.retries)).kv("timestamp", e.timestamp).kv("note", e.note).endObject();
    j.endArray().endObject();
  }
  j.endArray();
  j.key("jobs").beginArray();
  for (auto& jb : d.jobs) j.beginObject().kv("type", jb.type).kv("parameters", jb.parameters).kv("status", jb.status).kv("started", jb.startedAt).kv("finished", jb.finishedAt).kv("summary", jb.summary).endObject();
  j.endArray();
  j.key("summary").beginObject().kv("totalFindings", static_cast<std::uint64_t>(d.findings.size()));
  j.key("byMethod").beginObject(); for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.method)); })) j.kv(k, v); j.endObject();
  j.key("byState").beginObject(); for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.state)); })) j.kv(k, v); j.endObject();
  j.key("byCompleteness").beginObject(); for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.completeness)); })) j.kv(k, v); j.endObject();
  j.key("byConfidence").beginObject(); for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.confidence)); })) j.kv(k, v); j.endObject();
  j.endObject();
  j.key("findings").beginArray();
  for (auto& f : d.findings) {
    j.beginObject().kv("id", f.id).kv("method", toString(f.method)).kv("state", toString(f.state)).kv("completeness", toString(f.completeness))
        .kv("confidence", toString(f.confidence)).kv("name", f.name).kv("path", f.path).kv("nameBasis", f.nameIsOriginal ? "observed" : "inferred")
        .kv("pathBasis", f.pathIsOriginal ? "observed" : "inferred").kv("type", f.fileType).kv("mime", f.mimeType).kv("sizeBytes", f.size)
        .kv("sourceOffset", f.sourceOffset).kv("modified", f.modified).kv("scanMethod", f.scanMethod).kv("signaturePack", f.signaturePack)
        .kv("rationale", f.rationale).kv("containedIn", f.containedIn).kv("duplicateOf", f.duplicateOf).kv("sha256", f.sha256);
    j.key("extents").beginArray(); for (auto& e : f.extents) j.beginObject().kv("offset", e.sourceOffset).kv("length", e.length).endObject(); j.endArray();
    j.key("warnings").beginArray(); for (auto& w : f.warnings) j.value(w); j.endArray();
    j.endObject();
  }
  j.endArray();
  j.key("exports").beginArray();
  for (auto& x : d.exports) {
    j.beginObject().kv("findingId", x.record.findingId).kv("ok", x.record.ok).kv("destination", x.destination).kv("path", x.record.outputPath).kv("sizeBytes", x.record.size)
        .kv("sha256", x.record.sha256).kv("timestamp", x.timestamp).kv("validation", x.record.validation).kv("confidence", x.record.confidence).kv("error", x.record.error);
    j.key("unreadableRanges").beginArray(); for (auto& g : x.record.gaps) j.beginObject().kv("offset", g.offset).kv("length", g.length).kv("code", toString(g.code)).endObject(); j.endArray();
    j.endObject();
  }
  j.endArray();
  j.key("auditChainIntact").value(d.auditBrokenAt == 0);
  if (d.auditBrokenAt) j.kv("auditChainBrokenAtSeq", d.auditBrokenAt);
  j.key("auditTrail").beginArray();
  for (auto& e : d.audit)
    j.beginObject().kv("seq", e.seq).kv("timestamp", e.timestamp).kv("actor", e.actor).kv("origin", toString(e.origin)).kv("action", e.action).kv("object", e.object)
        .kv("result", e.result).kv("details", e.details).kv("hash", e.hash).endObject();
  j.endArray();
  j.key("limitations").beginArray(); for (auto& l : reportLimitations()) j.value(l); j.endArray();
  j.endObject();
  return j.str();
}

// ---------------- CSV ----------------
std::string csvEscape(const std::string& in) {
  std::string cell = in;
  // spreadsheet formula injection: names and paths come from untrusted media
  if (!cell.empty() && (cell[0] == '=' || cell[0] == '+' || cell[0] == '-' || cell[0] == '@' || cell[0] == '\t' || cell[0] == '\r')) cell = "'" + cell;
  bool quote = cell.find_first_of(",\"\r\n") != std::string::npos;
  if (!quote) return cell;
  std::string o = "\"";
  for (char c : cell) { if (c == '"') o += '"'; o += c; }
  return o + "\"";
}

std::string findingsToCsv(const std::vector<Finding>& fs) {
  std::string out = "id,method,state,completeness,confidence,name,path,name_basis,type,size_bytes,source_offset,modified,scan_method,signature_pack,contained_in,duplicate_of,sha256,rationale,warnings\r\n";
  for (auto& f : fs) {
    std::string w;
    for (auto& x : f.warnings) { if (!w.empty()) w += " | "; w += x; }
    std::string row[] = {std::to_string(f.id), toString(f.method), toString(f.state), toString(f.completeness), toString(f.confidence), f.name, f.path,
                         f.nameIsOriginal ? "observed" : "inferred", f.fileType, std::to_string(f.size), std::to_string(f.sourceOffset), f.modified, f.scanMethod,
                         f.signaturePack, std::to_string(f.containedIn), std::to_string(f.duplicateOf), f.sha256, f.rationale, w};
    for (std::size_t i = 0; i < std::size(row); ++i) { if (i) out += ','; out += csvEscape(row[i]); }
    out += "\r\n";
  }
  return out;
}

// ---------------- PDF ----------------
std::string reportToPdf(const ReportData& d, const PdfOptions& opt) {
  const auto& s = d.session;
  PdfDocument pdf("RecoverX report " + s.id, "RecoverX report  |  session " + s.id + "  |  generated " + d.generatedAt);
  pdf.heading("RecoverX Examination Report", 1);
  pdf.keyValue("Session", s.id);
  pdf.keyValue("Mode", s.mode == SessionMode::Forensic ? "Forensic Mode" : "Recovery Mode", "observed");
  pdf.keyValue("Status", s.status, "observed");
  pdf.keyValue("Report generated", d.generatedAt, "observed");
  pdf.keyValue("Generated by", d.generator, "observed");
  pdf.paragraph("Each value below is labelled with its basis: [user-entered] typed by the examiner, [observed] measured or recorded by the tool, [derived] computed from observed values, [inferred] a best-effort conclusion that may be wrong.");

  pdf.heading("1. Case details", 2);
  pdf.keyValue("Title", s.title, "user-entered");
  pdf.keyValue("Examiner / operator", s.operatorName, "user-entered");
  pdf.keyValue("Case identifier", s.caseId, "user-entered");
  pdf.keyValue("Evidence identifier", s.evidenceId, "user-entered");
  pdf.keyValue("Session created", s.createdAt, "observed");
  pdf.keyValue("Last updated", s.updatedAt, "observed");
  pdf.keyValue("Retention lock", s.retentionLock ? "on" : "off", "observed");
  if (!s.notes.empty()) { pdf.paragraph("Notes [user-entered]:"); pdf.mono(s.notes); }

  pdf.heading("2. Source", 2);
  pdf.keyValue("Identity", s.sourceIdentity, "observed");
  pdf.keyValue("Size", s.sourceSize ? human(s.sourceSize) + " (" + std::to_string(s.sourceSize) + " bytes)" : "", "observed");
  pdf.keyValue("SHA-256 of source image at session start", s.sourceSha256, s.sourceSha256.empty() ? "" : "observed");
  pdf.keyValue("Engine version", s.engineVersion, "observed");
  pdf.keyValue("Signature pack", s.signaturePack, "observed");

  pdf.heading("3. Acquisition", 2);
  if (d.acquisitions.empty()) pdf.paragraph("No acquisition was performed in this session.");
  int n = 0;
  for (auto& a : d.acquisitions) {
    pdf.heading("Acquisition " + std::to_string(++n), 3);
    pdf.keyValue("Status", a.status, "observed");
    pdf.keyValue("Started / finished", a.startedAt + " / " + a.finishedAt, "observed");
    pdf.keyValue("Image file", a.imagePath, "observed");
    pdf.keyValue("Scope", "bytes " + std::to_string(a.rangeBegin) + " to " + std::to_string(a.rangeEnd), "observed");
    pdf.keyValue("Sector size / block size", std::to_string(a.sectorSize) + " / " + std::to_string(a.blockSize), "observed");
    pdf.keyValue("Settings", a.settings, "observed");
    pdf.keyValue("Bytes acquired", std::to_string(a.bytesAcquired), "observed");
    pdf.keyValue("Bytes unreadable", std::to_string(a.bytesUnreadable), "observed");
    pdf.keyValue("Bytes not attempted", std::to_string(a.bytesPending), "observed");
    char cov[32]; std::snprintf(cov, sizeof cov, "%.4f%%", coverage(a) * 100.0);
    pdf.keyValue("Coverage", cov, "derived");
    pdf.keyValue("Retries performed", std::to_string(a.totalRetries), "observed");
    pdf.keyValue("SHA-256 of image file", a.imageSha256, "observed");
    pdf.keyValue("SHA-256 of source stream", a.sourceStreamSha256.empty() ? "" : a.sourceStreamSha256, a.sourceStreamSha256.empty() ? "" : "observed");
    for (auto& w : a.warnings) pdf.paragraph("Warning: " + w);
    if (!a.events.empty()) {
      pdf.paragraph("Read errors (exact locations, relative to the start of the scope):");
      std::vector<std::vector<std::string>> rows;
      for (auto& e : a.events) rows.push_back({std::to_string(a.rangeBegin + e.offset), std::to_string(e.length), toString(e.code), std::to_string(e.retries), e.note});
      pdf.table({"offset", "length", "error", "retries", "note"}, rows, {14, 10, 14, 7, 40});
    }
  }

  pdf.heading("4. Methods and settings", 2);
  if (d.jobs.empty()) pdf.paragraph("No scan jobs were recorded.");
  for (auto& j : d.jobs) {
    pdf.keyValue(j.type, j.status + "; started " + j.startedAt + "; finished " + j.finishedAt, "observed");
    if (!j.parameters.empty()) pdf.keyValue("  parameters", j.parameters, "observed");
    if (!j.summary.empty()) pdf.keyValue("  result", j.summary, "derived");
  }

  pdf.heading("5. Findings summary", 2);
  pdf.keyValue("Total findings", std::to_string(d.findings.size()), "derived");
  for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.completeness)); })) pdf.keyValue("  " + k, std::to_string(v), "derived");
  for (auto& [k, v] : countBy(d.findings, [](const Finding& f) { return std::string(toString(f.method)); })) pdf.keyValue("  method " + k, std::to_string(v), "derived");
  if (!d.findings.empty()) {
    std::vector<std::vector<std::string>> rows;
    std::size_t shown = std::min(opt.maxFindingRows, d.findings.size());
    for (std::size_t i = 0; i < shown; ++i) {
      auto& f = d.findings[i];
      rows.push_back({std::to_string(f.id), (f.path.empty() ? f.name : f.path + "/" + f.name) + (f.nameIsOriginal ? "" : " *"), f.fileType, std::to_string(f.size),
                      std::to_string(f.sourceOffset), toString(f.state), toString(f.completeness), toString(f.confidence)});
    }
    pdf.spacer(1);
    pdf.table({"id", "name  (* = name inferred)", "type", "size", "offset", "state", "complete", "conf"}, rows, {4, 34, 5, 9, 11, 9, 10, 7});
    if (shown < d.findings.size()) pdf.paragraph("... " + std::to_string(d.findings.size() - shown) + " more findings are in the JSON and CSV exports.");
  }

  pdf.heading("6. Recovered files", 2);
  if (d.exports.empty()) pdf.paragraph("No files were exported in this session.");
  else {
    std::vector<std::vector<std::string>> rows;
    for (auto& x : d.exports) rows.push_back({std::to_string(x.record.findingId), x.record.ok ? x.record.validation : "FAILED", std::to_string(x.record.size), x.record.sha256.substr(0, 16), x.record.outputPath});
    pdf.table({"finding", "validation", "size", "sha256 (first 16)", "output"}, rows, {8, 11, 9, 17, 46});
    for (auto& x : d.exports) if (!x.record.gaps.empty()) pdf.paragraph("Finding " + std::to_string(x.record.findingId) + " contains " + std::to_string(x.record.gaps.size()) + " unreadable range(s) stored as zeros.");
  }

  pdf.heading("7. Audit trail", 2);
  pdf.keyValue("Hash chain", d.auditBrokenAt == 0 ? "intact: every event links to the previous one" : "BROKEN at event " + std::to_string(d.auditBrokenAt) + " - the trail was altered after it was written", "derived");
  {
    std::vector<std::vector<std::string>> rows;
    std::size_t shown = std::min(opt.maxAuditRows, d.audit.size());
    for (std::size_t i = 0; i < shown; ++i) {
      auto& e = d.audit[i];
      rows.push_back({std::to_string(e.seq), e.timestamp, e.actor, toString(e.origin), e.action, e.result});
    }
    pdf.table({"#", "time (UTC)", "actor", "origin", "action", "result"}, rows, {4, 20, 14, 8, 24, 8});
    if (shown < d.audit.size()) pdf.paragraph("... " + std::to_string(d.audit.size() - shown) + " further events are in the JSON export.");
  }

  pdf.heading("8. Limitations", 2);
  for (auto& l : reportLimitations()) pdf.paragraph("- " + l);
  return pdf.finish();
}

bool writeFileExclusive(const std::string& path, const std::string& bytes, std::string* err) {
  std::FILE* f = std::fopen(path.c_str(), "wbx");
  if (!f) { if (err) *err = "cannot create '" + path + "' (does it already exist?)"; return false; }
  bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  ok = (std::fclose(f) == 0) && ok;
  if (!ok && err) *err = "write failed";
  return ok;
}

}  // namespace rx
