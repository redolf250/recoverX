#pragma once
// Builds FAT32 volumes with exact ground truth (SRS 13.2). Mimics what drivers do on delete:
// directory entries get 0xE5 and the FAT chain is zeroed; data clusters stay untouched.
#include <algorithm>
#include "fixtures.hpp"
#include "recoverx/sha256.hpp"
#include <array>
#include <map>

namespace rxt {

struct FileRef {
  std::uint32_t dir = 0;
  std::vector<std::pair<std::uint32_t, std::size_t>> entryPos;   // (dir cluster, byte offset in cluster) of each entry (LFN..., short)
  std::vector<std::uint32_t> chain;
  Bytes data;
  bool isDir = false;
  std::uint32_t first = 0;
};

class Fat32Builder {
 public:
  Bytes img;
  std::uint32_t total, rsv = 32, nfat = 2, fatSz;
  std::uint64_t dataStart;
  std::uint32_t nextFree = 3;
  std::map<std::uint32_t, std::vector<std::uint32_t>> dirChains;
  std::map<std::uint32_t, std::size_t> dirUsed;   // entries used per directory

  explicit Fat32Builder(std::uint32_t totalSectors = 70000) : total(totalSectors) {
    img.assign(std::size_t(total) * 512, 0);
    writeFat32Boot(img, 0, total);
    fatSz = (total * 4 + 511) / 512 + 8;
    dataStart = std::uint64_t(rsv + nfat * fatSz) * 512;
    setFat(0, 0x0FFFFFF8); setFat(1, 0x0FFFFFFF);
    setFat(2, 0x0FFFFFFF);                 // root directory (single cluster initially)
    dirChains[2] = {2}; dirUsed[2] = 0;
  }
  std::uint64_t clusterOffset(std::uint32_t c) const { return dataStart + std::uint64_t(c - 2) * 512; }

  void setFat(std::uint32_t c, std::uint32_t v) {
    for (std::uint32_t f = 0; f < nfat; ++f) p32(img, std::size_t(rsv + f * fatSz) * 512 + std::size_t(c) * 4, v);
  }
  std::uint32_t getFat(std::uint32_t c) const { return rx::le32(&img[std::size_t(rsv) * 512 + std::size_t(c) * 4]) & 0x0FFFFFFF; }
  std::uint32_t allocCluster() { return nextFree++; }

  std::vector<std::uint32_t> allocChain(std::size_t n, bool fragmented = false) {
    std::vector<std::uint32_t> ch;
    for (std::size_t i = 0; i < n; ++i) {
      if (fragmented && i == n / 2 && n > 3) nextFree += 7;   // leave a gap => non-contiguous
      ch.push_back(allocCluster());
    }
    for (std::size_t i = 0; i < ch.size(); ++i) setFat(ch[i], i + 1 < ch.size() ? ch[i + 1] : 0x0FFFFFFF);
    return ch;
  }

  static std::array<std::uint8_t, 11> mk83(const std::string& base, const std::string& ext) {
    std::array<std::uint8_t, 11> n; n.fill(' ');
    for (std::size_t i = 0; i < base.size() && i < 8; ++i) n[i] = std::uint8_t(base[i]);
    for (std::size_t i = 0; i < ext.size() && i < 3; ++i) n[8 + i] = std::uint8_t(ext[i]);
    return n;
  }
  static std::uint8_t lfnSum(const std::array<std::uint8_t, 11>& n) {
    std::uint8_t s = 0;
    for (auto c : n) s = std::uint8_t(((s & 1) ? 0x80 : 0) + (s >> 1) + c);
    return s;
  }

  std::pair<std::uint32_t, std::size_t> reserveEntry(std::uint32_t dir) {
    std::size_t idx = dirUsed[dir]++;
    std::size_t perCluster = 512 / 32;
    while (dirChains[dir].size() * perCluster <= idx) {
      auto c = allocCluster();
      setFat(dirChains[dir].back(), c); setFat(c, 0x0FFFFFFF);
      dirChains[dir].push_back(c);
    }
    return {dirChains[dir][idx / perCluster], (idx % perCluster) * 32};
  }

