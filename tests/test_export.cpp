#include "carve_fixtures.hpp"
#include "fat_builder.hpp"
#include "test_util.hpp"
#include "recoverx/carver.hpp"
#include "recoverx/exporter.hpp"
#include "recoverx/fat32.hpp"
#include "recoverx/sha256.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;
namespace fs = std::filesystem;

namespace {
std::string freshDir(const std::string& n) {
  auto p = fs::path(rxt::tmpPath(n));
  fs::remove_all(p);
  return p.generic_string();
}
Finding mk(std::uint64_t id, const std::string& name, const std::string& path, std::uint64_t off, std::uint64_t len) {
  Finding f; f.id = id; f.name = name; f.path = path; f.size = len; f.sourceOffset = off; f.extents = {{off, len}};
  f.method = Method::Metadata; f.completeness = Completeness::Complete; f.confidence = Confidence::High; f.state = FileState::Allocated;
  return f;
}
}  // namespace

// FR-EXP-005
TEST(Sanitize, NeutralizesTraversalReservedAndControlNames) {
  EXPECT_EQ(sanitizeFileName("../../evil.txt"), ".._.._evil.txt");
  EXPECT_EQ(sanitizeFileName("a/b\\c:d*e?.txt"), "a_b_c_d_e_.txt");
  EXPECT_EQ(sanitizeFileName(".."), "unnamed");
  EXPECT_EQ(sanitizeFileName(""), "unnamed");
  EXPECT_EQ(sanitizeFileName("CON"), "_CON");
  EXPECT_EQ(sanitizeFileName("nul.txt"), "_nul.txt");
  EXPECT_EQ(sanitizeFileName("trailing. . "), "trailing");
  EXPECT_EQ(sanitizeFileName(std::string("ctl\x01\x1f.bin")), "ctl__.bin");
  EXPECT_LE(sanitizeFileName(std::string(500, 'a') + ".docx").size(), 200u);
  EXPECT_NE(sanitizeFileName(std::string(500, 'a') + ".docx").find(".docx"), std::string::npos);
}

// FR-EXP-004
TEST(Destination, RefusesSourceAndSourceVolume) {
  auto src = rxt::tmpPath("dest_src.img");
  rxt::writeFile(src, pattern(100));
  EXPECT_FALSE(checkDestination(src, src).ok);
  EXPECT_FALSE(checkDestination("", src).ok);
  EXPECT_FALSE(checkDestination("E:/recovered", "\\\\.\\E:").ok);
  auto ok = checkDestination(freshDir("dest_ok"), src);
  EXPECT_TRUE(ok.ok) << ok.error;
  auto phys = checkDestination(freshDir("dest_phys"), "\\\\.\\PhysicalDrive1");
  EXPECT_TRUE(phys.ok);
  EXPECT_FALSE(phys.warnings.empty());                 // cannot prove separation => warns
  auto big = checkDestination(freshDir("dest_big"), src, ~0ull / 2);
  EXPECT_FALSE(big.ok);                                // insufficient space is reported, not attempted
}

