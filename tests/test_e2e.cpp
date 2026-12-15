#include "carve_fixtures.hpp"
#include "fat_builder.hpp"
#include "test_util.hpp"
#include "recoverx/scan.hpp"
#include <cstdlib>
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;
namespace fs = std::filesystem;

namespace {
int run(const std::string& cmd) {
#ifdef _WIN32
  return std::system(("\"" + cmd + "\"").c_str());     // cmd.exe strips one level of outer quotes
#else
  return std::system(cmd.c_str());
#endif
}
struct Disk {
  Bytes img;
  Bytes deletedData, keptData, pngData;
  std::uint64_t partStart = 2048ull * 512, pngOffset = 0;
};
// MBR disk: one FAT32 partition (with a kept and a deleted file) + a PNG sitting in unpartitioned space
Disk makeDisk() {
  Disk d;
  Fat32Builder b;
  d.keptData = pattern(2500, 31); d.deletedData = pattern(1800, 32);
  FileRef dir;
  auto sub = b.mkdir(2, "DOCS", &dir, "Documents");
  b.addFile(sub, "KEEP", "TXT", d.keptData, "Keep me.txt");
  auto del = b.addFile(sub, "LOST~1", "DAT", d.deletedData, "Lost file.dat");
  b.remove(del);
  d.pngData = makePng(20, 20, 1500, 5);
  std::uint64_t tail = 4 * 1024 * 1024;
  d.img.assign(d.partStart + b.img.size() + tail, 0);
  auto noise = entropyNoFF(d.img.size(), 3);
  for (auto& v : noise) if (v == 'P' || v == '%' || v == 0x89 || v == 'f') v = 'z';
  std::copy(noise.begin(), noise.end(), d.img.begin());
  std::fill(d.img.begin(), d.img.begin() + std::ptrdiff_t(d.partStart), 0);
  writeMbr(d.img, {{0x0C, 2048, std::uint32_t(b.img.size() / 512)}});
  std::copy(b.img.begin(), b.img.end(), d.img.begin() + std::ptrdiff_t(d.partStart));
  d.pngOffset = d.partStart + b.img.size() + 512 * 100;
  std::copy(d.pngData.begin(), d.pngData.end(), d.img.begin() + std::ptrdiff_t(d.pngOffset));
  return d;
}
}  // namespace

TEST(EndToEnd, ScanFindsAllocatedDeletedAndCarvedFiles) {
  auto d = makeDisk();
  auto src = std::make_shared<MemorySource>(d.img);
  auto r = scanSource(src);
  EXPECT_EQ(r.partitionScan.scheme, PartScheme::Mbr);
  ASSERT_EQ(r.partitionScan.partitions.size(), 1u);
  EXPECT_EQ(r.partitionScan.partitions[0].fs, FsType::Fat32);
  const Finding *kept = nullptr, *lost = nullptr, *png = nullptr;
  for (auto& f : r.findings) {
    if (f.name == "Keep me.txt") kept = &f;
    if (f.name == "Lost file.dat") lost = &f;
    if (f.method == Method::Carving && f.fileType == "png") png = &f;
  }
  ASSERT_TRUE(kept); ASSERT_TRUE(lost); ASSERT_TRUE(png);
  EXPECT_EQ(kept->state, FileState::Allocated);
  EXPECT_EQ(lost->state, FileState::Deleted);
  EXPECT_EQ(lost->path, "Documents");
  EXPECT_GE(lost->sourceOffset, d.partStart);          // absolute offsets within the whole disk
  EXPECT_EQ(png->sourceOffset, d.pngOffset);
  EXPECT_EQ(png->size, d.pngData.size());
  Bytes got;
  readFinding(*src, *lost, got);
  EXPECT_EQ(got, d.deletedData);
  // ids unique
  std::set<std::uint64_t> ids; for (auto& f : r.findings) ids.insert(f.id);
  EXPECT_EQ(ids.size(), r.findings.size());
}
// the same bytes found by both methods are linked, not presented as unrelated files
TEST(EndToEnd, CarvedCopyOfFilesystemFileIsLinkedToIt) {
  Fat32Builder b;
  auto png = makePng(12, 12, 1500, 2);
  auto ref = b.addFile(2, "PIC", "PNG", png, "Picture.png");
  b.remove(ref);
  Bytes img(2048ull * 512 + b.img.size() + 4096, 0);
  writeMbr(img, {{0x0C, 2048, std::uint32_t(b.img.size() / 512)}});
  std::copy(b.img.begin(), b.img.end(), img.begin() + 2048 * 512);
  auto src = std::make_shared<MemorySource>(img);
  auto r = scanSource(src);
  const Finding *meta = nullptr, *carved = nullptr;
  for (auto& f : r.findings) { if (f.name == "Picture.png") meta = &f; if (f.method == Method::Carving && f.fileType == "png") carved = &f; }
  ASSERT_TRUE(meta); ASSERT_TRUE(carved);
  EXPECT_EQ(carved->containedIn, meta->id);
  EXPECT_EQ(meta->containedIn, 0u);
}
TEST(EndToEnd, ScanWithoutPartitionTableFindsLostVolume) {
  auto d = makeDisk();
  std::fill(d.img.begin(), d.img.begin() + 512, 0);    // wipe the MBR
  auto src = std::make_shared<MemorySource>(d.img);
  ScanOptions o; o.lostPartitions = true; o.lost.stepBytes = 512; o.carving = false;
  auto r = scanSource(src, o);
  EXPECT_TRUE(r.partitionScan.partitions.empty());
  ASSERT_EQ(r.lostPartitions.size(), 1u);
  EXPECT_EQ(r.lostPartitions[0].status, "candidate");
  bool found = false;
  for (auto& f : r.findings) if (f.name == "Lost file.dat") found = true;
  EXPECT_TRUE(found);
}
TEST(EndToEnd, CancelStopsScan) {
  auto d = makeDisk();
  auto src = std::make_shared<MemorySource>(d.img);
  ScanOptions o; std::atomic_bool c{true}; o.cancel = &c;
  auto r = scanSource(src, o);
  EXPECT_TRUE(r.cancelled);
}

