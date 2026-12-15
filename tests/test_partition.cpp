#include "fixtures.hpp"
#include "test_util.hpp"
#include "recoverx/partition.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

static SourcePtr mem(Bytes b) { return std::make_shared<MemorySource>(std::move(b)); }

// FR-PAR-001/002
TEST(Mbr, ParsesPrimaryPartitionsWithExactOffsets) {
  Bytes img(8 * 1024 * 1024, 0);
  writeMbr(img, {{0x0B, 2048, 4000, true}, {0x83, 8192, 6000}});
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  ASSERT_EQ(scan.scheme, PartScheme::Mbr);
  ASSERT_EQ(scan.partitions.size(), 2u);
  EXPECT_EQ(scan.partitions[0].startByte, 2048u * 512);
  EXPECT_EQ(scan.partitions[0].lengthByte, 4000u * 512);
  EXPECT_EQ(scan.partitions[0].typeName, "FAT32");
  EXPECT_TRUE(scan.partitions[0].bootable);
  EXPECT_EQ(scan.partitions[1].startByte, 8192u * 512);
  EXPECT_EQ(scan.partitions[0].status, "confirmed");
}
TEST(Mbr, FlagsOverlapAndOutOfBoundsWithoutCrashing) {
  Bytes img(1024 * 1024, 0);
  writeMbr(img, {{0x07, 100, 500}, {0x07, 300, 500}, {0x83, 1000, 0xFFFFFFFF}});
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  ASSERT_EQ(scan.partitions.size(), 3u);
  EXPECT_EQ(scan.partitions[1].status, "probable");   // overlap
  EXPECT_FALSE(scan.partitions[1].warnings.empty());
  EXPECT_EQ(scan.partitions[2].status, "damaged");    // beyond end of source
  EXPECT_EQ(scan.partitions[2].lengthByte, 0u);
}
TEST(Mbr, WalksExtendedBootRecordChain) {
  Bytes img(4 * 1024 * 1024, 0);
  writeMbr(img, {{0x83, 100, 100}, {0x05, 400, 3000}});
  // EBR #1 at LBA 400: logical at +1 (len 200), next EBR at +600 (relative to ext base)
  writeMbr(img, {{0x83, 1, 200}, {0x05, 600, 400}}, 400);
  writeMbr(img, {{0x83, 1, 100}}, 400 + 600);
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  ASSERT_EQ(scan.partitions.size(), 3u);
  EXPECT_TRUE(scan.partitions[1].logical);
  EXPECT_EQ(scan.partitions[1].startByte, (400u + 1) * 512);
  EXPECT_EQ(scan.partitions[2].startByte, (400u + 600 + 1) * 512);
}
TEST(Mbr, EbrLoopIsDetected) {
  Bytes img(2 * 1024 * 1024, 0);
  writeMbr(img, {{0x05, 100, 1000}});
  writeMbr(img, {{0x83, 1, 10}, {0x05, 0, 50}}, 100);  // next points back to base (offset 0 => same EBR)
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  EXPECT_LE(scan.partitions.size(), 2u);
  bool loop = false; for (auto& w : scan.warnings) if (w.find("loops") != std::string::npos) loop = true;
  EXPECT_TRUE(loop);
}
TEST(Mbr, MissingSignatureIsReported) {
  Bytes img(1024 * 1024, 0);
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  EXPECT_EQ(scan.scheme, PartScheme::None);
  EXPECT_FALSE(scan.warnings.empty());
}

