#include "carve_fixtures.hpp"
#include "recoverx/reconstruct.hpp"
#include "recoverx/scan.hpp"
#include <cstdio>
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

namespace {
struct Frag { Bytes file; std::size_t headerOff, tailOff, splitBytes; };

// Places `file` on a noise disk as two fragments: first `splitClusters` clusters at headerOff, remainder after a gap.
Bytes fragmentOnDisk(const Bytes& file, std::size_t headerOff, std::size_t splitClusters, std::size_t gapClusters, Frag& out, std::uint32_t seed) {
  const std::size_t cs = 512;
  std::vector<Placed> pl;
  std::size_t split = splitClusters * cs;
  Bytes first(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(split));
  Bytes rest(file.begin() + static_cast<std::ptrdiff_t>(split), file.end());
  std::size_t tailOff = headerOff + split + gapClusters * cs;
  pl.push_back({headerOff, first});
  pl.push_back({tailOff, rest});
  out = {file, headerOff, tailOff, split};
  return buildDisk(tailOff + rest.size() + 64 * cs, pl, seed);
}
}  // namespace

// FR-FRG-001/004/006
TEST(Reconstruct, JoinsTwoFragmentPngAndVerifiesWithChunkCrcs) {
  auto png = makePng(40, 30, 9000, 3);
  Frag f;
  auto disk = fragmentOnDisk(png, 4096, 10, 25, f, 11);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 4096, "png");
  ASSERT_FALSE(r.candidates.empty()) << r.note;
  auto& c = r.candidates[0];
  ASSERT_EQ(c.extents.size(), 2u);
  EXPECT_EQ(c.extents[0].sourceOffset, 4096u);
  EXPECT_EQ(c.extents[1].sourceOffset, f.tailOff);               // exact provenance map
  Finding fd; fd.extents = c.extents;
  Bytes got; readFinding(src, fd, got);
  EXPECT_EQ(got, png);                                           // byte-exact
  EXPECT_EQ(c.completeness, Completeness::Complete);
  EXPECT_NE(c.confidence, Confidence::High);                     // reconstruction is never claimed as High
  EXPECT_FALSE(c.rationale.empty());
}
TEST(Reconstruct, JoinsTwoFragmentZip) {
  auto zip = makeZip({{"a.txt", pattern(3000, 5)}, {"b.bin", pattern(4000, 6)}});
  Frag f;
  auto disk = fragmentOnDisk(zip, 2048, 6, 12, f, 12);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 2048, "zip");
  ASSERT_FALSE(r.candidates.empty()) << r.note;
  Finding fd; fd.extents = r.candidates[0].extents;
  Bytes got; readFinding(src, fd, got);
  EXPECT_EQ(got, zip);
}
// the first version of this check accepted a join where noise stood in for the missing data
TEST(Reconstruct, ZipJoinsAreVerifiedByEntryDataNotJustLayout) {
  auto zip = makeZip({{"a.txt", pattern(3000, 5)}, {"b.bin", pattern(4000, 6)}});
  Frag f;
  auto disk = fragmentOnDisk(zip, 2048, 6, 12, f, 12);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 2048, "zip");
  ASSERT_EQ(r.candidates.size(), 1u);                       // exactly the true join, no layout-only impostors
  EXPECT_EQ(r.candidates[0].extents[0].length, f.splitBytes);
  EXPECT_EQ(r.candidates[0].extents[1].sourceOffset, f.tailOff);
}
TEST(Reconstruct, ZipWithCompressedEntriesIsRefusedBecauseItCannotBeVerified) {
  auto zip = makeDocx(3);
  // mark every entry as deflated (method 8) in both local headers and the central directory
  for (std::size_t i = 0; i + 4 < zip.size(); ++i) {
    if (std::memcmp(&zip[i], "PK\x03\x04", 4) == 0) zip[i + 8] = 8;
    if (std::memcmp(&zip[i], "PK\x01\x02", 4) == 0) zip[i + 10] = 8;
  }
  Frag f;
  auto disk = fragmentOnDisk(zip, 2048, 4, 10, f, 13);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 2048, "docx");
  EXPECT_TRUE(r.candidates.empty());
  EXPECT_NE(r.note.find("cannot be checked"), std::string::npos);
}
TEST(Reconstruct, ContiguousFilesAreNotTouched) {
  auto png = makePng(10, 10, 3000);
  std::vector<Placed> pl = {{1024, png}};
  auto disk = buildDisk(16384, pl);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 1024, "png");
  EXPECT_TRUE(r.candidates.empty());
  EXPECT_NE(r.note.find("already complete"), std::string::npos);
}

