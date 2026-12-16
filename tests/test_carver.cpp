#include "carve_fixtures.hpp"
#include "test_util.hpp"
#include "recoverx/carver.hpp"
#include "recoverx/sha256.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

namespace {
const Finding* at(const CarveResult& r, std::uint64_t off) {
  for (auto& f : r.findings) if (f.sourceOffset == off) return &f;
  return nullptr;
}
Bytes content(IBlockSource& s, const Finding& f) { Bytes b; readFinding(s, f, b); return b; }
}  // namespace

// FR-CAR-001/002/003/007: each supported type found at the exact offset with the exact length
TEST(Carver, FindsAllSupportedTypesWithExactBoundaries) {
  auto jpg = makeJpeg(3000), png = makePng(40, 30, 2500), pdf = makePdf(4000), docx = makeDocx(), mp4 = makeMp4(6000);
  std::vector<Placed> pl = {{4096, jpg}, {20480, png}, {40960, pdf}, {70656, docx}, {100352, mp4}};
  auto disk = buildDisk(160 * 1024, pl);
  MemorySource src(disk);
  auto r = carve(src);
  EXPECT_EQ(r.signaturePack, "rx-builtin-1.0");
  struct Case { std::size_t off; const Bytes* d; const char* type; };
  for (auto c : {Case{4096, &jpg, "jpeg"}, {20480, &png, "png"}, {40960, &pdf, "pdf"}, {70656, &docx, "docx"}, {100352, &mp4, "mp4"}}) {
    auto f = at(r, c.off);
    ASSERT_TRUE(f) << c.type;
    EXPECT_EQ(f->fileType, c.type);
    EXPECT_EQ(f->size, c.d->size()) << c.type;
    EXPECT_EQ(f->completeness, Completeness::Complete) << c.type;
    EXPECT_EQ(f->method, Method::Carving);
    EXPECT_EQ(f->signaturePack, "rx-builtin-1.0");
    EXPECT_FALSE(f->rationale.empty());
    EXPECT_EQ(f->scanMethod, std::string("carve:") + (std::string(c.type) == "docx" ? "zip" : c.type));
    EXPECT_EQ(content(src, *f), *c.d) << c.type;
    EXPECT_FALSE(f->nameIsOriginal);
  }
  EXPECT_EQ(r.findings.size(), 5u);                    // and nothing else
}
TEST(Carver, ZipFamilyClassification) {
  auto docx = makeDocx(), zip = makeZip({{"a.txt", pattern(100)}});
  auto xlsx = makeZip({{"[Content_Types].xml", pattern(50)}, {"xl/workbook.xml", pattern(80)}});
  std::vector<Placed> pl = {{0, docx}, {8192, zip}, {16384, xlsx}};
  auto disk = buildDisk(32 * 1024, pl);
  MemorySource src(disk);
  auto r = carve(src);
  EXPECT_EQ(at(r, 0)->fileType, "docx");
  EXPECT_EQ(at(r, 8192)->fileType, "zip");
  EXPECT_EQ(at(r, 16384)->fileType, "xlsx");
  EXPECT_EQ(at(r, 0)->mimeType, "application/vnd.openxmlformats-officedocument.wordprocessingml.document");
}
TEST(Carver, ZipWithCommentLengthIsRespected) {
  auto z = makeZip({{"x.bin", pattern(300)}}, "hello comment");
  std::vector<Placed> pl = {{512, z}};
  auto disk = buildDisk(8192, pl);
  MemorySource src(disk);
  auto r = carve(src);
  ASSERT_TRUE(at(r, 512));
  EXPECT_EQ(at(r, 512)->size, z.size());
}

