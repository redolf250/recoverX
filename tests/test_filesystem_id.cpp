#include "fixtures.hpp"
#include "recoverx/partition.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

static FsIdentity ident(Bytes b) { MemorySource s(std::move(b)); return identifyFilesystem(s); }

// FR-FS-001 : classification over the fixture corpus
TEST(FsId, Fat32) {
  Bytes img(40 * 1024 * 1024);
  writeFat32Boot(img, 0);
  auto id = ident(img);
  EXPECT_EQ(id.type, FsType::Fat32);
  EXPECT_EQ(id.confidence, Confidence::High);
  EXPECT_EQ(id.label, "RXTESTVOL");
  EXPECT_EQ(id.bytesPerSector, 512u);
  EXPECT_EQ(id.volumeBytes, 70000u * 512);
}
TEST(FsId, Ntfs) {
  Bytes img(12 * 1024 * 1024);
  writeNtfsBoot(img, 0);
  auto id = ident(img);
  EXPECT_EQ(id.type, FsType::Ntfs);
  EXPECT_EQ(id.confidence, Confidence::High);
  EXPECT_EQ(id.clusterBytes, 4096u);
}
TEST(FsId, Exfat) {
  Bytes img(12 * 1024 * 1024);
  writeExfatBoot(img, 0);
  auto id = ident(img);
  EXPECT_EQ(id.type, FsType::ExFat);
  EXPECT_EQ(id.confidence, Confidence::High);
  EXPECT_EQ(id.clusterBytes, 4096u);
}
TEST(FsId, Ext234Distinguished) {
  for (int f : {2, 3, 4}) {
    Bytes img(10 * 1024 * 1024);
    writeExtSuper(img, 0, f);
    auto id = ident(img);
    EXPECT_EQ(id.type, f == 2 ? FsType::Ext2 : f == 3 ? FsType::Ext3 : FsType::Ext4) << f;
    EXPECT_EQ(id.confidence, Confidence::High);
    EXPECT_EQ(id.label, "rxext");
  }
}
TEST(FsId, UnknownAndRandomAreUnknown) {
  EXPECT_EQ(ident(Bytes(4096, 0)).type, FsType::Unknown);
  Bytes r(1 << 16);
  std::uint32_t x = 7;
  for (auto& v : r) { x = x * 1664525u + 1013904223u; v = std::uint8_t(x >> 24); }
  EXPECT_EQ(ident(r).type, FsType::Unknown);
}

// A single-signature match is not enough (FR-FS-001): damage the structure => confidence drops
TEST(FsId, DamagedStructureLowersConfidenceAndWarns) {
  Bytes img(40 * 1024 * 1024);
  writeFat32Boot(img, 0);
  p32(img, 36, 0);          // FAT size zero
  p16(img, 14, 0);          // reserved sectors zero
  auto id = ident(img);
  EXPECT_NE(id.confidence, Confidence::High);
  EXPECT_FALSE(id.warnings.empty());
}
TEST(FsId, RegionTooSmallForClaimedVolumeIsFlagged) {
  Bytes img(1 * 1024 * 1024);     // volume claims 35 MB
  writeFat32Boot(img, 0);
  auto id = ident(img);
  EXPECT_NE(id.confidence, Confidence::High);
}
TEST(FsId, TinyRegionDoesNotCrash) {
  EXPECT_EQ(ident(Bytes(10)).type, FsType::Unknown);
  EXPECT_EQ(ident(Bytes(0)).type, FsType::Unknown);
}

// FR-PAR-003 / FR-PAR-001: lost partitions discovered from structure, reported as candidates
TEST(LostPartitions, FoundWithEvidenceAfterTableWiped) {
  Bytes img(64 * 1024 * 1024, 0);
  writeMbr(img, {{0x0B, 2048, 70000}, {0x07, 80000, 20000}});   // table that we will wipe
  std::uint64_t fatBytes = writeFat32Boot(img, 2048 * 512);
  writeNtfsBoot(img, 80000ull * 512);
  std::fill(img.begin(), img.begin() + 512, 0);                  // wipe MBR
  auto src = std::make_shared<MemorySource>(img);
  auto scan = scanPartitionTable(*src);
  EXPECT_TRUE(scan.partitions.empty());
  LostScanOptions o; o.stepBytes = 512;                          // sector-granular
  auto lost = scanLostPartitions(src, scan, o);
  ASSERT_EQ(lost.size(), 2u);
  EXPECT_EQ(lost[0].startByte, 2048u * 512);
  EXPECT_EQ(lost[0].fs, FsType::Fat32);
  EXPECT_EQ(lost[0].lengthByte, fatBytes);
  EXPECT_EQ(lost[0].status, "candidate");                        // never "confirmed"
  EXPECT_FALSE(lost[0].evidence.empty());
  EXPECT_EQ(lost[1].startByte, 80000u * 512);
  EXPECT_EQ(lost[1].fs, FsType::Ntfs);
}
TEST(LostPartitions, KnownPartitionsAreNotReReported) {
  Bytes img(48 * 1024 * 1024, 0);
  writeMbr(img, {{0x0B, 2048, 70000}});
  writeFat32Boot(img, 2048 * 512);
  auto src = std::make_shared<MemorySource>(img);
  auto scan = scanPartitionTable(*src);
  LostScanOptions o; o.stepBytes = 512;
  EXPECT_TRUE(scanLostPartitions(src, scan, o).empty());
}
TEST(LostPartitions, ReadsStayWithinSource) {
  Bytes img(8 * 1024 * 1024, 0);
  writeNtfsBoot(img, img.size() - 4096, 100000);  // claims far more than exists
  auto src = std::make_shared<MemorySource>(img);
  auto lost = scanLostPartitions(src, {}, {512});
  for (auto& p : lost) EXPECT_LE(p.startByte + p.lengthByte, img.size());
}
