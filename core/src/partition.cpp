#include "recoverx/partition.hpp"
#include "recoverx/crypto_volume.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>

namespace rx {

const char* toString(PartScheme s) noexcept {
  switch (s) {
    case PartScheme::None: return "none";
    case PartScheme::Mbr: return "MBR";
    case PartScheme::Gpt: return "GPT";
    case PartScheme::Recovered: return "recovered";
  }
  return "?";
}

namespace {

constexpr std::uint32_t kMaxGptEntries = 4096;     // bounded allocation (NFR-REL-001)
constexpr std::uint32_t kMaxGptEntrySize = 1024;
constexpr int kMaxEbrChain = 128;

std::string mbrTypeName(std::uint8_t t) {
  switch (t) {
    case 0x01: return "FAT12"; case 0x04: case 0x06: case 0x0E: return "FAT16";
    case 0x0B: case 0x0C: return "FAT32"; case 0x07: return "NTFS/exFAT/HPFS";
    case 0x05: case 0x0F: case 0x85: return "Extended"; case 0x82: return "Linux swap";
    case 0x83: return "Linux"; case 0xEE: return "GPT protective"; case 0xEF: return "EFI System";
    case 0xA5: return "FreeBSD"; case 0xAF: return "HFS+";
    default: return "";
  }
}

std::string guidStr(const std::uint8_t* g) {  // mixed-endian GUID -> canonical text
  char b[40];
  std::snprintf(b, sizeof b, "%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X", le32(g), le16(g + 4), le16(g + 6),
                g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
  return b;
}
bool guidZero(const std::uint8_t* g) { for (int i = 0; i < 16; ++i) if (g[i]) return false; return true; }

std::string gptTypeName(const std::string& g) {
  if (g == "C12A7328-F81F-11D2-BA4B-00A0C93EC93B") return "EFI System";
  if (g == "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7") return "Basic data";
  if (g == "E3C9E316-0B5C-4DB8-817D-F92DF00215AE") return "Microsoft reserved";
  if (g == "0FC63DAF-8483-4772-8E79-3D8D4F7B6F4E") return "Linux filesystem";
  if (g == "0657FD6D-A4AB-43C4-84E5-0933C84B4F4F") return "Linux swap";
  if (g == "DE94BBA4-06D1-4D40-A16A-BFD50179D6AC") return "Windows recovery";
  return "";
}

std::string utf16ToAscii(const std::uint8_t* p, std::size_t chars) {
  std::string s;
  for (std::size_t i = 0; i < chars; ++i) {
    std::uint16_t c = le16(p + 2 * i);
    if (!c) break;
    s.push_back(c < 127 && c >= 32 ? static_cast<char>(c) : '?');
  }
  return s;
}

struct GptParse {
  bool valid = false;
  std::vector<PartitionInfo> parts;
  std::string diskGuid;
  std::vector<std::string> warnings;
};

GptParse parseGpt(IBlockSource& src, std::uint64_t hdrLba, std::uint32_t ss, const char* which) {
  GptParse g;
  auto warn = [&](std::string w) { g.warnings.push_back(std::string(which) + " GPT: " + std::move(w)); };
  auto off = checkedMul(hdrLba, ss);
  if (!off || !rangeWithin(*off, ss, src.size())) { warn("header LBA outside source"); return g; }
  Bytes h(ss);
  if (!readFully(src, *off, h).ok()) { warn("header unreadable"); return g; }
  if (std::memcmp(h.data(), "EFI PART", 8) != 0) { warn("signature missing"); return g; }
  std::uint32_t hsz = le32(h.data() + 12);
  if (hsz < 92 || hsz > ss) { warn("invalid header size"); return g; }
  std::uint32_t crc = le32(h.data() + 16);
  Bytes tmp(h.begin(), h.begin() + hsz);
  std::memset(tmp.data() + 16, 0, 4);
  if (crc32(tmp.data(), tmp.size()) != crc) { warn("header CRC32 mismatch"); return g; }
  if (le64(h.data() + 24) != hdrLba) { warn("MyLBA does not match header location"); return g; }
  std::uint64_t entriesLba = le64(h.data() + 72);
  std::uint32_t n = le32(h.data() + 80), esz = le32(h.data() + 84), ecrc = le32(h.data() + 88);
  if (n == 0 || n > kMaxGptEntries) { warn("entry count out of range"); return g; }
  if (esz < 128 || esz > kMaxGptEntrySize || (esz & (esz - 1))) { warn("entry size invalid"); return g; }
  auto tableBytes = checkedMul(n, esz);
  auto tableOff = checkedMul(entriesLba, ss);
  if (!tableBytes || !tableOff || !rangeWithin(*tableOff, *tableBytes, src.size())) { warn("entry array outside source"); return g; }
  Bytes tbl(static_cast<std::size_t>(*tableBytes));
  if (!readFully(src, *tableOff, tbl).ok()) { warn("entry array unreadable"); return g; }
  if (crc32(tbl.data(), tbl.size()) != ecrc) { warn("entry array CRC32 mismatch"); return g; }
  std::uint64_t firstUsable = le64(h.data() + 40), lastUsable = le64(h.data() + 48);
  g.diskGuid = guidStr(h.data() + 56);
  int idx = 0;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint8_t* e = tbl.data() + std::size_t(i) * esz;
    if (guidZero(e)) continue;
    PartitionInfo p;
    p.index = ++idx; p.scheme = PartScheme::Gpt;
    std::uint64_t first = le64(e + 32), last = le64(e + 40);
    p.typeId = guidStr(e); p.typeName = gptTypeName(p.typeId); p.uniqueGuid = guidStr(e + 16);
    p.name = utf16ToAscii(e + 56, (esz - 56) / 2 > 36 ? 36 : (esz - 56) / 2);
    p.bootable = (le64(e + 48) & 4) != 0;  // legacy BIOS bootable attribute
    auto sb = checkedMul(first, ss);
    auto len = last >= first ? checkedMul(last - first + 1, ss) : std::nullopt;
    if (!sb || !len || !rangeWithin(*sb, *len, src.size()) || first < firstUsable || last > lastUsable) {
      p.status = "damaged"; p.confidence = Confidence::Low;
      p.warnings.push_back("partition extent invalid or outside usable area/source");
      if (sb) p.startByte = *sb;
      p.lengthByte = 0;
    } else {
      p.startByte = *sb; p.lengthByte = *len; p.status = "confirmed"; p.confidence = Confidence::High;
      p.evidence.push_back(std::string(which) + " GPT entry with valid header and array CRC32");
    }
    g.parts.push_back(std::move(p));
  }
  g.valid = true;
  return g;
}

}  // namespace

PartitionScan scanPartitionTable(IBlockSource& src) {
  PartitionScan out;
  std::uint32_t ss = src.sectorSize() ? src.sectorSize() : 512;
  if (src.size() < 512) { out.warnings.push_back("source smaller than one sector"); return out; }
  Bytes mbr(512);
  if (!readFully(src, 0, mbr).ok()) { out.warnings.push_back("sector 0 unreadable"); return out; }
  bool mbrSig = mbr[510] == 0x55 && mbr[511] == 0xAA;

  struct Ent { std::uint8_t boot, type; std::uint32_t lba, cnt; };
  std::vector<Ent> ents;
  if (mbrSig) {
    for (int i = 0; i < 4; ++i) {
      const std::uint8_t* e = mbr.data() + 446 + i * 16;
      ents.push_back({e[0], e[4], le32(e + 8), le32(e + 12)});
    }
  } else {
    out.warnings.push_back("MBR boot signature 55AA missing");
  }
  bool hasProtective = std::any_of(ents.begin(), ents.end(), [](const Ent& e) { return e.type == 0xEE; });
  out.protectiveMbr = hasProtective;

  // ---- GPT ----
  std::uint64_t lastLba = src.size() / ss ? src.size() / ss - 1 : 0;
  GptParse primary = parseGpt(src, 1, ss, "primary");
  GptParse backup;
  if (lastLba > 1) backup = parseGpt(src, lastLba, ss, "backup");
  bool gptSignaturePresent = false;
  { Bytes h(8); if (src.size() >= 2ull * ss && readFully(src, ss, h).ok()) gptSignaturePresent = std::memcmp(h.data(), "EFI PART", 8) == 0; }
  out.primaryGptValid = primary.valid; out.backupGptValid = backup.valid;
  if (hasProtective || gptSignaturePresent || backup.valid) {
    const GptParse* use = primary.valid ? &primary : (backup.valid ? &backup : nullptr);
    for (auto& w : primary.warnings) if (!primary.valid) out.warnings.push_back(w);
    if (!backup.valid) for (auto& w : backup.warnings) out.warnings.push_back(w);
    if (use) {
      out.scheme = PartScheme::Gpt;
      out.diskGuid = use->diskGuid;
      out.partitions = use->parts;
      if (use == &backup) {
        out.warnings.push_back("primary GPT is damaged; partitions were read from the backup GPT");
        for (auto& p : out.partitions) { if (p.confidence == Confidence::High) p.confidence = Confidence::Medium; p.status = p.status == "confirmed" ? "probable" : p.status; }
      } else if (!backup.valid) {
        out.warnings.push_back("backup GPT is missing or damaged");
      }
      return out;
    }
    if (hasProtective) out.warnings.push_back("protective MBR present but no valid GPT found");
  }

  // ---- MBR ----
  if (!mbrSig) return out;
  out.scheme = PartScheme::Mbr;
  int idx = 0;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> extents;
  auto addPart = [&](const Ent& e, std::uint64_t baseLba, bool logical) {
    PartitionInfo p;
    p.index = ++idx; p.scheme = PartScheme::Mbr; p.logical = logical;
    p.typeId = [&] { char b[8]; std::snprintf(b, sizeof b, "0x%02X", e.type); return std::string(b); }();
    p.typeName = mbrTypeName(e.type); p.bootable = e.boot == 0x80;
    auto startLba = checkedAdd(baseLba, e.lba);
    auto sb = startLba ? checkedMul(*startLba, ss) : std::nullopt;
    auto len = checkedMul(e.cnt, ss);
    if (!sb || !len || !rangeWithin(*sb, *len, src.size())) {
      p.status = "damaged"; p.confidence = Confidence::Low;
      p.warnings.push_back("partition extent outside source or arithmetic overflow");
      if (sb && *sb < src.size()) p.startByte = *sb;
    } else {
      p.startByte = *sb; p.lengthByte = *len; p.status = "confirmed"; p.confidence = Confidence::High;
      p.evidence.push_back("valid MBR entry within source bounds");
      for (auto& x : extents)
        if (p.startByte < x.second && x.first < p.startByte + p.lengthByte) { p.warnings.push_back("overlaps another partition"); p.confidence = Confidence::Medium; p.status = "probable"; break; }
      extents.push_back({p.startByte, p.startByte + p.lengthByte});
    }
    out.partitions.push_back(std::move(p));
  };
  for (const auto& e : ents) {
    if (e.type == 0 || e.cnt == 0) continue;
    if (e.type == 0x05 || e.type == 0x0F || e.type == 0x85) {
      // walk EBR chain (bounded, loop-protected)
      std::uint64_t extBase = e.lba, cur = e.lba;
      std::set<std::uint64_t> seen;
      for (int n = 0; n < kMaxEbrChain; ++n) {
        if (!seen.insert(cur).second) { out.warnings.push_back("EBR chain loops"); break; }
        auto o = checkedMul(cur, ss);
        Bytes ebr(512);
        if (!o || !rangeWithin(*o, 512, src.size()) || !readFully(src, *o, ebr).ok()) { out.warnings.push_back("EBR outside source/unreadable"); break; }
        if (ebr[510] != 0x55 || ebr[511] != 0xAA) { out.warnings.push_back("EBR signature missing"); break; }
        Ent le{ebr[446], ebr[450], le32(ebr.data() + 454), le32(ebr.data() + 458)};
        Ent nx{ebr[462], ebr[466], le32(ebr.data() + 470), le32(ebr.data() + 474)};
        if (le.type && le.cnt) addPart(le, cur, true);
        if (nx.type == 0 || nx.cnt == 0) break;
        cur = extBase + nx.lba;
      }
      continue;
    }
    if (e.type == 0xEE) continue;
    addPart(e, 0, false);
  }
  return out;
}

void annotateFilesystems(SourcePtr src, PartitionScan& scan) {
  for (auto& p : scan.partitions) {
    if (p.lengthByte == 0) continue;
    auto r = BoundedRegion::make(src, p.startByte, p.lengthByte);
    if (!r) continue;
    auto id = identifyFilesystem(*r);
    p.fs = id.type;
    for (auto& e : id.evidence) p.evidence.push_back(std::string(toString(id.type)) + ": " + e);
    if (id.type == FsType::Unknown) {
      // No recognised filesystem: check whether that is because the partition is encrypted,
      // so examiners see "encrypted (LUKS1)" instead of a bare "unknown" (SRS 2.3/9.3).
      auto enc = identifyEncryption(*r);
      if (enc.type != EncryptionType::None) {
        p.warnings.push_back(std::string("partition appears to be encrypted (") + toString(enc.type) + ")");
        for (auto& e : enc.evidence) p.warnings.push_back(std::string(toString(enc.type)) + ": " + e);
        for (auto& n : enc.notes) p.warnings.push_back(n);
      }
    }
  }
}

std::vector<PartitionInfo> scanLostPartitions(SourcePtr src, const PartitionScan& known, const LostScanOptions& opt) {
  std::vector<PartitionInfo> found;
  std::uint32_t ss = src->sectorSize() ? src->sectorSize() : 512;
  std::uint64_t end = opt.rangeEnd ? std::min(opt.rangeEnd, src->size()) : src->size();
  std::uint64_t step = opt.stepBytes ? opt.stepBytes : ss;
  step = std::max<std::uint64_t>(step, ss);
  std::set<std::uint64_t> offsets;
  for (std::uint64_t o = opt.rangeBegin - opt.rangeBegin % ss; o < end; o += step) offsets.insert(o);
  for (std::uint64_t o : {63ull * ss, 2048ull * ss, 4096ull * ss}) if (o >= opt.rangeBegin && o < end) offsets.insert(o);
  std::vector<std::pair<std::uint64_t, std::uint64_t>> covered;
  for (auto& p : known.partitions) if (p.lengthByte) covered.push_back({p.startByte, p.startByte + p.lengthByte});
  int idx = 0;
  for (auto o : offsets) {
    if (opt.cancel && opt.cancel->load()) break;
    bool inside = std::any_of(covered.begin(), covered.end(), [&](auto& c) { return o >= c.first && o < c.second; });
    if (inside) continue;
    auto probe = BoundedRegion::make(src, o, end - o);
    if (!probe) continue;
    auto id = identifyFilesystem(*probe);
    if (id.type == FsType::Unknown || id.confidence == Confidence::Low) continue;
    PartitionInfo p;
    p.index = ++idx; p.scheme = PartScheme::Recovered; p.startByte = o;
    std::uint64_t len = id.volumeBytes ? std::min(id.volumeBytes, end - o) : 0;
    p.lengthByte = len; p.fs = id.type; p.confidence = id.confidence; p.status = "candidate";
    p.typeName = toString(id.type);
    p.evidence = id.evidence; p.warnings = id.warnings;
    p.evidence.push_back("found by filesystem-structure scan, not by a partition table");
    if (len) covered.push_back({o, o + len});
    found.push_back(std::move(p));
  }
  return found;
}

}  // namespace rx
