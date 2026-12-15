#include "test_util.hpp"
#include <gtest/gtest.h>
using namespace rx;

TEST(RangeMap, SetSplitAndMerge) {
  RangeMap m(1000);
  EXPECT_EQ(m.bytesIn(RangeState::Pending), 1000u);
  ASSERT_TRUE(m.set(100, 200, RangeState::Acquired));
  ASSERT_TRUE(m.set(200, 300, RangeState::Acquired));
  ASSERT_EQ(m.ranges().size(), 3u);  // merged
  EXPECT_EQ(m.bytesIn(RangeState::Acquired), 200u);
  ASSERT_TRUE(m.set(150, 160, RangeState::Unreadable, ErrorCode::IoError));
  EXPECT_EQ(m.ranges().size(), 5u);
  EXPECT_EQ(m.bytesIn(RangeState::Acquired), 190u);
  EXPECT_FALSE(m.set(900, 1100, RangeState::Acquired));
  EXPECT_FALSE(m.set(5, 5, RangeState::Acquired));
}
TEST(RangeMap, FirstMissingAndFullyAcquired) {
  RangeMap m(100);
  m.set(0, 50, RangeState::Acquired);
  m.set(60, 100, RangeState::Acquired);
  EXPECT_TRUE(m.fullyAcquired(0, 50));
  EXPECT_FALSE(m.fullyAcquired(0, 51));
  EXPECT_EQ(m.firstMissing(0, 100), 50u);
  EXPECT_EQ(m.firstMissing(55, 100), 55u);
  EXPECT_EQ(m.firstMissing(60, 100), 100u);
}
// FR-ACQ-011: map survives restart
TEST(RangeMap, PersistsAcrossSaveLoad) {
  RangeMap m(4096);
  m.set(0, 1024, RangeState::Acquired);
  m.set(1024, 1536, RangeState::Unreadable, ErrorCode::Timeout);
  m.set(2048, 3000, RangeState::Skipped);
  auto p = rxt::tmpPath("m.rxmap");
  ASSERT_TRUE(m.save(p));
  RangeMap l;
  ASSERT_TRUE(RangeMap::load(p, l));
  ASSERT_EQ(l.ranges().size(), m.ranges().size());
  for (size_t i = 0; i < l.ranges().size(); ++i) {
    EXPECT_EQ(l.ranges()[i].begin, m.ranges()[i].begin);
    EXPECT_EQ(l.ranges()[i].end, m.ranges()[i].end);
    EXPECT_EQ(l.ranges()[i].state, m.ranges()[i].state);
    EXPECT_EQ(l.ranges()[i].lastError, m.ranges()[i].lastError);
  }
}
TEST(RangeMap, RejectsCorruptMap) {
  auto p = rxt::tmpPath("bad.rxmap");
  std::ofstream(p) << "RXMAP1\ntotal 100\n0 40 acquired ok\n50 100 pending ok\n";  // gap
  RangeMap l;
  EXPECT_FALSE(RangeMap::load(p, l));
  std::ofstream(p) << "garbage";
  EXPECT_FALSE(RangeMap::load(p, l));
}