// FR-EXP-003/005/006/007
TEST(Export, OnlySelectedFilesAreWrittenWithManifest) {
  Bytes disk = pattern(8192, 3);
  MemorySource src(disk);
  std::vector<Finding> fs_ = {mk(1, "a.bin", "docs", 0, 1000), mk(2, "b.bin", "docs", 1000, 2000), mk(3, "c.bin", "", 3000, 500)};
  ExportOptions o; o.destDir = freshDir("exp1"); o.sourceIdentity = "memory";
  auto r = exportFindings(src, fs_, {1, 3}, o);
  ASSERT_TRUE(r.ok) << r.error;
  ASSERT_EQ(r.records.size(), 2u);
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "docs" / "a.bin"));
  EXPECT_FALSE(fs::exists(fs::path(o.destDir) / "docs" / "b.bin"));
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "c.bin"));
  EXPECT_EQ(rxt::readFile((fs::path(o.destDir) / "docs" / "a.bin").string()), Bytes(disk.begin(), disk.begin() + 1000));
  EXPECT_EQ(r.records[0].sha256, Sha256::hashHex(ByteSpan(disk.data(), 1000)));
  EXPECT_EQ(r.records[0].validation, "complete");
  // manifest matches the files
  ASSERT_FALSE(r.manifestPath.empty());
  auto m = rxt::readFile(r.manifestPath);
  std::string ms(m.begin(), m.end());
  EXPECT_NE(ms.find(r.records[0].sha256), std::string::npos);
  EXPECT_NE(ms.find("\"validation\":\"complete\""), std::string::npos);
}
TEST(Export, CollisionsAreResolvedDeterministicallyAndNeverOverwrite) {
  Bytes disk = pattern(4096, 4);
  MemorySource src(disk);
  ExportOptions o; o.destDir = freshDir("exp2"); o.sourceIdentity = "memory";
  fs::create_directories(o.destDir);
  Bytes precious = pattern(77, 9);
  rxt::writeFile((fs::path(o.destDir) / "same.txt").string(), precious);        // pre-existing user file
  std::vector<Finding> fs_ = {mk(1, "same.txt", "", 0, 100), mk(2, "same.txt", "", 100, 100), mk(3, "same.txt", "", 200, 100)};
  auto r = exportFindings(src, fs_, {1, 2, 3}, o);
  ASSERT_TRUE(r.ok);
  EXPECT_EQ(rxt::readFile((fs::path(o.destDir) / "same.txt").string()), precious);   // untouched
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "same (1).txt"));
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "same (2).txt"));
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "same (3).txt"));
  EXPECT_TRUE(r.records[0].renamedForCollision);
  // same input twice => same deterministic names, still without overwriting
  auto r2 = exportFindings(src, fs_, {1}, o);
  EXPECT_TRUE(fs::exists(fs::path(o.destDir) / "same (4).txt"));
  (void)r2;
}
TEST(Export, HostilePathsCannotEscapeDestination) {
  Bytes disk = pattern(2048, 5);
  MemorySource src(disk);
  auto base = freshDir("exp3");
  ExportOptions o; o.destDir = base + "/out"; o.sourceIdentity = "memory";
  std::vector<Finding> fs_ = {mk(1, "../../escape.txt", "../../../up/../deeper", 0, 64), mk(2, "C:\\windows\\x.exe", "/abs/path", 64, 64)};
  auto r = exportFindings(src, fs_, {1, 2}, o);
  ASSERT_TRUE(r.ok);
  for (auto& rec : r.records) {
    ASSERT_TRUE(rec.ok) << rec.error;
    auto rel = fs::relative(fs::weakly_canonical(fs::path(rec.outputPath)), fs::weakly_canonical(fs::path(o.destDir)));
    EXPECT_NE(*rel.begin(), "..") << rec.outputPath;
  }
  EXPECT_FALSE(fs::exists(fs::path(base) / "escape.txt"));
  EXPECT_FALSE(fs::exists(fs::path(base).parent_path() / "escape.txt"));
}
TEST(Export, UnreadableBytesAreFlaggedPartialNotSilentlyValid) {
  Bytes disk = pattern(8192, 6);
  auto fi = std::make_shared<FaultInjectingSource>(std::make_shared<MemorySource>(disk));
  fi->addFault({1024, 1536, ErrorCode::IoError, 0, 0});
  auto f = mk(1, "damaged.bin", "", 0, 4096);
  ExportOptions o; o.destDir = freshDir("exp4"); o.sourceIdentity = "memory";
  auto r = exportFindings(*fi, {f}, {1}, o);
  ASSERT_TRUE(r.ok);
  ASSERT_EQ(r.records.size(), 1u);
  EXPECT_EQ(r.records[0].validation, "partial");       // overrides the finding's "complete"
  ASSERT_EQ(r.records[0].gaps.size(), 1u);
  EXPECT_EQ(r.records[0].gaps[0].offset, 1024u);
  EXPECT_EQ(r.records[0].gaps[0].length, 512u);
  auto out = rxt::readFile(r.records[0].outputPath);
  EXPECT_TRUE(std::equal(out.begin(), out.begin() + 1024, disk.begin()));
  EXPECT_TRUE(std::equal(out.begin() + 1536, out.end(), disk.begin() + 1536));
}
TEST(Export, RefusesSameDestinationAsSource) {
  auto src = rxt::tmpPath("exp5.img");
  rxt::writeFile(src, pattern(100));
  MemorySource m(pattern(100));
  ExportOptions o; o.destDir = src; o.sourceIdentity = src;
  auto r = exportFindings(m, {mk(1, "a", "", 0, 10)}, {1}, o);
  EXPECT_FALSE(r.ok);
  EXPECT_TRUE(r.records.empty());
}