// honesty requirements (FR-FRG-005, SRS 2.3): never produce plausible fakes
TEST(Reconstruct, TruncatedOrThreeFragmentFilesYieldNoClaim) {
  auto png = makePng(40, 30, 9000, 4);
  Bytes cut(png.begin(), png.begin() + 4000);                   // overwritten: the rest is simply gone
  std::vector<Placed> pl = {{2048, cut}};
  auto disk = buildDisk(60000, pl, 21);
  MemorySource s1(disk);
  EXPECT_TRUE(reconstructBifragment(s1, 2048, "png").candidates.empty());
  // three fragments: the two-fragment model cannot be verified, so nothing is claimed
  const std::size_t cs = 512;
  std::size_t a = 6 * cs, b = 6 * cs;
  Bytes p1(png.begin(), png.begin() + static_cast<std::ptrdiff_t>(a)), p2(png.begin() + static_cast<std::ptrdiff_t>(a), png.begin() + static_cast<std::ptrdiff_t>(a + b)),
      p3(png.begin() + static_cast<std::ptrdiff_t>(a + b), png.end());
  std::vector<Placed> pl3 = {{4096, p1}, {4096 + a + 20 * cs, p2}, {4096 + a + 20 * cs + b + 15 * cs, p3}};
  auto disk3 = buildDisk(80000, pl3, 22);
  MemorySource s3(disk3);
  EXPECT_TRUE(reconstructBifragment(s3, 4096, "png").candidates.empty());
}
TEST(Reconstruct, UnsupportedFormatsAreRefusedExplicitly) {
  auto jpg = makeJpeg(5000);
  std::vector<Placed> pl = {{0, jpg}};
  auto disk = buildDisk(16384, pl);
  MemorySource src(disk);
  auto r = reconstructBifragment(src, 0, "jpeg");
  EXPECT_FALSE(r.supported);
  EXPECT_TRUE(r.candidates.empty());
  EXPECT_FALSE(r.note.empty());
  EXPECT_FALSE(reconstructionSupported("mp4"));
}
TEST(Reconstruct, AttemptBudgetIsHonoured) {
  auto png = makePng(40, 30, 9000, 3);
  Frag f;
  auto disk = fragmentOnDisk(png, 4096, 10, 25, f, 11);
  MemorySource src(disk);
  ReconOptions o; o.maxAttempts = 5;
  auto r = reconstructBifragment(src, 4096, "png", o);
  EXPECT_LE(r.attempts, 5u);
}

