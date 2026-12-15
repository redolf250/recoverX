#include "test_util.hpp"
#include "recoverx/sha256.hpp"
#include <gtest/gtest.h>
using namespace rx;

namespace {
struct Fixture {
  Bytes data;
  std::string srcPath, imgPath, mapPath;
  Fixture(const std::string& name, std::size_t n, std::uint32_t seed = 1)
      : data(rxt::pattern(n, seed)), srcPath(rxt::tmpPath(name + ".src")),
        imgPath(rxt::tmpPath(name + ".img")), mapPath(rxt::tmpPath(name + ".rxmap")) {
    rxt::writeFile(srcPath, data);
    std::filesystem::remove(imgPath); std::filesystem::remove(mapPath);
  }
  AcquireOptions opts(SourcePtr s) {
    AcquireOptions o;
    o.source = std::move(s); o.imagePath = imgPath; o.mapPath = mapPath;
    o.blockSize = 4096;
    return o;
  }
};
}  // namespace

// FR-ACQ-001/004/005
TEST(Acquire, CleanImageMatchesSourceAndHash) {
  Fixture f("clean", 100000);
  auto o = f.opts(FileSource::open(f.srcPath));
  auto r = acquire(o);
  ASSERT_EQ(r.status, AcqStatus::Complete) << r.error;
  EXPECT_EQ(rxt::readFile(f.imgPath), f.data);
  EXPECT_EQ(r.imageSha256, Sha256::hashHex(f.data));         // independent computation
  EXPECT_EQ(r.sourceStreamSha256, r.imageSha256);
  EXPECT_DOUBLE_EQ(r.coverage(), 1.0);
  EXPECT_TRUE(verifyImage(f.imgPath, r.imageSha256));
  EXPECT_TRUE(r.events.empty());
}
TEST(Acquire, VerifyDetectsTamperedImage) {
  Fixture f("tamper", 20000);
  auto o = f.opts(FileSource::open(f.srcPath));
  auto r = acquire(o);
  ASSERT_EQ(r.status, AcqStatus::Complete);
  auto img = rxt::readFile(f.imgPath);
  img[777] ^= 0xFF;
  rxt::writeFile(f.imgPath, img);
  EXPECT_FALSE(verifyImage(f.imgPath, r.imageSha256));
}

// FR-ACQ-002: never write to the source
TEST(Acquire, RefusesDestinationEqualToSource) {
  Fixture f("same", 4096);
  auto before = f.data;
  auto o = f.opts(FileSource::open(f.srcPath));
  o.imagePath = f.srcPath;
  auto r = acquire(o);
  EXPECT_EQ(r.status, AcqStatus::Failed);
  EXPECT_EQ(rxt::readFile(f.srcPath), before);
  // alias spelled differently
  o.imagePath = (std::filesystem::path(f.srcPath).parent_path() / "." / std::filesystem::path(f.srcPath).filename()).generic_string();
  EXPECT_EQ(acquire(o).status, AcqStatus::Failed);
  EXPECT_EQ(rxt::readFile(f.srcPath), before);
}

// FR-ACQ-008: bounded range
TEST(Acquire, BoundedRangeAcquiresOnlyThatRange) {
  Fixture f("range", 50000);
  auto o = f.opts(FileSource::open(f.srcPath));
  o.rangeBegin = 1000; o.rangeEnd = 9000;
  auto r = acquire(o);
  ASSERT_EQ(r.status, AcqStatus::Complete) << r.error;
  Bytes expect(f.data.begin() + 1000, f.data.begin() + 9000);
  EXPECT_EQ(rxt::readFile(f.imgPath), expect);
  EXPECT_EQ(r.rangeBegin, 1000u);
  EXPECT_EQ(r.rangeEnd, 9000u);
  auto bad = f.opts(FileSource::open(f.srcPath));
  bad.rangeBegin = 100; bad.rangeEnd = 10000000;
  EXPECT_EQ(acquire(bad).status, AcqStatus::Failed);
}

