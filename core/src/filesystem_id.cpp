#include "recoverx/filesystem_id.hpp"
#include <algorithm>
#include <cstring>

namespace rx {

const char* toString(FsType t) noexcept {
  switch (t) {
    case FsType::Unknown: return "unknown";
    case FsType::Fat32: return "FAT32";
    case FsType::ExFat: return "exFAT";
    case FsType::Ntfs: return "NTFS";
    case FsType::Ext2: return "ext2";
    case FsType::Ext3: return "ext3";
    case FsType::Ext4: return "ext4";
  }
  return "?";
}

namespace {

struct Checker {
  FsIdentity& id;
  void check(bool ok, const char* name) {
    ++id.checksTotal;
    if (ok) { ++id.checksPassed; id.evidence.emplace_back(name); }
    else id.warnings.emplace_back(std::string("failed: ") + name);
  }
};

bool isPow2(std::uint64_t v) { return v && !(v & (v - 1)); }

Confidence grade(const FsIdentity& id) {
  if (id.checksTotal == 0) return Confidence::Unverified;
  int missed = id.checksTotal - id.checksPassed;
  if (missed == 0) return Confidence::High;
  if (missed <= 2 && id.checksPassed >= 5) return Confidence::Medium;
  return Confidence::Low;
}

std::string trimLabel(const std::uint8_t* p, std::size_t n) {
  std::string s(reinterpret_cast<const char*>(p), n);
  s.erase(std::find(s.begin(), s.end(), '\0'), s.end());
  while (!s.empty() && s.back() == ' ') s.pop_back();
  for (auto& c : s) if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = '?';
  return s;
}

FsIdentity probeNtfs(const std::uint8_t* b, std::uint64_t regionSize) {
  FsIdentity id; id.type = FsType::Ntfs; Checker c{id};
  c.check(std::memcmp(b + 3, "NTFS    ", 8) == 0, "OEM id 'NTFS    '");
  c.check(b[510] == 0x55 && b[511] == 0xAA, "boot signature 55AA");
  std::uint32_t bps = le16(b + 11);
  c.check(isPow2(bps) && bps >= 512 && bps <= 4096, "bytes/sector is a power of two 512..4096");
  std::uint32_t spc = b[13];
  bool spcOk = isPow2(spc) || (spc >= 0xF4 && spc <= 0xFF);  // >0x80 means 2^(256-n) bytes
  c.check(spcOk, "sectors/cluster valid");
  c.check(le16(b + 14) == 0 && b[16] == 0, "reserved FAT fields zero");
  std::uint64_t totalSectors = le64(b + 40);
  c.check(totalSectors > 0 && bps && (totalSectors * bps) <= regionSize + bps, "total sectors fit region");
  std::uint32_t cl = (spc <= 0x80 && spc) ? spc : 1;
  std::uint64_t mft = le64(b + 48);
  c.check(cl && mft > 0 && mft < totalSectors / cl + 1, "$MFT cluster inside volume");
  std::int8_t cpr = static_cast<std::int8_t>(b[64]);
  c.check((cpr > 0 && cpr <= 64) || (cpr < 0 && cpr >= -16 && cpr <= -9), "clusters per MFT record valid");
  id.bytesPerSector = bps; id.clusterBytes = bps * cl; id.volumeBytes = totalSectors * bps;
  id.confidence = grade(id);
  return id;
}

FsIdentity probeExfat(const std::uint8_t* b, std::uint64_t regionSize) {
  FsIdentity id; id.type = FsType::ExFat; Checker c{id};
  c.check(std::memcmp(b + 3, "EXFAT   ", 8) == 0, "OEM id 'EXFAT   '");
  bool zeros = true;
  for (int i = 11; i < 64; ++i) if (b[i]) zeros = false;
  c.check(zeros, "MustBeZero region 11..63");
  c.check(b[510] == 0x55 && b[511] == 0xAA, "boot signature 55AA");
  std::uint8_t bpsShift = b[108], spcShift = b[109];
  c.check(bpsShift >= 9 && bpsShift <= 12, "BytesPerSectorShift 9..12");
  c.check(std::uint32_t(bpsShift) + spcShift <= 25, "cluster size <= 32 MiB");
  std::uint64_t volLen = le64(b + 72);
  std::uint64_t secBytes = std::uint64_t(1) << std::min<int>(bpsShift, 20);
  c.check(volLen >= 2048 && volLen * secBytes <= regionSize + secBytes, "VolumeLength fits region");
  std::uint32_t clCount = le32(b + 92), rootCl = le32(b + 96);
  c.check(rootCl >= 2 && rootCl < clCount + 2, "FirstClusterOfRootDirectory valid");
  c.check(b[110] == 1 || b[110] == 2, "NumberOfFats 1 or 2");
  id.bytesPerSector = 1u << std::min<int>(bpsShift, 16); id.clusterBytes = id.bytesPerSector << std::min<int>(spcShift, 15);
  id.volumeBytes = volLen * secBytes;
  id.confidence = grade(id);
  return id;
}

FsIdentity probeFat32(const std::uint8_t* b, std::uint64_t regionSize) {
  FsIdentity id; id.type = FsType::Fat32; Checker c{id};
  c.check(b[510] == 0x55 && b[511] == 0xAA, "boot signature 55AA");
  c.check(b[0] == 0xEB || b[0] == 0xE9, "jump instruction");
  std::uint32_t bps = le16(b + 11), spc = b[13], rsv = le16(b + 14), nfat = b[16];
  c.check(isPow2(bps) && bps >= 512 && bps <= 4096, "bytes/sector valid");
  c.check(isPow2(spc) && spc <= 128, "sectors/cluster valid");
  c.check(rsv >= 1 && nfat >= 1 && nfat <= 2, "reserved sectors / FAT count valid");
  c.check(le16(b + 17) == 0 && le16(b + 19) == 0 && le16(b + 22) == 0, "FAT12/16 root/total/FATsz fields zero");
  std::uint32_t fatSz = le32(b + 36), total = le32(b + 32);
  c.check(fatSz > 0 && total > 0, "FAT32 size fields set");
  c.check(std::memcmp(b + 82, "FAT32   ", 8) == 0, "filesystem type string 'FAT32   '");
  std::uint32_t root = le32(b + 44);
  c.check(root >= 2, "root cluster >= 2");
  bool geom = false;
  if (isPow2(bps) && isPow2(spc) && total) {
    std::uint64_t data = std::uint64_t(total) > rsv + std::uint64_t(nfat) * fatSz ? total - rsv - std::uint64_t(nfat) * fatSz : 0;
    std::uint64_t clusters = data / spc;
    geom = clusters >= 65525 && root < clusters + 2 && std::uint64_t(total) * bps <= regionSize + bps;
  }
  c.check(geom, "cluster count >= 65525 and geometry fits region");
  id.bytesPerSector = bps; id.clusterBytes = bps * spc; id.volumeBytes = std::uint64_t(total) * bps;
  id.label = trimLabel(b + 71, 11);
  id.confidence = grade(id);
  return id;
}

FsIdentity probeExt(const std::uint8_t* sb, std::uint64_t regionSize) {
  FsIdentity id; Checker c{id};
  c.check(le16(sb + 56) == 0xEF53, "superblock magic EF53");
  std::uint32_t logBs = le32(sb + 24);
  c.check(logBs <= 6, "log_block_size <= 6");
  std::uint32_t bs = logBs <= 6 ? 1024u << logBs : 0;
  std::uint32_t blocksLo = le32(sb + 4), ipg = le32(sb + 40), bpg = le32(sb + 32), inodeCount = le32(sb);
  std::uint32_t incompat = le32(sb + 96), compat = le32(sb + 92), roCompat = le32(sb + 100);
  bool is64 = (incompat & 0x80) != 0;
  std::uint64_t blocks = blocksLo | (is64 ? std::uint64_t(le32(sb + 0x150)) << 32 : 0);
  c.check(blocks > 0 && bs && blocks * bs <= regionSize + bs, "block count fits region");
  c.check(ipg > 0 && bpg > 0 && inodeCount > 0, "group geometry non-zero");
  std::uint16_t isz = le16(sb + 88);
  std::uint32_t rev = le32(sb + 76);
  c.check(rev == 0 || (isz >= 128 && isPow2(isz) && isz <= bs), "inode size valid");
  c.check(le16(sb + 58) >= 1 && le16(sb + 58) <= 4, "filesystem state field valid");
  bool ext4 = (incompat & 0x40) /*extents*/ || (incompat & 0x200) /*flex_bg*/ || (roCompat & 0x8) /*huge_file*/ ||
              (roCompat & 0x40) /*extra_isize*/ || is64;
  bool journal = (compat & 0x4) != 0;
  id.type = ext4 ? FsType::Ext4 : (journal ? FsType::Ext3 : FsType::Ext2);
  id.bytesPerSector = 512; id.clusterBytes = bs; id.volumeBytes = blocks * bs;
  id.label = trimLabel(sb + 120, 16);
  id.confidence = grade(id);
  return id;
}

}  // namespace

FsIdentity identifyFilesystem(IBlockSource& region) {
  std::uint64_t sz = region.size();
  FsIdentity best;
  auto consider = [&](FsIdentity cand) {
    // Prefer the candidate with the most passed checks and require a minimum quorum.
    if (cand.checksPassed >= 4 && (best.type == FsType::Unknown || cand.checksPassed > best.checksPassed)) best = std::move(cand);
  };
  Bytes boot(512);
  if (sz >= 512 && readFully(region, 0, boot).ok()) {
    const std::uint8_t* b = boot.data();
    bool ntfsOem = std::memcmp(b + 3, "NTFS    ", 8) == 0;
    bool exfatOem = std::memcmp(b + 3, "EXFAT   ", 8) == 0;
    if (ntfsOem) consider(probeNtfs(b, sz));
    else if (exfatOem) consider(probeExfat(b, sz));
    else if (std::memcmp(b + 82, "FAT32   ", 8) == 0 || le16(b + 17) == 0) consider(probeFat32(b, sz));
  }
  Bytes sb(1024);
  if (sz >= 2048 && readFully(region, 1024, sb).ok() && le16(sb.data() + 56) == 0xEF53) consider(probeExt(sb.data(), sz));
  if (best.type == FsType::Unknown) { best.confidence = Confidence::Unverified; best.warnings.emplace_back("no supported filesystem structure recognised"); }
  return best;
}

}  // namespace rx
