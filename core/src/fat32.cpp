#include "recoverx/fat32.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_set>

namespace rx {
namespace {

struct Geo {
  std::uint32_t bps = 0, spc = 0, rsv = 0, nfat = 0, fatSz = 0, root = 0;
  std::uint64_t totalSectors = 0, fatStart = 0, dataStart = 0, clusters = 0, clusterBytes = 0;
};

class Vol {
 public:
  Vol(IBlockSource& s, const Fat32Options& o, Fat32Result& r) : src_(s), opt_(o), res_(r) {}
  Geo g;

  bool init() {
    Bytes b(512);
    if (!readFully(src_, 0, b).ok()) { res_.error = "boot sector unreadable"; return false; }
    g.bps = le16(&b[11]); g.spc = b[13]; g.rsv = le16(&b[14]); g.nfat = b[16];
    g.fatSz = le32(&b[36]); g.root = le32(&b[44]); g.totalSectors = le32(&b[32]);
    if (g.bps < 512 || g.bps > 4096 || (g.bps & (g.bps - 1)) || !g.spc || (g.spc & (g.spc - 1)) || g.spc > 128 ||
        !g.rsv || !g.nfat || !g.fatSz || !g.totalSectors) { res_.error = "invalid FAT32 BPB"; return false; }
    g.fatStart = std::uint64_t(g.rsv) * g.bps;
    std::uint64_t dataSectors = g.totalSectors > g.rsv + std::uint64_t(g.nfat) * g.fatSz
                                    ? g.totalSectors - g.rsv - std::uint64_t(g.nfat) * g.fatSz : 0;
    g.dataStart = (std::uint64_t(g.rsv) + std::uint64_t(g.nfat) * g.fatSz) * g.bps;
    g.clusters = dataSectors / g.spc;
    g.clusterBytes = std::uint64_t(g.spc) * g.bps;
    if (g.clusters < 65525 || g.root < 2 || g.root >= g.clusters + 2) { res_.error = "FAT32 geometry inconsistent"; return false; }
    if (g.dataStart + g.clusters * g.clusterBytes > src_.size() + g.clusterBytes) warn("volume larger than the region it was read from");
    return true;
  }

  void warn(const std::string& w) { if (res_.warnings.size() < 200) res_.warnings.push_back(w); }

  std::uint64_t clusterOffset(std::uint32_t c) const { return g.dataStart + std::uint64_t(c - 2) * g.clusterBytes; }
  bool validCluster(std::uint32_t c) const { return c >= 2 && c < g.clusters + 2; }

  // FAT entry for cluster c (first FAT). Returns false if the FAT could not be read.
  bool fat(std::uint32_t c, std::uint32_t& v) {
    if (c >= g.clusters + 2) return false;
    std::uint64_t pos = g.fatStart + std::uint64_t(c) * 4;
    if (pos + 4 > g.fatStart + std::uint64_t(g.fatSz) * g.bps) return false;
    std::uint64_t page = pos / 4096;
    if (page != cachePage_) {
      cache_.assign(4096, 0);
      std::uint64_t off = page * 4096;
      std::uint64_t lim = g.fatStart + std::uint64_t(g.fatSz) * g.bps;
      std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(4096, lim - off));
      auto r = src_.read(off, MutByteSpan(cache_.data(), n));
      if (!r.ok()) { cachePage_ = ~0ull; return false; }
      cachePage_ = page;
    }
    v = le32(&cache_[pos % 4096]) & 0x0FFFFFFF;
    return true;
  }

  // Follows an allocated chain; returns clusters (bounded, loop safe). `clean` is false if the
  // chain is broken, loops or has an invalid pointer.
  std::vector<std::uint32_t> chain(std::uint32_t start, std::uint64_t maxClusters, bool& clean) {
    std::vector<std::uint32_t> out;
    clean = false;
    std::uint32_t c = start;
    std::unordered_set<std::uint32_t> seen;
    while (out.size() < maxClusters) {
      if (!validCluster(c) || !seen.insert(c).second) return out;
      out.push_back(c);
      std::uint32_t nx;
      if (!fat(c, nx)) return out;
      if (nx >= 0x0FFFFFF8) { clean = true; return out; }
      if (nx == 0 || nx == 1 || nx == 0x0FFFFFF7) return out;
      c = nx;
    }
    return out;
  }