// FR-CAR-004: truncated candidates are never reported as complete
TEST(Carver, TruncatedFilesArePartial) {
  struct T { Bytes full; const char* type; std::size_t keep; };
  auto jpg = makeJpeg(4000), png = makePng(10, 10, 4000), pdf = makePdf(4000);
  for (auto& t : {T{jpg, "jpeg", jpg.size() - 1200}, T{png, "png", png.size() - 1500}, T{pdf, "pdf", pdf.size() - 80}}) {
    Bytes trunc(t.full.begin(), t.full.begin() + std::ptrdiff_t(t.keep));
    // the truncated file is followed by noise (the end of the disk), as after real overwrite/deletion
    std::vector<Placed> pl = {{0, trunc}};
    auto disk = buildDisk(16384, pl);
    MemorySource src(disk);
    auto r = carve(src);
    auto f = at(r, 0);
    if (std::string(t.type) == "pdf") {
      // no %%EOF in the truncated file => partial
    }
    ASSERT_TRUE(f) << t.type;
    EXPECT_NE(f->completeness, Completeness::Complete) << t.type;
    EXPECT_NE(f->confidence, Confidence::High) << t.type;
    EXPECT_FALSE(f->warnings.empty()) << t.type;
  }
}
// A truncated MP4 followed by unrelated data is indistinguishable from a valid box (documented limit);
// when the data genuinely ends inside the box it must be reported partial.
TEST(Carver, Mp4CutOffAtEndOfSourceIsPartial) {
  auto mp4 = makeMp4(8000);
  Bytes cut(mp4.begin(), mp4.end() - 3000);
  MemorySource src(cut);
  auto r = carve(src);
  ASSERT_TRUE(at(r, 0));
  EXPECT_EQ(at(r, 0)->completeness, Completeness::Partial);
  EXPECT_EQ(at(r, 0)->size, cut.size());
  EXPECT_FALSE(at(r, 0)->warnings.empty());
}
// Regression: an unrecognised top-level box type (e.g. "prft", common in real phone/camera
// recordings) must not truncate an otherwise-complete MP4 - the carver must skip it and keep
// walking, picking up genuine trailing media (here, a second fragment) rather than silently
// dropping it while still reporting the (now too-short) candidate as Complete/High confidence.
TEST(Carver, Mp4WithUnknownBoxTypeIncludesTrailingFragment) {
  auto mp4 = makeMp4WithUnknownBoxAndTrailingFragment(8000, 5000);
  std::vector<Placed> pl = {{0, mp4}};
  auto disk = buildDisk(32768, pl);
  MemorySource src(disk);
  auto r = carve(src);
  auto f = at(r, 0);
  ASSERT_TRUE(f);
  EXPECT_EQ(f->completeness, Completeness::Complete) << f->rationale;
  EXPECT_EQ(f->confidence, Confidence::High);
  EXPECT_EQ(f->size, mp4.size());                 // must include the trailing fragment, not stop before "prft"
  Bytes got;
  readFinding(src, *f, got);
  EXPECT_EQ(got, mp4);
}
// The loosened box-type check (any printable-ASCII fourcc, not a fixed whitelist) must still stop
// at genuine non-box binary garbage rather than trying to "walk" through it.
TEST(Carver, Mp4StopsAtNonBoxGarbageAfterValidBoxes) {
  auto mp4 = makeMp4(4000);
  std::vector<Placed> pl = {{0, mp4}};
  auto disk = buildDisk(16384, pl);
  // overwrite everything after the valid mp4 with non-ASCII-fourcc binary noise
  auto noise = entropyNoFF(disk.size() - mp4.size(), 55);
  std::copy(noise.begin(), noise.end(), disk.begin() + std::ptrdiff_t(mp4.size()));
  MemorySource src(disk);
  auto r = carve(src);
  auto f = at(r, 0);
  ASSERT_TRUE(f);
  EXPECT_EQ(f->completeness, Completeness::Complete);
  EXPECT_EQ(f->size, mp4.size());                 // stops exactly at the real end, doesn't wander into noise
}
TEST(Carver, PngWithCorruptedChunkIsPartial) {
  auto png = makePng(16, 16, 3000);
  png[8 + 8 + 13 + 4 + 8 + 100] ^= 0xFF;     // flip a byte inside IDAT data => CRC mismatch
  std::vector<Placed> pl = {{0, png}};
  auto disk = buildDisk(8192, pl);
  MemorySource src(disk);
  auto r = carve(src);
  ASSERT_TRUE(at(r, 0));
  EXPECT_EQ(at(r, 0)->completeness, Completeness::Partial);
  EXPECT_LT(at(r, 0)->size, png.size());
}

