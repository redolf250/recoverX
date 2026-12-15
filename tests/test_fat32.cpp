#include "fat_builder.hpp"
#include "test_util.hpp"
#include "recoverx/fat32.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

namespace {
const Finding* find(const Fat32Result& r, const std::string& path, const std::string& name) {
  for (auto& f : r.findings) if (f.path == path && f.name == name) return &f;
  return nullptr;
}
Bytes content(IBlockSource& s, const Finding& f) { Bytes b; readFinding(s, f, b); return b; }
}  // namespace

// FR-FS-002 / FR-FS-005: allocated files with exact extents
TEST(Fat32, AllocatedFilesContiguousAndFragmented) {
  Fat32Builder b;
  auto d1 = pattern(5000, 1), d2 = pattern(3000, 2);
  b.addFile(2, "A", "TXT", d1);
  b.addFile(2, "FRAG", "BIN", d2, "", true);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  ASSERT_TRUE(r.ok) << r.error;
  EXPECT_EQ(r.identity.type, FsType::Fat32);
  auto a = find(r, "", "A.TXT");
  ASSERT_TRUE(a);
  EXPECT_EQ(a->state, FileState::Allocated);
  EXPECT_EQ(a->completeness, Completeness::Complete);
  EXPECT_EQ(a->confidence, Confidence::High);
  EXPECT_EQ(content(src, *a), d1);
  EXPECT_EQ(a->modified, "2026-12-15T10:20:30");
  auto f = find(r, "", "FRAG.BIN");
  ASSERT_TRUE(f);
  EXPECT_GT(f->extents.size(), 1u);                 // fragmented chain followed via the FAT
  EXPECT_EQ(content(src, *f), d2);
}
TEST(Fat32, LongNamesAndSubdirectoryPaths) {
  Fat32Builder b;
  FileRef dref;
  auto sub = b.mkdir(2, "DOCS", &dref, "My Documents");
  auto data = pattern(900, 3);
  b.addFile(sub, "REPORT~1", "DOC", data, "Quarterly Report 2026.doc");
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  ASSERT_TRUE(r.ok);
  auto f = find(r, "My Documents", "Quarterly Report 2026.doc");
  ASSERT_TRUE(f) << "findings=" << r.findings.size();
  EXPECT_TRUE(f->nameIsOriginal);
  EXPECT_TRUE(f->pathIsOriginal);
  EXPECT_EQ(content(src, *f), data);
}
TEST(Fat32, EmptyFile) {
  Fat32Builder b;
  b.addFile(2, "EMPTY", "TXT", {});
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  auto f = find(r, "", "EMPTY.TXT");
  ASSERT_TRUE(f);
  EXPECT_EQ(f->size, 0u);
  EXPECT_EQ(f->completeness, Completeness::Complete);
}

// FR-FS-003 / FR-FS-004
TEST(Fat32, DeletedFileWithLongNameRecoveredWithOriginalName) {
  Fat32Builder b;
  auto data = pattern(2000, 4);
  auto ref = b.addFile(2, "HOLIDA~1", "JPG", data, "Holiday Photo.jpg");
  b.addFile(2, "KEEP", "TXT", pattern(100, 9));
  b.remove(ref);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  ASSERT_TRUE(r.ok);
  auto f = find(r, "", "Holiday Photo.jpg");
  ASSERT_TRUE(f) << "not found";
  EXPECT_EQ(f->state, FileState::Deleted);
  EXPECT_TRUE(f->nameIsOriginal);                      // verified through the LFN checksum
  EXPECT_EQ(f->sourceOffset, b.clusterOffset(ref.chain[0]));
  EXPECT_EQ(content(src, *f), data);
  EXPECT_EQ(f->completeness, Completeness::Uncertain); // contiguity is an assumption, never "complete"
  EXPECT_EQ(f->confidence, Confidence::Medium);
  bool warned = false;
  for (auto& w : f->warnings) if (w.find("FAT chain was erased") != std::string::npos) warned = true;
  EXPECT_TRUE(warned);
}
TEST(Fat32, DeletedShortNameFirstCharIsInferredNotOriginal) {
  Fat32Builder b;
  auto data = pattern(700, 5);
  auto ref = b.addFile(2, "SECRET", "DAT", data);
  b.remove(ref);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  auto f = find(r, "", "_ECRET.DAT");
  ASSERT_TRUE(f);
  EXPECT_FALSE(f->nameIsOriginal);                     // UI/report must distinguish inferred names
  EXPECT_EQ(content(src, *f), data);
}
TEST(Fat32, DeletedFileWithReallocatedClustersIsPartialLow) {
  Fat32Builder b;
  auto data = pattern(2048, 6);
  auto ref = b.addFile(2, "OLD", "BIN", data);
  b.remove(ref);
  b.overwriteCluster(ref.chain[1], 0xAA);              // a newer file reused cluster #2
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  auto f = find(r, "", "_LD.BIN");
  ASSERT_TRUE(f);
  EXPECT_EQ(f->completeness, Completeness::Partial);
  EXPECT_EQ(f->confidence, Confidence::Low);
  EXPECT_FALSE(f->warnings.empty());
}
TEST(Fat32, DeletedFragmentedFileIsNeverClaimedHighConfidence) {
  Fat32Builder b;
  auto data = pattern(512 * 8, 7);
  auto ref = b.addFile(2, "FRAG", "ISO", data, "", true);
  b.remove(ref);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  auto f = find(r, "", "_RAG.ISO");
  ASSERT_TRUE(f);
  EXPECT_NE(f->confidence, Confidence::High);
  EXPECT_NE(f->completeness, Completeness::Complete);
}
TEST(Fat32, DeletedDirectoryContentsKeepOriginalPath) {
  Fat32Builder b;
  FileRef dref;
  auto sub = b.mkdir(2, "WORK", &dref);
  auto data = pattern(600, 8);
  auto fref = b.addFile(sub, "NOTES", "TXT", data);
  b.remove(fref);
  b.remove(dref);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  const Finding* f = nullptr;
  for (auto& x : r.findings) if (x.name == "_OTES.TXT") f = &x;
  ASSERT_TRUE(f);
  EXPECT_EQ(f->path, "_ORK");
  EXPECT_EQ(content(src, *f), data);
  EXPECT_FALSE(f->pathIsOriginal);                     // one path component was inferred
}