  IBlockSource& src_;
  const Fat32Options& opt_;
  Fat32Result& res_;
  std::uint64_t cachePage_ = ~0ull;
  Bytes cache_;
};

std::string cpToUtf8(std::uint32_t cp) {
  std::string s;
  if (cp < 0x80) s += static_cast<char>(cp);
  else if (cp < 0x800) { s += static_cast<char>(0xC0 | (cp >> 6)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
  else if (cp < 0x10000) { s += static_cast<char>(0xE0 | (cp >> 12)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
  else { s += static_cast<char>(0xF0 | (cp >> 18)); s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
  return s;
}
std::string utf16ToUtf8(const std::vector<std::uint16_t>& u) {
  std::string s;
  for (std::size_t i = 0; i < u.size(); ++i) {
    std::uint32_t c = u[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < u.size() && u[i + 1] >= 0xDC00 && u[i + 1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1] - 0xDC00); ++i; }
    else if (c >= 0xD800 && c < 0xE000) c = '?';
    s += cpToUtf8(c);
  }
  return s;
}

std::uint8_t lfnChecksum(const std::uint8_t* n11) {
  std::uint8_t sum = 0;
  for (int i = 0; i < 11; ++i) sum = static_cast<std::uint8_t>(((sum & 1) ? 0x80 : 0) + (sum >> 1) + n11[i]);
  return sum;
}

std::string shortName(const std::uint8_t* e, bool deleted, bool& inferred) {
  std::string base(reinterpret_cast<const char*>(e), 8), ext(reinterpret_cast<const char*>(e + 8), 3);
  inferred = false;
  if (deleted) { base[0] = '_'; inferred = true; }
  else if (static_cast<std::uint8_t>(base[0]) == 0x05) base[0] = static_cast<char>(0xE5);
  while (!base.empty() && base.back() == ' ') base.pop_back();
  while (!ext.empty() && ext.back() == ' ') ext.pop_back();
  for (auto& c : base) if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) == 127) c = '_';
  for (auto& c : ext) if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) == 127) c = '_';
  return ext.empty() ? base : base + "." + ext;
}

std::string fatTime(std::uint16_t d, std::uint16_t t) {
  if (!d) return {};
  char b[32];
  std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d", 1980 + (d >> 9), (d >> 5) & 15, d & 31, t >> 11, (t >> 5) & 63, (t & 31) * 2);
  return b;
}

struct Walker {
  Vol& v;
  Fat32Result& res;
  std::uint64_t nextId = 1;
  std::uint32_t entriesSeen = 0;
  std::unordered_set<std::uint32_t> visitedDirs;
  std::vector<bool> claimed;   // clusters claimed by allocated files (for deleted-file overwrite checks)

  void addFinding(Finding f) {
    f.id = nextId++;
    res.findings.push_back(std::move(f));
  }