// FR-ACQ-011 / FR-ACQ-015 / error-map accuracy metric
TEST(Acquire, InjectedErrorsAppearInMapAndLog) {
  Fixture f("faults", 64 * 1024);
  auto base = FileSource::open(f.srcPath);
  auto fi = std::make_shared<FaultInjectingSource>(base);
  fi->addFault({8192, 9216, ErrorCode::IoError, 0, 0});     // 2 sectors
  fi->addFault({40960, 41472, ErrorCode::Timeout, 0, 0});   // 1 sector
  auto o = f.opts(fi);
  o.retry.maxRetries = 3;
  auto r = acquire(o);
  ASSERT_EQ(r.status, AcqStatus::CompleteWithErrors) << r.error;
  EXPECT_EQ(r.bytesUnreadable, 1536u);
  std::vector<Range> bad;
  for (auto& x : r.map.ranges()) if (x.state == RangeState::Unreadable) bad.push_back(x);
  ASSERT_EQ(bad.size(), 2u);
  EXPECT_EQ(bad[0].begin, 8192u);  EXPECT_EQ(bad[0].end, 9216u);  EXPECT_EQ(bad[0].lastError, ErrorCode::IoError);
  EXPECT_EQ(bad[1].begin, 40960u); EXPECT_EQ(bad[1].end, 41472u); EXPECT_EQ(bad[1].lastError, ErrorCode::Timeout);
  // survives restart
  RangeMap loaded;
  ASSERT_TRUE(RangeMap::load(f.mapPath, loaded));
  EXPECT_EQ(loaded.bytesIn(RangeState::Unreadable), 1536u);
  // good bytes match source exactly; bad bytes are NOT claimed as acquired
  auto img = rxt::readFile(f.imgPath);
  for (auto& x : r.map.ranges()) {
    if (x.state != RangeState::Acquired) continue;
    EXPECT_TRUE(std::equal(img.begin() + x.begin, img.begin() + x.end, f.data.begin() + x.begin));
  }
  // log records exact offsets, lengths, codes
  int unreadableEvents = 0;
  for (auto& e : r.events)
    if (e.note.find("unreadable") != std::string::npos) {
      ++unreadableEvents;
      EXPECT_EQ(e.retries, 3u);
      EXPECT_FALSE(e.timestamp.empty());
    }
  EXPECT_EQ(unreadableEvents, 3);  // one per failed sector
  EXPECT_TRUE(r.sourceStreamSha256.empty());  // not a clean single pass
}

// FR-ACQ-013: retries never exceed configured limit
TEST(Acquire, RetriesAreBounded) {
  Fixture f("retries", 8192);
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  fi->addFault({2048, 2560, ErrorCode::IoError, 0, 0});
  auto o = f.opts(fi);
  o.retry.maxRetries = 4;
  auto r = acquire(o);
  EXPECT_EQ(r.totalRetries, 4u);
  EXPECT_EQ(fi->faults()[0].triggered, 1u /*pass 1*/ + 1u /*first try*/ + 4u /*retries*/);
  // no-retry mode
  Fixture g("noretry", 8192);
  auto fi2 = std::make_shared<FaultInjectingSource>(FileSource::open(g.srcPath));
  fi2->addFault({2048, 2560, ErrorCode::IoError, 0, 0});
  auto o2 = g.opts(fi2);
  o2.retry.maxRetries = 0;
  auto r2 = acquire(o2);
  EXPECT_EQ(r2.totalRetries, 0u);
}
TEST(Acquire, TransientErrorsRecoverViaRetry) {
  Fixture f("transient", 8192);
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  fi->addFault({1024, 1536, ErrorCode::Timeout, 2, 0});
  auto o = f.opts(fi);
  o.retry.maxRetries = 3;
  auto r = acquire(o);
  EXPECT_EQ(r.status, AcqStatus::Complete);
  EXPECT_EQ(rxt::readFile(f.imgPath), f.data);
}

// FR-ACQ-014: healthy regions first; failing regions deferred
TEST(Acquire, HealthyRegionsReadBeforeDeferredRetries) {
  Fixture f("healthy", 16384);
  struct Logging : IBlockSource {
    SourcePtr in; std::vector<std::uint64_t> offs;
    std::uint64_t size() const override { return in->size(); }
    ReadResult read(std::uint64_t o, MutByteSpan b) override { offs.push_back(o); return in->read(o, b); }
    std::string identity() const override { return in->identity(); }
  };
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  fi->addFault({1024, 1536, ErrorCode::IoError, 0, 0});
  auto lg = std::make_shared<Logging>(); lg->in = fi;
  auto o = f.opts(lg);
  o.retry.maxRetries = 2;
  acquire(o);
  // after the first failing read at <=1024, the next block (4096) must be read before any retry of 1024
  auto it = std::find(lg->offs.begin(), lg->offs.end(), std::uint64_t(4096));
  auto firstRetry = std::find(lg->offs.begin() + 1, lg->offs.end(), std::uint64_t(1024));
  ASSERT_NE(it, lg->offs.end());
  ASSERT_NE(firstRetry, lg->offs.end());
  EXPECT_LT(it, firstRetry);
}

