#include "test_util.hpp"
#include "recoverx/device.hpp"
#include <gtest/gtest.h>
using namespace rx;

// FR-DEV-001/002/003: enumeration never reads sector data; results are labelled and typed.
TEST(Devices, EnumerationReturnsTypedAndLabelledEntries) {
  auto devs = enumerateDevices();
  ASSERT_FALSE(devs.empty());
  bool any = false;
  for (auto& d : devs) {
    EXPECT_FALSE(d.id.empty());
    EXPECT_FALSE(d.displayName.empty());
    EXPECT_TRUE(d.kind == SourceKind::PhysicalDevice || d.kind == SourceKind::Volume);
    any = any || d.capacityBytes > 0;
    if (d.kind == SourceKind::Volume) { EXPECT_TRUE(d.mounted); }     // volumes are mounted by definition
    EXPECT_FALSE(sourceWarnings(d).empty());                          // every raw source carries the write-blocker note
  }
  EXPECT_TRUE(any);
}
TEST(Devices, MountedSourcesProduceActionableWarnings) {
  DeviceInfo d; d.kind = SourceKind::Volume; d.mounted = true; d.isSystemDisk = true;
  auto w = sourceWarnings(d);
  ASSERT_GE(w.size(), 3u);
  EXPECT_NE(w[0].find("image"), std::string::npos);                   // gives the safe next step
  DeviceInfo img = describeImageFile("x.img");
  EXPECT_TRUE(sourceWarnings(img).empty());
}
TEST(Devices, ImageFileIsDescribedAsImage) {
  auto p = rxt::tmpPath("dev_desc.img");
  rxt::writeFile(p, rxt::pattern(4096));
  auto d = describeImageFile(p);
  EXPECT_EQ(d.kind, SourceKind::ImageFile);
  EXPECT_EQ(d.capacityBytes, 4096u);
  EXPECT_EQ(d.displayName, "dev_desc.img");
}

// The raw adapter's aligned-read logic is exercised on a plain file (tests never open real disks).
TEST(RawSource, UnalignedReadsReturnExactBytes) {
  auto p = rxt::tmpPath("dev_raw.img");
  auto data = rxt::pattern(64 * 1024, 5);
  rxt::writeFile(p, data);
  ErrorCode c; std::string why;
  auto s = openRawSource(p, &c, &why);
  ASSERT_TRUE(s) << why;
  EXPECT_EQ(s->size(), data.size());
  for (std::uint64_t off : {0ull, 1ull, 511ull, 512ull, 777ull, 60000ull}) {
    Bytes b(1000 > data.size() - off ? data.size() - off : 1000);
    ASSERT_TRUE(s->read(off, b).ok()) << off;
    EXPECT_TRUE(std::equal(b.begin(), b.end(), data.begin() + std::ptrdiff_t(off))) << off;
  }
  Bytes big(5000);
  EXPECT_EQ(s->read(data.size() - 100, big).code, ErrorCode::OutOfBounds);
  EXPECT_EQ(s->read(UINT64_MAX - 1, big).code, ErrorCode::Overflow);
}
TEST(RawSource, MissingSourceReportsDisconnectedWithExplanation) {
  ErrorCode c = ErrorCode::Ok; std::string why;
  EXPECT_FALSE(openRawSource(rxt::tmpPath("does_not_exist.img"), &c, &why));
  EXPECT_EQ(c, ErrorCode::Disconnected);
  EXPECT_FALSE(why.empty());
}
TEST(RawSource, SourceFileIsNotModifiedByReading) {
  auto p = rxt::tmpPath("dev_ro.img");
  auto data = rxt::pattern(8192, 8);
  rxt::writeFile(p, data);
  { auto s = openRawSource(p); Bytes b(4096); s->read(100, b); }
  EXPECT_EQ(rxt::readFile(p), data);
}