// negative tests: signatures alone are not enough
TEST(Carver, NoiseAndBareHeadersAreNotReported) {
  std::vector<Placed> pl;
  pl.push_back({512, {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10}});                      // JPEG magic, no structure
  pl.push_back({2048, {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 5}});   // PNG magic, bad IHDR
  pl.push_back({4096, {'%', 'P', 'D', 'F', '-', '9', '.', '9'}});                   // bad version
  pl.push_back({6144, {'P', 'K', 3, 4, 0, 0, 0, 0}});                               // zip magic only
  auto disk = buildDisk(16384, pl);
  MemorySource src(disk);
  EXPECT_TRUE(carve(src).findings.empty());
}
TEST(Carver, MalformedInputNeverCrashes) {
  auto jpg = makeJpeg(2000), png = makePng(8, 8, 1500), z = makeDocx(), mp4 = makeMp4(2000), pdf = makePdf(900);
  std::vector<Placed> pl = {{0, jpg}, {4096, png}, {8192, z}, {12288, mp4}, {16384, pdf}};
  auto base = buildDisk(24576, pl);
  std::uint32_t x = 5;
  for (int it = 0; it < 300; ++it) {
    Bytes d = base;
    for (int k = 0; k < 10; ++k) { x = x * 1664525u + 1013904223u; d[(x >> 8) % d.size()] = std::uint8_t(x >> 4); }
    MemorySource src(d);
    auto r = carve(src);
    for (auto& f : r.findings) for (auto& e : f.extents) EXPECT_LE(e.sourceOffset + e.length, d.size());
  }
}

// FR-CAR-006: filters
TEST(Carver, FiltersByTypeRangeAndMaxSize) {
  auto jpg = makeJpeg(3000), png = makePng(8, 8, 2000);
  std::vector<Placed> pl = {{0, jpg}, {8192, png}, {16384, jpg}};
  auto disk = buildDisk(32 * 1024, pl);
  MemorySource src(disk);
  CarveOptions o; o.types = {"png"};
  auto r1 = carve(src, o);
  ASSERT_EQ(r1.findings.size(), 1u);
  EXPECT_EQ(r1.findings[0].fileType, "png");
  CarveOptions o2; o2.rangeBegin = 4096; o2.rangeEnd = 20000;
  auto r2 = carve(src, o2);
  EXPECT_EQ(r2.findings.size(), 2u);                    // png + second jpeg, not the first
  CarveOptions o3; o3.maxCandidateSize = 1000;
  for (auto& f : carve(src, o3).findings) { EXPECT_LE(f.size, 1000u); EXPECT_NE(f.completeness, Completeness::Complete); }
}

// buffer-boundary: headers that straddle read windows must still be found (SRS 10.4)
TEST(Carver, FindsFilesAcrossWindowBoundaries) {
  auto png = makePng(8, 8, 1800);
  std::vector<Placed> pl = {{4096 - 512, png}};
  auto disk = buildDisk(16384, pl);
  MemorySource src(disk);
  CarveOptions o; o.window = 4096;
  auto r = carve(src, o);
  ASSERT_TRUE(at(r, 4096 - 512));
  EXPECT_EQ(at(r, 4096 - 512)->size, png.size());
  // header ending exactly at the window edge
  std::vector<Placed> pl2 = {{4096 - 4, makeMp4(1000)}};
  CarveOptions o2; o2.window = 4096; o2.alignment = 1;
  auto disk2 = buildDisk(16384, pl2);
  MemorySource src2(disk2);
  EXPECT_TRUE(at(carve(src2, o2), 4096 - 4));
}
TEST(Carver, UnalignedFileFoundOnlyWithByteAlignment) {
  auto png = makePng(8, 8, 600);
  std::vector<Placed> pl = {{1000, png}};
  auto disk = buildDisk(8192, pl);
  MemorySource src(disk);
  EXPECT_TRUE(carve(src).findings.empty());
  CarveOptions o; o.alignment = 1;
  EXPECT_TRUE(at(carve(src, o), 1000));
}

// FR-CAR-005
TEST(Carver, NestedAndDuplicateCandidatesAreFlagged) {
  auto inner = makePng(8, 8, 700, 3);
  auto zip = makeZip({{"inner.png", inner}, {"readme.txt", pattern(200)}});
  auto png2 = inner;                                   // identical copy elsewhere
  std::vector<Placed> pl = {{0, zip}, {16384, png2}};
  auto disk = buildDisk(32768, pl);
  MemorySource src(disk);
  CarveOptions o; o.alignment = 1;
  auto r = carve(src, o);
  markOverlaps(r.findings);
  const Finding* z = at(r, 0); const Finding* nested = nullptr;
  for (auto& f : r.findings) if (f.fileType == "png" && f.sourceOffset < 16384) nested = &f;
  ASSERT_TRUE(z); ASSERT_TRUE(nested);
  EXPECT_EQ(nested->containedIn, z->id);
  markDuplicates(src, r.findings);
  const Finding* copy = at(r, 16384);
  ASSERT_TRUE(copy);
  EXPECT_NE(copy->duplicateOf, 0u);
  EXPECT_EQ(copy->sha256, Sha256::hashHex(inner));
}