// FR-FS-006 / NFR-REL-001
TEST(Fat32, DirectoryLoopDoesNotHang) {
  Fat32Builder b;
  FileRef d;
  auto sub = b.mkdir(2, "LOOP", &d);
  b.addEntry(sub, Fat32Builder::mk83("BACK", ""), "", true, sub, 0);   // points to itself
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  EXPECT_TRUE(r.ok);
  EXPECT_FALSE(r.warnings.empty());
}
TEST(Fat32, InvalidStartClusterProducesLowConfidenceFinding) {
  Fat32Builder b;
  b.addEntry(2, Fat32Builder::mk83("BAD", "BIN"), "", false, 0x0FFFFF00, 4096);
  MemorySource src(b.img);
  auto r = analyzeFat32(src);
  auto f = find(r, "", "BAD.BIN");
  ASSERT_TRUE(f);
  EXPECT_EQ(f->confidence, Confidence::Low);
  EXPECT_TRUE(f->extents.empty());
}
TEST(Fat32, RejectsNonFat32) {
  MemorySource src(Bytes(1 << 20, 0));
  auto r = analyzeFat32(src);
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.error.empty());
}
TEST(Fat32, MutationFuzzNeverCrashesOrReadsOutOfBounds) {
  Fat32Builder b;
  FileRef d;
  auto sub = b.mkdir(2, "SUB", &d);
  for (int i = 0; i < 8; ++i) b.addFile(sub, "F" + std::to_string(i), "DAT", pattern(300 + i * 200, std::uint32_t(i)), "file number " + std::to_string(i) + ".dat");
  auto ref = b.addFile(2, "GONE", "BIN", pattern(1500, 11));
  b.remove(ref);
  std::uint32_t x = 99;
  for (int it = 0; it < 300; ++it) {
    Bytes img = b.img;
    for (int k = 0; k < 12; ++k) {
      x = x * 1664525u + 1013904223u;
      std::size_t region = (x >> 28) & 3;
      std::size_t pos = region == 0 ? (x >> 8) % 512 : region == 1 ? 32 * 512 + (x >> 8) % 4096 : b.dataStart + (x >> 8) % 8192;
      img[pos % img.size()] = std::uint8_t(x >> 3);
    }
    auto base = std::make_shared<MemorySource>(img);
    Fat32Options o; o.maxDirEntries = 4096;
    auto r = analyzeFat32(*base, o);
    for (auto& f : r.findings)
      for (auto& e : f.extents) EXPECT_LE(e.sourceOffset + e.length, img.size() + 1) << "iteration " << it;
  }
}

// Offsets are absolute when the volume lives inside a bigger image (partition)
TEST(Fat32, BaseOffsetMakesExtentsAbsoluteWithinDisk) {
  Fat32Builder b;
  auto data = pattern(1200, 12);
  b.addFile(2, "IN", "BIN", data);
  Bytes disk(1024 * 1024 + b.img.size(), 0);
  std::copy(b.img.begin(), b.img.end(), disk.begin() + 1024 * 1024);
  auto whole = std::make_shared<MemorySource>(disk);
  auto part = BoundedRegion::make(whole, 1024 * 1024, b.img.size());
  Fat32Options o; o.baseOffset = 1024 * 1024;
  auto r = analyzeFat32(*part, o);
  auto f = find(r, "", "IN.BIN");
  ASSERT_TRUE(f);
  EXPECT_GE(f->sourceOffset, 1024u * 1024);
  EXPECT_EQ(content(*whole, *f), data);                // readable straight from the whole-disk source
}