// end-to-end: FAT32 deleted file -> export -> identical bytes
TEST(Export, DeletedFatFileRecoveredByteForByte) {
  Fat32Builder b;
  auto data = pattern(3333, 21);
  FileRef d;
  auto sub = b.mkdir(2, "PICS", &d, "Pictures");
  auto ref = b.addFile(sub, "TRIP~1", "JPG", data, "Trip.jpg");
  b.remove(ref);
  MemorySource src(b.img);
  auto an = analyzeFat32(src);
  std::uint64_t id = 0;
  for (auto& f : an.findings) if (f.name == "Trip.jpg") id = f.id;
  ASSERT_NE(id, 0u);
  ExportOptions o; o.destDir = freshDir("exp6"); o.sourceIdentity = "memory";
  auto r = exportFindings(src, an.findings, {id}, o);
  ASSERT_TRUE(r.ok);
  ASSERT_TRUE(r.records[0].ok);
  EXPECT_EQ(rxt::readFile((fs::path(o.destDir) / "Pictures" / "Trip.jpg").string()), data);
  EXPECT_EQ(r.records[0].validation, "uncertain");     // contiguity assumption is carried into the manifest
}
TEST(Export, CarvedFilesGoToTypeFolders) {
  auto png = makePng(8, 8, 900);
  std::vector<Placed> pl = {{1024, png}};
  auto disk = buildDisk(8192, pl);
  MemorySource src(disk);
  auto c = carve(src);
  ASSERT_EQ(c.findings.size(), 1u);
  ExportOptions o; o.destDir = freshDir("exp7"); o.sourceIdentity = "memory";
  auto r = exportFindings(src, c.findings, {c.findings[0].id}, o);
  ASSERT_TRUE(r.records[0].ok);
  EXPECT_EQ(rxt::readFile(r.records[0].outputPath), png);
  EXPECT_NE(r.records[0].outputPath.find("/carved/png/"), std::string::npos);
}

// FR-EXP-001
TEST(Preview, ImagesDimensionsTextAndBinaryNeverExecute) {
  auto jpg = makeJpeg(500, 320, 200), png = makePng(33, 22, 400);
  Bytes txt; str(txt, "Hello, recovered world!\nSecond line.\n");
  Bytes script; str(script, "#!/bin/sh\nrm -rf /\n");
  Bytes bin = pattern(300, 77);
  Bytes disk;
  std::vector<Finding> fs_;
  auto add = [&](const Bytes& d, const char* n) {
    Finding f = mk(fs_.size() + 1, n, "", disk.size(), d.size());
    disk.insert(disk.end(), d.begin(), d.end());
    fs_.push_back(f);
  };
  add(jpg, "a.jpg"); add(png, "b.png"); add(txt, "c.txt"); add(script, "d.sh"); add(bin, "e.bin");
  MemorySource src(disk);
  auto pj = previewFinding(src, fs_[0]);
  EXPECT_EQ(pj.kind, "image"); EXPECT_EQ(pj.width, 320u); EXPECT_EQ(pj.height, 200u);
  auto pp = previewFinding(src, fs_[1]);
  EXPECT_EQ(pp.kind, "image"); EXPECT_EQ(pp.width, 33u); EXPECT_EQ(pp.height, 22u);
  auto pt = previewFinding(src, fs_[2]);
  EXPECT_EQ(pt.kind, "text"); EXPECT_NE(pt.textHead.find("recovered world"), std::string::npos);
  auto ps = previewFinding(src, fs_[3]);
  EXPECT_EQ(ps.kind, "text");                          // shown inertly as text, never run
  EXPECT_FALSE(ps.executedContent);
  EXPECT_EQ(previewFinding(src, fs_[4]).kind, "binary");
  EXPECT_FALSE(pj.hexHead.empty());
  fs_[0].completeness = Completeness::Partial;
  EXPECT_TRUE(previewFinding(src, fs_[0]).partial);
}

// FR-EXP-002
TEST(Findings, FilterAndSort) {
  std::vector<Finding> v = {mk(1, "b.jpg", "x", 300, 10), mk(2, "a.png", "x", 100, 500), mk(3, "C.jpg", "y", 200, 50)};
  v[0].fileType = "jpg"; v[1].fileType = "png"; v[2].fileType = "jpg";
  v[2].method = Method::Carving; v[2].state = FileState::Carved;
  FindingFilter f1; f1.fileTypes = {"jpg"};
  EXPECT_EQ(filterFindings(v, f1).size(), 2u);
  FindingFilter f2; f2.minSize = 20; f2.maxSize = 100;
  ASSERT_EQ(filterFindings(v, f2).size(), 1u);
  EXPECT_EQ(filterFindings(v, f2)[0].id, 3u);
  FindingFilter f3; f3.nameContains = "c.J"; EXPECT_EQ(filterFindings(v, f3).size(), 1u);
  FindingFilter f4; f4.method = Method::Carving; EXPECT_EQ(filterFindings(v, f4).size(), 1u);
  FindingFilter f5; f5.srcBegin = 150; f5.srcEnd = 301; EXPECT_EQ(filterFindings(v, f5).size(), 2u);
  sortFindings(v, SortKey::Size, false);
  EXPECT_EQ(v[0].id, 2u);
  sortFindings(v, SortKey::SourceOffset, true);
  EXPECT_EQ(v[0].id, 2u); EXPECT_EQ(v[2].id, 1u);
  sortFindings(v, SortKey::Name, true);
  EXPECT_EQ(fullPath(v[0]), "x/a.png");
}
