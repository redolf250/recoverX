#include "test_util.hpp"
#include <gtest/gtest.h>
using namespace rx;

TEST(Checked, Arithmetic) {
  EXPECT_TRUE(checkedAdd(1, 2));
  EXPECT_FALSE(checkedAdd(UINT64_MAX, 1));
  EXPECT_FALSE(checkedMul(UINT64_MAX, 2));
  EXPECT_TRUE(rangeWithin(0, 10, 10));
  EXPECT_FALSE(rangeWithin(1, 10, 10));
  EXPECT_FALSE(rangeWithin(UINT64_MAX, 2, 10));  // wraparound must be rejected
}

// NFR-REL-003 / SRS 9.1
TEST(MemorySource, RangeAndOverflowChecks) {
  MemorySource s(rxt::pattern(100));
  Bytes b(10);
  EXPECT_EQ(s.read(90, b).code, ErrorCode::Ok);
  EXPECT_EQ(s.read(91, b).code, ErrorCode::OutOfBounds);
  EXPECT_EQ(s.read(UINT64_MAX - 3, b).code, ErrorCode::Overflow);
  EXPECT_EQ(s.read(0, b).bytes, 10u);
}

// FR-DEV-004
TEST(FileSource, OpensReadOnlyAndDoesNotModifyBytes) {
  auto p = rxt::tmpPath("fs1.img");
  auto data = rxt::pattern(4096, 7);
  rxt::writeFile(p, data);
  std::string err;
  auto s = FileSource::open(p, &err);
  ASSERT_TRUE(s) << err;
  EXPECT_TRUE(s->readOnly());
  Bytes b(512);
  ASSERT_TRUE(s->read(512, b).ok());
  EXPECT_TRUE(std::equal(b.begin(), b.end(), data.begin() + 512));
  EXPECT_EQ(s->read(4000, b).code, ErrorCode::OutOfBounds);
  s.reset();
  EXPECT_EQ(rxt::readFile(p), data);
}
TEST(FileSource, MissingFileFailsCleanly) {
  std::string err;
  EXPECT_FALSE(FileSource::open(rxt::tmpPath("nope.img"), &err));
  EXPECT_FALSE(err.empty());
}

// FR-PAR-004: reads cannot escape candidate bounds
TEST(BoundedRegion, CannotEscapeBounds) {
  auto base = std::make_shared<MemorySource>(rxt::pattern(1000));
  auto r = BoundedRegion::make(base, 100, 200);
  ASSERT_TRUE(r);
  Bytes b(10);
  EXPECT_TRUE(r->read(190, b).ok());
  EXPECT_EQ(r->read(191, b).code, ErrorCode::OutOfBounds);
  EXPECT_EQ(r->read(UINT64_MAX, b).code, ErrorCode::Overflow);
  Bytes viaParent(10);
  base->read(100, viaParent);
  Bytes viaRegion(10);
  r->read(0, viaRegion);
  EXPECT_EQ(viaParent, viaRegion);
  EXPECT_FALSE(BoundedRegion::make(base, 900, 200));
  EXPECT_FALSE(BoundedRegion::make(base, UINT64_MAX, 2));
}

TEST(FaultInjecting, ReturnsValidPrefixThenError) {
  auto base = std::make_shared<MemorySource>(rxt::pattern(4096));
  FaultInjectingSource f(base);
  f.addFault({1024, 1536, ErrorCode::IoError, 0, 0});
  Bytes b(1024);
  auto r = f.read(512, b);  // [512,1536) overlaps fault starting at 1024
  EXPECT_EQ(r.bytes, 512u);
  EXPECT_EQ(r.code, ErrorCode::IoError);
  EXPECT_EQ(f.read(1024, b).bytes, 0u);
  EXPECT_TRUE(f.read(1536, b).ok());
}
TEST(FaultInjecting, TransientFaultHeals) {
  auto base = std::make_shared<MemorySource>(rxt::pattern(2048));
  FaultInjectingSource f(base);
  f.addFault({0, 512, ErrorCode::Timeout, 2, 0});
  Bytes b(512);
  EXPECT_EQ(f.read(0, b).code, ErrorCode::Timeout);
  EXPECT_EQ(f.read(0, b).code, ErrorCode::Timeout);
  EXPECT_TRUE(f.read(0, b).ok());
}
TEST(ReadFully, LoopsOverShortReads) {
  auto data = rxt::pattern(2048, 3);
  auto base = std::make_shared<MemorySource>(data);
  FaultInjectingSource f(base);
  f.setMaxReadBytes(100);
  Bytes b(1000);
  auto r = readFully(f, 10, b);
  ASSERT_TRUE(r.ok());
  EXPECT_TRUE(std::equal(b.begin(), b.end(), data.begin() + 10));
}