// Section 13.5: evaluation against a transparent baseline on a labelled corpus
TEST(Reconstruct, EvaluationAgainstContiguousCarvingBaseline) {
  struct Case { Bytes file; std::string type; std::size_t split, gap; std::size_t off; };
  std::vector<Case> corpus;
  std::uint32_t x = 17;
  auto rnd = [&](std::uint32_t m) { x = x * 1664525u + 1013904223u; return (x >> 8) % m; };
  for (int i = 0; i < 24; ++i) {
    auto png = makePng(20 + i, 20 + i, 5000 + std::size_t(rnd(6000)), std::uint32_t(100 + i));
    std::size_t clusters = (png.size() + 511) / 512;
    corpus.push_back({png, "png", 2 + rnd(std::uint32_t(clusters - 4)), 1 + rnd(60), 512 * (2 + rnd(20))});
  }
  for (int i = 0; i < 8; ++i) {
    auto zip = makeZip({{"f1.bin", pattern(2500 + std::size_t(rnd(3000)), std::uint32_t(200 + i))}, {"f2.bin", pattern(2000, std::uint32_t(300 + i))}});
    std::size_t clusters = (zip.size() + 511) / 512;
    corpus.push_back({zip, "zip", 2 + rnd(std::uint32_t(clusters - 4)), 1 + rnd(60), 512 * (2 + rnd(20))});
  }
  int baselineExact = 0, reconExact = 0, falsePositives = 0, attempts = 0;
  for (auto& c : corpus) {
    Frag f;
    auto disk = fragmentOnDisk(c.file, c.off, c.split, c.gap, f, 300u + std::uint32_t(attempts));
    MemorySource src(disk);
    // baseline: what contiguous carving returns
    CarveOptions co; co.types = {c.type};
    auto base = carve(src, co);
    for (auto& b : base.findings)
      if (b.sourceOffset == c.off && b.completeness == Completeness::Complete) {
        Bytes got; readFinding(src, b, got);
        if (got == c.file) ++baselineExact;
      }
    auto r = reconstructBifragment(src, c.off, c.type);
    attempts += int(r.attempts);
    bool exact = false;
    for (auto& cand : r.candidates) {
      Finding fd; fd.extents = cand.extents;
      Bytes got; readFinding(src, fd, got);
      if (got == c.file) exact = true; else ++falsePositives;
    }
    if (exact) ++reconExact;
  }
  const double n = double(corpus.size());
  std::printf("[reconstruct eval] files=%zu baselineExact=%.1f%% reconstructExact=%.1f%% falseCandidates=%d attempts=%d\n", corpus.size(),
              100.0 * baselineExact / n, 100.0 * reconExact / n, falsePositives, attempts);
  EXPECT_LE(baselineExact, 1);                                   // the baseline cannot recover fragmented files
  EXPECT_GE(reconExact, int(corpus.size()) - 2);                 // the experimental method recovers nearly all
  EXPECT_EQ(falsePositives, 0);                                  // and never emits a verified-but-wrong file in this corpus
}

// integration: opt-in only, flagged experimental, original partial candidate retained
TEST(Reconstruct, ScanIntegrationIsOptInAndLabelled) {
  auto png = makePng(40, 30, 8000, 8);
  Frag f;
  auto disk = fragmentOnDisk(png, 8192, 9, 20, f, 31);
  auto src = std::make_shared<MemorySource>(disk);
  ScanOptions off;
  off.partitions = false; off.filesystems = false;
  auto r0 = scanSource(src, off);
  for (auto& x : r0.findings) EXPECT_NE(x.method, Method::Reconstruction);
  ScanOptions on = off; on.reconstruct = true;
  auto r1 = scanSource(src, on);
  const Finding* rec = nullptr; const Finding* partial = nullptr;
  for (auto& x : r1.findings) { if (x.method == Method::Reconstruction) rec = &x; if (x.method == Method::Carving && x.completeness == Completeness::Partial) partial = &x; }
  ASSERT_TRUE(rec);
  ASSERT_TRUE(partial);                                          // the honest partial result is kept alongside
  EXPECT_EQ(rec->scanMethod, "reconstruct:bifragment");
  EXPECT_EQ(rec->extents.size(), 2u);
  bool experimental = false;
  for (auto& w : rec->warnings) if (w.find("EXPERIMENTAL") != std::string::npos) experimental = true;
  EXPECT_TRUE(experimental);
  EXPECT_EQ(rec->size, png.size());
  Bytes got; readFinding(*src, *rec, got);
  EXPECT_EQ(got, png);
}