// fault handling: unreadable ranges are skipped, reported, never zero-filled into candidates
TEST(Carver, UnreadableRangesAreReportedAndSkipped) {
  auto jpg = makeJpeg(3000), png = makePng(8, 8, 1000);
  std::vector<Placed> pl = {{0, jpg}, {8192, png}, {16384, jpg}};
  auto disk = buildDisk(32768, pl);
  auto fi = std::make_shared<FaultInjectingSource>(std::make_shared<MemorySource>(disk));
  fi->addFault({8192, 8704, ErrorCode::IoError, 0, 0});    // the PNG header sector is unreadable
  auto r = carve(*fi);
  EXPECT_FALSE(at(r, 8192));                               // header unreadable => not invented
  ASSERT_FALSE(r.skipped.empty());
  EXPECT_EQ(r.skipped[0].offset, 8192u);
  EXPECT_EQ(r.skipped[0].length, 512u);
  EXPECT_TRUE(at(r, 0));
  EXPECT_TRUE(at(r, 16384));                               // scanning continues after the fault
}
TEST(Carver, CandidateCrossingUnreadableSectorIsNotComplete) {
  auto jpg = makeJpeg(6000);
  std::vector<Placed> pl = {{0, jpg}};
  auto disk = buildDisk(16384, pl);
  auto fi = std::make_shared<FaultInjectingSource>(std::make_shared<MemorySource>(disk));
  fi->addFault({3072, 3584, ErrorCode::IoError, 0, 0});    // damage in the middle of the JPEG
  auto r = carve(*fi);
  auto f = at(r, 0);
  ASSERT_TRUE(f);
  EXPECT_NE(f->completeness, Completeness::Complete);
}

TEST(Carver, ProgressAndCancel) {
  auto disk = buildDisk(64 * 1024, *new std::vector<Placed>());
  MemorySource src(disk);
  CarveOptions o; o.window = 4096;
  std::uint64_t last = 0; int calls = 0;
  o.progress = [&](std::uint64_t d, std::uint64_t t) { last = d; ++calls; EXPECT_LE(d, t); };
  carve(src, o);
  EXPECT_EQ(last, 64u * 1024); EXPECT_GT(calls, 4);
  std::atomic_bool cancel{true};
  CarveOptions o2; o2.cancel = &cancel;
  auto r = carve(src, o2);
  EXPECT_LT(r.bytesScanned, disk.size());
}

// partial image: carving through the acquisition map respects missing ranges (FR-ACQ-016)
TEST(Carver, PartialImageMissingRangesAreSkippedNotZeroFilled) {
  auto png = makePng(8, 8, 1000);
  std::vector<Placed> pl = {{0, png}, {8192, png}};
  auto disk = buildDisk(16384, pl);
  auto sp = rxt::tmpPath("carve_partial.src"), ip = rxt::tmpPath("carve_partial.img"), mp = rxt::tmpPath("carve_partial.rxmap");
  rxt::writeFile(sp, disk);
  std::filesystem::remove(ip); std::filesystem::remove(mp);
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(sp));
  fi->addFault({8192, 8704, ErrorCode::IoError, 0, 0});
  AcquireOptions ao; ao.source = fi; ao.imagePath = ip; ao.mapPath = mp; ao.blockSize = 4096; ao.retry.maxRetries = 0;
  ASSERT_EQ(acquire(ao).status, AcqStatus::CompleteWithErrors);
  auto partial = PartialImageSource::open(ip, mp);
  ASSERT_TRUE(partial);
  auto r = carve(*partial);
  EXPECT_TRUE(at(r, 0));
  EXPECT_FALSE(at(r, 8192));
  ASSERT_FALSE(r.skipped.empty());
  EXPECT_EQ(r.skipped[0].code, ErrorCode::MissingRange);
}
