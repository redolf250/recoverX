#pragma once
// Synthetic fixture builders with known ground truth (SRS 13.2). Nothing here touches real devices.
#include "recoverx/common.hpp"
#include <cstring>

namespace rxt {
using rx::Bytes;

inline void p16(Bytes& b, std::size_t o, std::uint16_t v) { b[o] = std::uint8_t(v & 255); b[o + 1] = std::uint8_t(v >> 8); }
inline void p32(Bytes& b, std::size_t o, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = std::uint8_t((v >> (8 * i)) & 255); }
inline void p64(Bytes& b, std::size_t o, std::uint64_t v) { for (int i = 0; i < 8; ++i) b[o + i] = std::uint8_t((v >> (8 * i)) & 255); }

struct MbrEntry { std::uint8_t type; std::uint32_t lba, count; bool boot = false; };

inline void writeMbr(Bytes& img, const std::vector<MbrEntry>& e, std::size_t sectorOff = 0) {
  std::size_t o = sectorOff * 512;
  for (std::size_t i = 0; i < e.size() && i < 4; ++i) {
    std::size_t x = o + 446 + i * 16;
    img[x] = e[i].boot ? 0x80 : 0; img[x + 4] = e[i].type;
    p32(img, x + 8, e[i].lba); p32(img, x + 12, e[i].count);
  }
  img[o + 510] = 0x55; img[o + 511] = 0xAA;
}

struct GptPart { std::uint8_t typeSeed; std::uint64_t first, last; std::string name; };

inline void writeGpt(Bytes& img, const std::vector<GptPart>& parts, bool primary = true, bool backup = true) {
  const std::uint32_t ss = 512, n = 128, esz = 128;
  std::uint64_t lastLba = img.size() / ss - 1;
  Bytes tbl(n * esz, 0);
  for (std::size_t i = 0; i < parts.size(); ++i) {
    std::uint8_t* e = &tbl[i * esz];
    for (int k = 0; k < 16; ++k) e[k] = std::uint8_t(parts[i].typeSeed + k);
    for (int k = 0; k < 16; ++k) e[16 + k] = std::uint8_t(0x40 + i + k);
    p64(tbl, i * esz + 32, parts[i].first); p64(tbl, i * esz + 40, parts[i].last);
    for (std::size_t c = 0; c < parts[i].name.size(); ++c) p16(tbl, i * esz + 56 + 2 * c, parts[i].name[c]);
  }
  std::uint32_t tcrc = rx::crc32(tbl.data(), tbl.size());
  std::uint64_t tblSectors = n * esz / ss;  // 32
  auto header = [&](std::uint64_t my, std::uint64_t alt, std::uint64_t entriesLba) {
    Bytes h(92, 0);
    std::memcpy(h.data(), "EFI PART", 8);
    p32(h, 8, 0x00010000); p32(h, 12, 92);
    p64(h, 24, my); p64(h, 32, alt);
    p64(h, 40, 2 + tblSectors); p64(h, 48, lastLba - 1 - tblSectors);
    for (int k = 0; k < 16; ++k) h[56 + k] = std::uint8_t(0xA0 + k);
    p64(h, 72, entriesLba); p32(h, 80, n); p32(h, 84, esz); p32(h, 88, tcrc);
    p32(h, 16, rx::crc32(h.data(), h.size()));
    return h;
  };
  if (primary) {
    auto h = header(1, lastLba, 2);
    std::memcpy(&img[512], h.data(), h.size());
    std::memcpy(&img[1024], tbl.data(), tbl.size());
  }
  if (backup) {
    auto h = header(lastLba, 1, lastLba - tblSectors);
    std::memcpy(&img[lastLba * ss], h.data(), h.size());
    std::memcpy(&img[(lastLba - tblSectors) * ss], tbl.data(), tbl.size());
  }
}

// ---- filesystem boot-structure fixtures (identification ground truth) ----
// Returns the volume size in bytes. Image region must be large enough.
inline std::uint64_t writeFat32Boot(Bytes& img, std::size_t off, std::uint32_t totalSectors = 70000) {
  const std::uint32_t rsv = 32, nfat = 2, spc = 1;
  std::uint32_t fatSz = (totalSectors * 4 + 511) / 512 + 8;
  std::uint8_t* b = &img[off];
  b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90; std::memcpy(b + 3, "MSDOS5.0", 8);
  p16(img, off + 11, 512); b[13] = spc; p16(img, off + 14, rsv); b[16] = nfat; b[21] = 0xF8;
  p32(img, off + 32, totalSectors); p32(img, off + 36, fatSz); p32(img, off + 44, 2); p16(img, off + 48, 1); p16(img, off + 50, 6);
  b[66] = 0x29; std::memcpy(b + 71, "RXTESTVOL  ", 11); std::memcpy(b + 82, "FAT32   ", 8);
  b[510] = 0x55; b[511] = 0xAA;
  return std::uint64_t(totalSectors) * 512;
}
inline std::uint64_t writeNtfsBoot(Bytes& img, std::size_t off, std::uint64_t totalSectors = 20000) {
  std::uint8_t* b = &img[off];
  b[0] = 0xEB; b[1] = 0x52; b[2] = 0x90; std::memcpy(b + 3, "NTFS    ", 8);
  p16(img, off + 11, 512); b[13] = 8; b[21] = 0xF8;
  p64(img, off + 40, totalSectors); p64(img, off + 48, 4); p64(img, off + 56, totalSectors / 16);
  b[64] = 0xF6;  // 1024-byte MFT records
  b[510] = 0x55; b[511] = 0xAA;
  return totalSectors * 512;
}
inline std::uint64_t writeExfatBoot(Bytes& img, std::size_t off, std::uint64_t volSectors = 20000) {
  std::uint8_t* b = &img[off];
  b[0] = 0xEB; b[1] = 0x76; b[2] = 0x90; std::memcpy(b + 3, "EXFAT   ", 8);
  p64(img, off + 72, volSectors); p32(img, off + 80, 128); p32(img, off + 84, 256);
  p32(img, off + 88, 2048); p32(img, off + 92, 2000); p32(img, off + 96, 5);
  b[108] = 9; b[109] = 3; b[110] = 1;
  b[510] = 0x55; b[511] = 0xAA;
  return volSectors * 512;
}
// flavor: 2=ext2, 3=ext3 (journal), 4=ext4 (extents,flex_bg,...)
inline std::uint64_t writeExtSuper(Bytes& img, std::size_t off, int flavor, std::uint32_t blocks = 8192) {
  std::size_t s = off + 1024;
  p32(img, s + 0, 2048); p32(img, s + 4, blocks); p32(img, s + 24, 0);  // 1 KiB blocks
  p32(img, s + 32, 8192); p32(img, s + 40, 2048); p16(img, s + 56, 0xEF53); p16(img, s + 58, 1);
  p32(img, s + 76, 1); p16(img, s + 88, 256);
  if (flavor >= 3) p32(img, s + 92, 0x4);
  if (flavor >= 4) { p32(img, s + 96, 0x40 | 0x200); p32(img, s + 100, 0x8 | 0x40); }
  std::memcpy(&img[s + 120], "rxext", 5);
  return std::uint64_t(blocks) * 1024;
}

}  // namespace rxt