// Drives the real executable the way a user would
TEST(EndToEnd, CliRecoverWritesFilesAndLeavesSourceUntouched) {
  auto d = makeDisk();
  auto imgPath = rxt::tmpPath("e2e_disk.img");
  rxt::writeFile(imgPath, d.img);
  auto before = hashFile(imgPath);
  auto dest = rxt::tmpPath("e2e_out");
  fs::remove_all(dest);
  auto out = rxt::tmpPath("e2e_cli.txt");
  std::string cmd = std::string("\"") + RX_CLI_PATH + "\" recover --image \"" + imgPath + "\" --dest \"" + dest + "\" --all > \"" + out + "\" 2>&1";
  ASSERT_EQ(run(cmd), 0) << cmd;
  EXPECT_EQ(rxt::readFile((fs::path(dest) / "Documents" / "Lost file.dat").string()), d.deletedData);
  EXPECT_EQ(rxt::readFile((fs::path(dest) / "Documents" / "Keep me.txt").string()), d.keptData);
  bool pngOk = false;
  for (auto& e : fs::recursive_directory_iterator(fs::path(dest) / "carved" / "png")) pngOk = pngOk || rxt::readFile(e.path().string()) == d.pngData;
  EXPECT_TRUE(pngOk);
  EXPECT_EQ(hashFile(imgPath), before);                // source byte-identical (FR-DEV-004)
  // CLI refuses to write into the source file
  std::string bad = std::string("\"") + RX_CLI_PATH + "\" recover --image \"" + imgPath + "\" --dest \"" + imgPath + "\" --all > \"" + out + "\" 2>&1";
  EXPECT_NE(run(bad), 0);
  EXPECT_EQ(hashFile(imgPath), before);
}

// Encrypted-volume workflow driven through the real CLI: detect, unlock with a user-supplied
// password, then scan/recover the decrypted image exactly like any other source (FR-ENC-001/002).
#include "luks_builder.hpp"

TEST(EndToEnd, CliDetectsUnlocksAndScansAnEncryptedVolume) {
  Fat32Builder b;
  auto secret = pattern(1500, 55);
  b.addFile(2, "SECRET", "TXT", secret, "Secret plans.txt");
  auto luksImg = buildLuks1("correct-horse-battery", b.img);
  auto luksPath = rxt::tmpPath("e2e_luks.img");
  rxt::writeFile(luksPath, luksImg);
  auto out = rxt::tmpPath("e2e_luks_cli.txt");

  // 1. detection needs no password
  std::string detectCmd = std::string("\"") + RX_CLI_PATH + "\" encryption --source \"" + luksPath + "\" > \"" + out + "\" 2>&1";
  ASSERT_EQ(run(detectCmd), 0) << detectCmd;
  auto detectOut = rxt::readFile(out);
  std::string detectText(detectOut.begin(), detectOut.end());
  EXPECT_NE(detectText.find("type: LUKS1"), std::string::npos);
  EXPECT_NE(detectText.find("aes-xts-plain64"), std::string::npos);

  // 2. wrong password is refused
  std::string wrongCmd = std::string("\"") + RX_CLI_PATH + "\" unlock --source \"" + luksPath + "\" --password wrong --out \"" +
                        rxt::tmpPath("e2e_luks_plain_wrong.img") + "\" > \"" + out + "\" 2>&1";
  EXPECT_NE(run(wrongCmd), 0);

  // 3. correct password unlocks and writes a plaintext image
  auto plainPath = rxt::tmpPath("e2e_luks_plain.img");
  fs::remove(plainPath);
  std::string unlockCmd = std::string("\"") + RX_CLI_PATH + "\" unlock --source \"" + luksPath + "\" --password correct-horse-battery --out \"" + plainPath +
                         "\" > \"" + out + "\" 2>&1";
  ASSERT_EQ(run(unlockCmd), 0) << unlockCmd;
  auto unlockOut = rxt::readFile(out);
  std::string unlockText(unlockOut.begin(), unlockOut.end());
  EXPECT_EQ(unlockText.find("correct-horse-battery"), std::string::npos);   // the password is never echoed

  // 4. the decrypted image scans and recovers like any ordinary disk image
  auto dest = rxt::tmpPath("e2e_luks_out");
  fs::remove_all(dest);
  std::string recoverCmd = std::string("\"") + RX_CLI_PATH + "\" recover --image \"" + plainPath + "\" --dest \"" + dest + "\" --all > \"" + out + "\" 2>&1";
  ASSERT_EQ(run(recoverCmd), 0) << recoverCmd;
  EXPECT_EQ(rxt::readFile((fs::path(dest) / "Secret plans.txt").string()), secret);

  // 5. unlocking never modifies the original encrypted container
  auto reread = rxt::readFile(luksPath);
  EXPECT_EQ(reread, luksImg);
}