  FileRef addEntry(std::uint32_t dir, const std::array<std::uint8_t, 11>& n83, const std::string& longName, bool isDir,
                   std::uint32_t firstCluster, std::uint32_t size) {
    FileRef ref; ref.dir = dir; ref.isDir = isDir; ref.first = firstCluster;
    std::vector<std::array<std::uint8_t, 32>> entries;
    if (!longName.empty()) {
      std::vector<std::uint16_t> u;
      for (unsigned char c : longName) u.push_back(c);
      std::size_t parts = (u.size() + 12) / 13;
      for (std::size_t pi = parts; pi-- > 0;) {
        std::array<std::uint8_t, 32> e{};
        e[0] = std::uint8_t((pi + 1) | (pi + 1 == parts ? 0x40 : 0)); e[11] = 0x0F; e[13] = lfnSum(n83);
        static const int offs[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
        for (int k = 0; k < 13; ++k) {
          std::size_t ci = pi * 13 + k;
          std::uint16_t ch = ci < u.size() ? u[ci] : (ci == u.size() ? 0 : 0xFFFF);
          e[offs[k]] = ch & 255; e[offs[k] + 1] = ch >> 8;
        }
        entries.push_back(e);
      }
    }
    std::array<std::uint8_t, 32> s{};
    std::copy(n83.begin(), n83.end(), s.begin());
    s[11] = isDir ? 0x10 : 0x20;
    std::uint16_t date = (46 << 9) | (12 << 5) | 15, tm = (10 << 11) | (20 << 5) | 15;
    s[22] = tm & 255; s[23] = tm >> 8; s[24] = date & 255; s[25] = date >> 8;
    s[20] = (firstCluster >> 16) & 255; s[21] = (firstCluster >> 24) & 255; s[26] = firstCluster & 255; s[27] = (firstCluster >> 8) & 255;
    for (int i = 0; i < 4; ++i) s[28 + i] = std::uint8_t((size >> (8 * i)) & 255);
    entries.push_back(s);
    for (auto& e : entries) {
      auto pos = reserveEntry(dir);
      std::copy(e.begin(), e.end(), img.begin() + std::ptrdiff_t(clusterOffset(pos.first) + pos.second));
      ref.entryPos.push_back(pos);
    }
    return ref;
  }

  std::uint32_t mkdir(std::uint32_t parent, const std::string& name83base, FileRef* out = nullptr, const std::string& longName = "") {
    auto c = allocCluster(); setFat(c, 0x0FFFFFFF);
    dirChains[c] = {c}; dirUsed[c] = 0;
    // '.' and '..'
    auto dot = mk83(".", ""), dotdot = mk83("..", "");
    addEntry(c, dot, "", true, c, 0);
    addEntry(c, dotdot, "", true, parent == 2 ? 0 : parent, 0);
    auto ref = addEntry(parent, mk83(name83base, ""), longName, true, c, 0);
    ref.chain = {c};
    if (out) *out = ref;
    return c;
  }

  FileRef addFile(std::uint32_t dir, const std::string& base, const std::string& ext, const Bytes& data,
                  const std::string& longName = "", bool fragmented = false) {
    std::size_t n = (data.size() + 511) / 512;
    std::vector<std::uint32_t> ch;
    if (n) ch = allocChain(n, fragmented);
    for (std::size_t i = 0; i < ch.size(); ++i) {
      std::size_t len = std::min<std::size_t>(512, data.size() - i * 512);
      std::copy_n(data.begin() + std::ptrdiff_t(i * 512), len, img.begin() + std::ptrdiff_t(clusterOffset(ch[i])));
    }
    auto ref = addEntry(dir, mk83(base, ext), longName, false, ch.empty() ? 0 : ch[0], std::uint32_t(data.size()));
    ref.chain = ch; ref.data = data;
    return ref;
  }

  // Emulates deletion by an OS driver.
  void remove(const FileRef& r) {
    for (auto& p : r.entryPos) img[std::size_t(clusterOffset(p.first)) + p.second] = 0xE5;
    for (auto c : r.chain) if (!r.isDir) setFat(c, 0);
  }
  // Allocate clusters and overwrite them, as if a later file reused freed space.
  void overwriteCluster(std::uint32_t c, std::uint8_t fill) {
    std::fill_n(img.begin() + std::ptrdiff_t(clusterOffset(c)), 512, fill);
    setFat(c, 0x0FFFFFFF);
  }
};

}  // namespace rxt