  void walkDir(std::uint32_t startCluster, const std::string& path, bool pathOriginal, bool dirDeleted, std::uint32_t depth) {
    if (v.opt_.cancel && v.opt_.cancel->load()) return;
    if (depth > v.opt_.maxDepth) { v.warn("directory depth limit reached at " + path); return; }
    if (!visitedDirs.insert(startCluster).second) { v.warn("directory loop or revisit at " + path); return; }
    std::vector<std::uint32_t> clusters;
    bool clean = true;
    if (dirDeleted) {
      // FAT chain is gone; a deleted directory almost always fits in one cluster - read it only.
      clusters.push_back(startCluster);
    } else {
      clusters = v.chain(startCluster, v.opt_.maxDirEntries / 16 + 1, clean);
      if (!clean) v.warn("directory chain damaged or unterminated at " + (path.empty() ? "/" : path));
    }
    std::vector<std::uint16_t> lfn;       // accumulates (reverse order)
    std::vector<std::vector<std::uint16_t>> lfnParts;
    std::uint8_t lfnSum = 0; bool lfnOk = false; int lfnExpect = 0;
    Bytes buf(static_cast<std::size_t>(v.g.clusterBytes));
    for (auto cl : clusters) {
      auto r = readFully(v.src_, v.clusterOffset(cl), buf);
      if (!r.ok()) { v.warn("directory cluster " + std::to_string(cl) + " unreadable (" + toString(r.code) + ")"); continue; }
      for (std::size_t o = 0; o + 32 <= buf.size(); o += 32) {
        const std::uint8_t* e = &buf[o];
        if (++entriesSeen > v.opt_.maxDirEntries) { v.warn("entry limit reached"); return; }
        if (e[0] == 0x00) { lfnParts.clear(); lfnOk = false; break; }     // end of directory
        std::uint8_t attr = e[11];
        bool deleted = e[0] == 0xE5;
        if (attr == 0x0F) {                                               // long-name entry
          int seq = e[0] & 0x3F;
          bool last = (e[0] & 0x40) != 0;
          if (last && !deleted) { lfnParts.clear(); lfnSum = e[13]; lfnOk = true; lfnExpect = seq; }
          else if (deleted && lfnParts.empty()) { lfnSum = e[13]; lfnOk = true; lfnExpect = 0; }
          if (!lfnOk || e[13] != lfnSum) { lfnOk = false; lfnParts.clear(); continue; }
          std::vector<std::uint16_t> part;
          static const int offs[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
          for (int k = 0; k < 13; ++k) {
            std::uint16_t ch = le16(e + offs[k]);
            if (ch == 0 || ch == 0xFFFF) break;
            part.push_back(ch);
          }
          lfnParts.push_back(std::move(part));
          (void)lfnExpect;
          continue;
        }
        if (attr & 0x08) { lfnParts.clear(); lfnOk = false; continue; }   // volume label
        // assemble candidate long name
        std::string longName;
        bool haveLong = false;
        if (lfnOk && !lfnParts.empty()) {
          std::vector<std::uint16_t> all;
          for (auto it = lfnParts.rbegin(); it != lfnParts.rend(); ++it) all.insert(all.end(), it->begin(), it->end());
          longName = utf16ToUtf8(all);
          haveLong = true;
        }
        bool nameInferred = false;
        std::string nm = shortName(e, deleted, nameInferred);
        bool nameVerified = false;
        if (haveLong) {
          std::uint8_t sum = lfnChecksum(e);
          if (!deleted && sum == lfnSum) { nm = longName; nameVerified = true; nameInferred = false; }
          else if (deleted) {
            // the short entry lost its first byte; try to restore it from the long name to verify the checksum
            std::uint8_t tmp[11]; std::memcpy(tmp, e, 11);
            for (unsigned char cand : {static_cast<unsigned char>(longName.empty() ? '_' : longName[0]),
                                       static_cast<unsigned char>(longName.empty() ? '_' : std::toupper(static_cast<unsigned char>(longName[0])))}) {
              tmp[0] = cand;
              if (lfnChecksum(tmp) == lfnSum) { nm = longName; nameVerified = true; nameInferred = false; break; }
            }
            if (!nameVerified) { nm = longName; nameInferred = true; }   // long name present but checksum could not be confirmed
          } else { nameInferred = true; }
        }
        lfnParts.clear(); lfnOk = false;
        if (attr & 0x10) {                                                // directory
          if (nm == "." || nm == "..") continue;
          std::uint32_t sc = (std::uint32_t(le16(e + 20)) << 16) | le16(e + 26);
          std::string sub = path.empty() ? nm : path + "/" + nm;
          if (!v.validCluster(sc)) { v.warn("directory '" + sub + "' has invalid start cluster"); continue; }
          if (deleted || dirDeleted) {
            // only descend if the first entries still look like a directory ('.' referencing itself)
            Bytes head(32);
            if (readFully(v.src_, v.clusterOffset(sc), head).ok() && std::memcmp(head.data(), ".          ", 11) == 0 &&
                ((std::uint32_t(le16(&head[20])) << 16) | le16(&head[26])) == sc)
              walkDir(sc, sub, pathOriginal && !nameInferred, true, depth + 1);
            else v.warn("deleted directory '" + sub + "' no longer intact; contents skipped");
          } else {
            walkDir(sc, sub, pathOriginal && !nameInferred, false, depth + 1);
          }
          continue;
        }
        // ---- regular file ----
        std::uint32_t size = le32(e + 28);
        std::uint32_t sc = (std::uint32_t(le16(e + 20)) << 16) | le16(e + 26);
        bool isDeleted = deleted || dirDeleted;
        if (!isDeleted && !v.opt_.includeAllocated) continue;
        Finding f;
        f.method = Method::Metadata;
        f.state = isDeleted ? FileState::Deleted : FileState::Allocated;
        f.name = nm; f.path = path;
        f.nameIsOriginal = !nameInferred; f.pathIsOriginal = pathOriginal;
        f.modified = fatTime(le16(e + 24), le16(e + 22));
        f.size = size; f.scanMethod = isDeleted ? "fat32-deleted-entry" : "fat32-allocated-entry";
        auto dot = nm.rfind('.');
        if (dot != std::string::npos && dot + 1 < nm.size()) { f.fileType = nm.substr(dot + 1); for (auto& c : f.fileType) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
        if (nameInferred && isDeleted && !haveLong) f.warnings.push_back("first character of the 8.3 name was erased on deletion and is shown as '_'");
        if (haveLong && nameVerified) f.rationale = "long file name verified by checksum";
        if (size == 0) {
          f.completeness = Completeness::Complete; f.confidence = isDeleted ? Confidence::Medium : Confidence::High;
          f.rationale += (f.rationale.empty() ? "" : "; ") + std::string("empty file");
          addFinding(std::move(f));
          continue;
        }
        if (!v.validCluster(sc)) {
          f.completeness = Completeness::Partial; f.confidence = Confidence::Low;
          f.warnings.push_back("start cluster invalid; data location unknown");
          addFinding(std::move(f));
          continue;
        }
        std::uint64_t need = (std::uint64_t(size) + v.g.clusterBytes - 1) / v.g.clusterBytes;
        if (std::uint64_t(size) > v.opt_.maxFileBytes) { f.completeness = Completeness::Uncertain; f.confidence = Confidence::Low; f.warnings.push_back("size exceeds configured limit"); addFinding(std::move(f)); continue; }
        if (!isDeleted) {
          bool clean = false;
          auto ch = v.chain(sc, need + 1, clean);
          // allocated file: chain must have `need` clusters and then terminate
          std::vector<Extent> ex;
          std::uint64_t remaining = size;
          for (std::size_t i = 0; i < ch.size() && i < need; ++i) {
            std::uint64_t len = std::min<std::uint64_t>(remaining, v.g.clusterBytes);
            std::uint64_t so = v.opt_.baseOffset + v.clusterOffset(ch[i]);
            if (!ex.empty() && ex.back().sourceOffset + ex.back().length == so && ex.back().length % v.g.clusterBytes == 0) ex.back().length += len;
            else ex.push_back({so, len});
            remaining -= len;
          }
          f.extents = ex;
          f.sourceOffset = ex.empty() ? 0 : ex.front().sourceOffset;
          if (ch.size() >= need && remaining == 0) {
            f.completeness = Completeness::Complete; f.confidence = Confidence::High;
            f.rationale += (f.rationale.empty() ? "" : "; ") + std::string("allocation chain consistent with directory size");
          } else {
            f.completeness = Completeness::Partial; f.confidence = Confidence::Low;
            f.warnings.push_back("allocation chain shorter than file size or damaged");
          }
        } else {
          // Deleted: FAT chain was cleared. Assume contiguous allocation starting at the first cluster.
          bool inRange = std::uint64_t(sc) - 2 + need <= v.g.clusters;
          std::uint64_t inUse = 0;
          if (inRange) {
            for (std::uint64_t i = 0; i < need; ++i) {
              std::uint32_t val;
              if (!v.fat(sc + static_cast<std::uint32_t>(i), val) || val != 0) ++inUse;
            }
          }
          if (!inRange) {
            f.completeness = Completeness::Partial; f.confidence = Confidence::Low;
            f.warnings.push_back("contiguous run would extend beyond the volume");
            need = std::min<std::uint64_t>(need, v.g.clusters - (sc - 2));
          }
          std::uint64_t len = inRange ? size : need * v.g.clusterBytes;
          f.extents.push_back({v.opt_.baseOffset + v.clusterOffset(sc), len});
          f.sourceOffset = f.extents[0].sourceOffset;
          if (inRange && inUse == 0) {
            f.completeness = Completeness::Uncertain; f.confidence = Confidence::Medium;
            f.rationale += (f.rationale.empty() ? "" : "; ") + std::string("deleted entry intact; all clusters unallocated (assumes contiguous layout)");
            f.warnings.push_back("FAT chain was erased on deletion; fragmentation cannot be detected");
          } else if (inRange) {
            f.completeness = Completeness::Partial; f.confidence = Confidence::Low;
            f.warnings.push_back(std::to_string(inUse) + " of " + std::to_string(need) + " clusters have been reallocated; content likely overwritten");
          }
        }
        addFinding(std::move(f));
      }
    }
  }
};

}  // namespace

Fat32Result analyzeFat32(IBlockSource& region, const Fat32Options& opt) {
  Fat32Result res;
  res.identity = identifyFilesystem(region);
  Vol v(region, opt, res);
  if (!v.init()) return res;
  Walker w{v, res, 1, 0, {}, {}};
  w.walkDir(v.g.root, "", true, false, 0);
  res.ok = true;
  return res;
}

}  // namespace rx