// SRS 10.1: stop recommendation on deteriorating media
TEST(Acquire, StopsAfterConsecutiveFailures) {
  Fixture f("deterioriate", 64 * 512);
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  fi->addFault({0, 64 * 512, ErrorCode::IoError, 0, 0});
  auto o = f.opts(fi);
  o.blockSize = 512;
  o.maxConsecutiveFailures = 3;
  auto r = acquire(o);
  EXPECT_EQ(r.status, AcqStatus::Interrupted);
  EXPECT_TRUE(r.stoppedEarly);
  ASSERT_FALSE(r.warnings.empty());
  EXPECT_GT(r.bytesPending, 0u);  // not silently marked unreadable
}

// FR-ACQ-012: resume without rewriting verified ranges
TEST(Acquire, ResumeKeepsVerifiedRanges) {
  Fixture f("resume", 64 * 1024);
  std::atomic<bool> cancel{false};
  struct Canceller : IBlockSource {
    SourcePtr in; std::atomic<bool>* c; int n = 0;
    std::uint64_t size() const override { return in->size(); }
    ReadResult read(std::uint64_t o, MutByteSpan b) override { if (++n == 5) c->store(true); return in->read(o, b); }
    std::string identity() const override { return in->identity(); }
  };
  auto cs = std::make_shared<Canceller>(); cs->in = FileSource::open(f.srcPath); cs->c = &cancel;
  auto o = f.opts(cs);
  o.cancel = &cancel;
  auto r1 = acquire(o);
  ASSERT_EQ(r1.status, AcqStatus::Cancelled);
  EXPECT_GT(r1.bytesAcquired, 0u);
  EXPECT_GT(r1.bytesPending, 0u);
  auto firstImg = rxt::readFile(f.imgPath);
  // second run: a source that would FAIL if previously acquired ranges were re-read
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  for (auto& x : r1.map.ranges())
    if (x.state == RangeState::Acquired) fi->addFault({x.begin, x.end, ErrorCode::IoError, 0, 0});
  auto o2 = f.opts(fi);
  auto r2 = acquire(o2);
  EXPECT_TRUE(r2.resumed);
  ASSERT_EQ(r2.status, AcqStatus::Complete) << r2.error;
  EXPECT_EQ(rxt::readFile(f.imgPath), f.data);
  for (auto& fa : fi->faults()) EXPECT_EQ(fa.triggered, 0u);  // verified ranges untouched
  (void)firstImg;
}
TEST(Acquire, ResumeRejectsMismatchedMap) {
  Fixture f("resume2", 16384);
  auto o = f.opts(FileSource::open(f.srcPath));
  ASSERT_EQ(acquire(o).status, AcqStatus::Complete);
  auto o2 = f.opts(FileSource::open(f.srcPath));
  o2.rangeEnd = 8192;  // different scope than the saved map
  EXPECT_EQ(acquire(o2).status, AcqStatus::Failed);
}

// FR-ACQ-016: partial images never present missing bytes as zeros
TEST(PartialImage, MissingRangesAreReportedNotZeroFilled) {
  Fixture f("partial", 16384);
  auto fi = std::make_shared<FaultInjectingSource>(FileSource::open(f.srcPath));
  fi->addFault({4096, 5120, ErrorCode::IoError, 0, 0});
  auto o = f.opts(fi);
  o.retry.maxRetries = 0;
  ASSERT_EQ(acquire(o).status, AcqStatus::CompleteWithErrors);
  std::string err;
  auto p = PartialImageSource::open(f.imgPath, f.mapPath, &err);
  ASSERT_TRUE(p) << err;
  Bytes b(2048);
  auto r = p->read(3072, b);
  EXPECT_EQ(r.code, ErrorCode::MissingRange);
  EXPECT_EQ(r.bytes, 1024u);                       // only the valid prefix
  EXPECT_TRUE(std::equal(b.begin(), b.begin() + 1024, f.data.begin() + 3072));
  EXPECT_EQ(p->read(4096, b).bytes, 0u);
  EXPECT_TRUE(p->read(5120, b).ok());
}

// FR-ACQ-008 / cancel
TEST(Acquire, ProgressIsReported) {
  Fixture f("prog", 20000);
  auto o = f.opts(FileSource::open(f.srcPath));
  std::uint64_t last = 0; int calls = 0;
  o.progress = [&](std::uint64_t d, std::uint64_t t) { last = d; ++calls; EXPECT_LE(d, t); };
  acquire(o);
  EXPECT_GT(calls, 0);
  EXPECT_EQ(last, 20000u);
}