TEST(Gpt, ParsesValidTableWithProtectiveMbr) {
  Bytes img(16 * 1024 * 1024, 0);
  writeMbr(img, {{0xEE, 1, static_cast<std::uint32_t>(img.size() / 512 - 1)}});
  writeGpt(img, {{0x10, 2048, 6143, "data1"}, {0x30, 8192, 20000, "linux"}});
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  ASSERT_EQ(scan.scheme, PartScheme::Gpt);
  EXPECT_TRUE(scan.protectiveMbr);
  EXPECT_TRUE(scan.primaryGptValid);
  EXPECT_TRUE(scan.backupGptValid);
  ASSERT_EQ(scan.partitions.size(), 2u);
  EXPECT_EQ(scan.partitions[0].startByte, 2048u * 512);
  EXPECT_EQ(scan.partitions[0].lengthByte, (6143u - 2048 + 1) * 512);
  EXPECT_EQ(scan.partitions[0].name, "data1");
  EXPECT_EQ(scan.partitions[0].confidence, Confidence::High);
}
TEST(Gpt, FallsBackToBackupWhenPrimaryCorrupt) {
  Bytes img(16 * 1024 * 1024, 0);
  writeMbr(img, {{0xEE, 1, static_cast<std::uint32_t>(img.size() / 512 - 1)}});
  writeGpt(img, {{0x10, 2048, 6143, "data1"}});
  img[512 + 40] ^= 0xFF;  // corrupt primary header (CRC fails)
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  EXPECT_FALSE(scan.primaryGptValid);
  EXPECT_TRUE(scan.backupGptValid);
  ASSERT_EQ(scan.partitions.size(), 1u);
  EXPECT_EQ(scan.partitions[0].confidence, Confidence::Medium);   // reported, not silently trusted
  EXPECT_EQ(scan.partitions[0].status, "probable");
  EXPECT_FALSE(scan.warnings.empty());
}
TEST(Gpt, CorruptEntryArrayRejectedByCrc) {
  Bytes img(16 * 1024 * 1024, 0);
  writeMbr(img, {{0xEE, 1, 100}});
  writeGpt(img, {{0x10, 2048, 6143, "a"}}, true, false);
  img[1024 + 32] ^= 1;   // flip a bit in the entry
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  EXPECT_FALSE(scan.primaryGptValid);
  EXPECT_TRUE(scan.partitions.empty());
}
TEST(Gpt, ProtectiveMbrWithoutGptDoesNotInventPartitions) {
  Bytes img(4 * 1024 * 1024, 0);
  writeMbr(img, {{0xEE, 1, 100}});
  auto s = mem(img);
  auto scan = scanPartitionTable(*s);
  EXPECT_TRUE(scan.partitions.empty());
}

// FR-PAR-005 (no repair path): the source is never written; scanning leaves bytes unchanged.
TEST(Partition, ScanningDoesNotModifySource) {
  Bytes img(8 * 1024 * 1024, 0);
  writeMbr(img, {{0x0B, 2048, 4000}});
  auto before = img;
  auto m = std::make_shared<MemorySource>(img);
  scanPartitionTable(*m);
  EXPECT_EQ(m->data(), before);
}

// NFR-REL-001: deterministic mutation fuzzing - never crashes, never reads outside the source
TEST(Partition, MutationFuzzNeverCrashes) {
  Bytes base(3 * 1024 * 1024, 0);
  writeMbr(base, {{0xEE, 1, 100}});
  writeGpt(base, {{0x10, 2048, 4000, "x"}});
  std::uint32_t x = 12345;
  for (int iter = 0; iter < 400; ++iter) {
    Bytes img = base;
    for (int k = 0; k < 8; ++k) {
      x = x * 1664525u + 1013904223u;
      std::size_t pos = (x >> 8) % 4096;
      if (x & 1) pos = img.size() - 1 - ((x >> 8) % 20000);
      img[pos] = std::uint8_t(x >> 3);
    }
    auto m = mem(img);
    auto scan = scanPartitionTable(*m);
    annotateFilesystems(m, scan);
    for (auto& p : scan.partitions) EXPECT_LE(p.startByte + p.lengthByte, img.size());
  }
}

// SRS 2.3/9.3: an unidentified partition that is actually encrypted is flagged as such, not
// silently reported as a bare "unknown" filesystem (uses the real LUKS1 encoder/decoder).
#include "luks_builder.hpp"

TEST(Partition, UnknownPartitionIsFlaggedWhenItIsActuallyEncrypted) {
  Bytes img(8 * 1024 * 1024, 0);
  writeMbr(img, {{0x83, 2048, 8000}});
  auto luks = buildLuks1("partition-pw", Bytes(2000, 0x11));
  std::copy(luks.begin(), luks.end(), img.begin() + 2048 * 512);
  auto src = std::make_shared<MemorySource>(img);
  auto scan = scanPartitionTable(*src);
  annotateFilesystems(src, scan);
  ASSERT_EQ(scan.partitions.size(), 1u);
  EXPECT_EQ(scan.partitions[0].fs, FsType::Unknown);          // never invents a filesystem type
  bool flagged = false;
  for (auto& w : scan.partitions[0].warnings) if (w.find("encrypted (LUKS1)") != std::string::npos) flagged = true;
  EXPECT_TRUE(flagged);
}
TEST(Partition, OrdinaryUnknownPartitionGetsNoEncryptionWarning) {
  Bytes img(4 * 1024 * 1024, 0);
  writeMbr(img, {{0x83, 2048, 4000}});          // all-zero payload: not a recognised filesystem, not encrypted
  auto src = std::make_shared<MemorySource>(img);
  auto scan = scanPartitionTable(*src);
  annotateFilesystems(src, scan);
  ASSERT_EQ(scan.partitions.size(), 1u);
  for (auto& w : scan.partitions[0].warnings) EXPECT_EQ(w.find("encrypted"), std::string::npos);
}
