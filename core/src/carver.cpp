#include "recoverx/carver.hpp"
#include "recoverx/sha256.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace rx {
namespace {

constexpr std::uint64_t MiB = 1ull << 20;

// ---- bounded random-access reader with a small cache ----
class Reader {
 public:
  Reader(IBlockSource& s, std::uint64_t begin, std::uint64_t limit) : s_(s), begin_(begin), limit_(std::min(limit, s.size())) {}
  std::uint64_t limit() const { return limit_; }
  bool error() const { return err_; }
  ErrorCode lastError() const { return code_; }

  // returns byte value or -1 if outside limit / unreadable
  int at(std::uint64_t off) {
    if (off >= limit_) return -1;
    if (!fill(off)) return -1;
    return cache_[static_cast<std::size_t>(off - cacheOff_)];
  }
  bool read(std::uint64_t off, std::uint8_t* out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) { int b = at(off + i); if (b < 0) return false; out[i] = static_cast<std::uint8_t>(b); }
    return true;
  }
  std::uint32_t be32(std::uint64_t off, bool& ok) { std::uint8_t b[4]; ok = read(off, b, 4); return ok ? (std::uint32_t(b[0]) << 24 | std::uint32_t(b[1]) << 16 | std::uint32_t(b[2]) << 8 | b[3]) : 0; }
  std::optional<std::uint64_t> find(const char* pat, std::uint64_t from, std::uint64_t to) { return find(pat, std::strlen(pat), from, to); }
  // Finds `pat` in [from, to). Returns offset or nullopt; sets error() if a read failed.
  std::optional<std::uint64_t> find(const char* pat, std::size_t n, std::uint64_t from, std::uint64_t to) {
    to = std::min(to, limit_);
    Bytes buf(1 << 16);
    std::uint64_t pos = from;
    while (pos + n <= to) {
      std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), to - pos));
      auto r = s_.read(pos, MutByteSpan(buf.data(), chunk));
      if (!r.ok()) { err_ = true; code_ = r.code; return std::nullopt; }
      auto* hit = static_cast<const std::uint8_t*>(memmem_(buf.data(), chunk, pat, n));
      if (hit) return pos + static_cast<std::uint64_t>(hit - buf.data());
      if (pos + chunk >= to) break;
      pos += chunk - (n - 1);
    }
    return std::nullopt;
  }

 private:
  static const void* memmem_(const void* h, std::size_t hl, const void* nd, std::size_t nl) {
    if (nl > hl) return nullptr;
    auto* hh = static_cast<const std::uint8_t*>(h);
    auto* nn = static_cast<const std::uint8_t*>(nd);
    for (std::size_t i = 0; i + nl <= hl; ++i)
      if (hh[i] == nn[0] && std::memcmp(hh + i, nn, nl) == 0) return hh + i;
    return nullptr;
  }
  bool fill(std::uint64_t off) {
    if (!cache_.empty() && off >= cacheOff_ && off < cacheOff_ + cache_.size()) return true;
    std::uint64_t start = off - off % 4096;
    std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(1 << 16, limit_ - start));
    Bytes tmp(n);
    auto r = s_.read(start, MutByteSpan(tmp.data(), n));
    if (r.bytes <= off - start) { err_ = true; code_ = r.code == ErrorCode::Ok ? ErrorCode::ShortRead : r.code; return false; }
    tmp.resize(r.bytes);
    cache_ = std::move(tmp); cacheOff_ = start;
    return true;
  }
  IBlockSource& s_;
  std::uint64_t begin_, limit_;
  Bytes cache_;
  std::uint64_t cacheOff_ = 0;
  bool err_ = false;
  ErrorCode code_ = ErrorCode::Ok;
};

struct Cand {
  bool valid = false;
  std::uint64_t length = 0;
  Completeness comp = Completeness::Unvalidated;
  Confidence conf = Confidence::Unverified;
  std::string type;        // overrides signature type (docx etc.)
  std::string note;
};

// ================= JPEG =================
Cand validateJpeg(Reader& r, std::uint64_t off) {
  Cand c; c.type = "jpeg";
  std::uint64_t pos = off + 2;
  bool sof = false, sos = false;
  auto truncated = [&](const char* why) {
    pos = std::min(pos, r.limit());
    if (!sof) return c;
    c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low;
    c.note = std::string("truncated: ") + why; return c;
  };
  for (int guard = 0; guard < 1000000; ++guard) {
    int b = r.at(pos);
    if (b < 0) return truncated("data ended or unreadable");
    if (b != 0xFF) return truncated("marker expected");
    int m;
    do { ++pos; m = r.at(pos); if (m < 0) return truncated("data ended or unreadable"); } while (m == 0xFF);
    ++pos;
    if (m == 0xD9) {
      if (!sof) return c;
      c.valid = true; c.length = pos - off; c.comp = Completeness::Complete;
      c.conf = sos ? Confidence::High : Confidence::Medium; c.note = sos ? "valid marker structure with SOF, SOS and EOI" : "EOI before scan data";
      return c;
    }
    if (m == 0xD8) return truncated("unexpected SOI");
    if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
    bool ok1, ok2; (void)ok1; (void)ok2;
    int l1 = r.at(pos), l2 = r.at(pos + 1);
    if (l1 < 0 || l2 < 0) return truncated("segment length unreadable");
    std::uint32_t L = std::uint32_t(l1) << 8 | std::uint32_t(l2);
    if (L < 2) return truncated("invalid segment length");
    if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
      std::uint8_t h[6];
      if (L < 8 || !r.read(pos + 2, h, 6)) return truncated("bad SOF");
      std::uint32_t hgt = std::uint32_t(h[1]) << 8 | h[2], wid = std::uint32_t(h[3]) << 8 | h[4];
      if (!hgt && !wid) return truncated("zero dimensions");
      if (wid == 0 || h[5] == 0 || h[5] > 4) { if (!sof) return c; }
      sof = true;
    }
    pos += L;
    if (m == 0xDA) {
      sos = true;
      // entropy-coded data until the next real marker
      for (;;) {
        int c0 = r.at(pos);
        if (c0 < 0) return truncated("scan data ended or unreadable");
        if (c0 != 0xFF) { ++pos; continue; }
        int n = r.at(pos + 1);
        if (n < 0) return truncated("scan data ended or unreadable");
        if (n == 0 || (n >= 0xD0 && n <= 0xD7)) { pos += 2; continue; }
        if (n == 0xFF) { ++pos; continue; }
        break;
      }
    }
  }
  return truncated("structure too deep");
}

// ================= PNG =================
Cand validatePng(Reader& r, std::uint64_t off) {
  Cand c; c.type = "png";
  std::uint64_t pos = off + 8;
  bool sawIhdr = false;
  for (int guard = 0; guard < 1000000; ++guard) {
    bool ok;
    std::uint32_t len = r.be32(pos, ok);
    std::uint8_t type[4];
    if (!ok || !r.read(pos + 4, type, 4)) {
      if (sawIhdr) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "truncated before IEND"; }
      return c;
    }
    bool alpha = true;
    for (auto t : type) if (!((t >= 'A' && t <= 'Z') || (t >= 'a' && t <= 'z'))) alpha = false;
    if (!alpha || len > 0x7FFFFFFFu || (!sawIhdr && (std::memcmp(type, "IHDR", 4) != 0 || len != 13))) {
      if (sawIhdr) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "invalid chunk header"; }
      return c;
    }
    std::uint64_t dataStart = pos + 8;
    if (dataStart + len + 4 > r.limit()) {
      if (sawIhdr) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "chunk extends beyond available data"; }
      return c;
    }
    std::uint32_t crc = crc32(type, 4);
    std::uint8_t buf[4096];
    for (std::uint64_t d = 0; d < len; ) {
      std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(sizeof buf, len - d));
      if (!r.read(dataStart + d, buf, n)) { if (sawIhdr) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "unreadable chunk data"; } return c; }
      crc = crc32(buf, n, crc);
      d += n;
    }
    std::uint32_t stored = r.be32(dataStart + len, ok);
    if (!ok || stored != crc) {
      if (sawIhdr) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "chunk CRC mismatch (corruption)"; }
      return c;
    }
    sawIhdr = true;
    pos = dataStart + len + 4;
    if (std::memcmp(type, "IEND", 4) == 0) {
      c.valid = true; c.length = pos - off; c.comp = Completeness::Complete; c.conf = Confidence::High; c.note = "all chunk CRCs valid through IEND";
      return c;
    }
  }
  return c;
}

// ================= PDF =================
Cand validatePdf(Reader& r, std::uint64_t off, std::uint64_t maxEnd) {
  Cand c; c.type = "pdf";
  int d1 = r.at(off + 5), dot = r.at(off + 6), d2 = r.at(off + 7);
  if (d1 < '1' || d1 > '2' || dot != '.' || d2 < '0' || d2 > '9') return c;
  auto obj = r.find("obj", off, std::min(off + 8192, maxEnd));
  if (!obj) return c;                                    // no object syntax near the start: reject
  std::uint64_t bound = maxEnd;
  if (auto nx = r.find("%PDF-", off + 8, maxEnd)) bound = *nx;
  std::optional<std::uint64_t> last;
  for (std::uint64_t from = off; ; ) {
    auto h = r.find("%%EOF", from, bound);
    if (!h) break;
    last = h; from = *h + 5;
  }
  if (last) {
    std::uint64_t end = *last + 5;
    int e1 = r.at(end);
    if (e1 == '\r') { ++end; if (r.at(end) == '\n') ++end; } else if (e1 == '\n') ++end;
    c.valid = true; c.length = end - off; c.comp = Completeness::Complete; c.conf = Confidence::Medium;
    c.note = "ends at last %%EOF marker; incremental updates and trailing data cannot be fully excluded";
  } else {
    c.valid = true; c.length = bound - off; c.comp = Completeness::Partial; c.conf = Confidence::Low;
    c.note = "no %%EOF marker found before next header or limit";
  }
  return c;
}

// ================= ZIP / OOXML =================
Cand validateZip(Reader& r, std::uint64_t off, std::uint64_t maxEnd) {
  Cand c; c.type = "zip";
  std::uint8_t lh[30];
  if (!r.read(off, lh, 30)) return c;
  std::uint16_t nameLen = le16(lh + 26), method = le16(lh + 8);
  if (method > 99 || nameLen == 0 || nameLen > 1024 || off + 30 + nameLen > maxEnd) return c;
  std::uint64_t from = off + 30;
  for (;;) {
    auto hit = r.find("PK\x05\x06", 4, from, maxEnd);
    if (!hit) break;
    std::uint8_t e[22];
    if (r.read(*hit, e, 22)) {
      std::uint16_t entries = le16(e + 10), commentLen = le16(e + 20);
      std::uint32_t cdSize = le32(e + 12), cdOff = le32(e + 16);
      bool plausible = std::uint64_t(cdOff) + cdSize == *hit - off && entries > 0;
      std::uint8_t sig[4];
      if (plausible && r.read(off + cdOff, sig, 4) && std::memcmp(sig, "PK\x01\x02", 4) == 0) {
        std::uint64_t end = *hit + 22 + commentLen;
        c.valid = true; c.length = std::min(end, maxEnd) - off;
        c.comp = end <= maxEnd ? Completeness::Complete : Completeness::Partial;
        c.conf = end <= maxEnd ? Confidence::High : Confidence::Low;
        c.note = end <= maxEnd ? "end-of-central-directory consistent with central directory" : "archive comment truncated";
        // classify by central directory names
        std::uint64_t p = off + cdOff;
        bool word = false, xl = false, ppt = false, jar = false, apk = false, content = false;
        for (std::uint32_t i = 0; i < entries && i < 2000 && p + 46 <= *hit; ++i) {
          std::uint8_t ch[46];
          if (!r.read(p, ch, 46) || std::memcmp(ch, "PK\x01\x02", 4) != 0) break;
          std::uint16_t nl = le16(ch + 28), xl2 = le16(ch + 30), cl = le16(ch + 32);
          std::string name(nl, '\0');
          if (nl > 512 || !r.read(p + 46, reinterpret_cast<std::uint8_t*>(name.data()), nl)) break;
          if (name.rfind("word/", 0) == 0) word = true;
          if (name.rfind("xl/", 0) == 0) xl = true;
          if (name.rfind("ppt/", 0) == 0) ppt = true;
          if (name == "[Content_Types].xml") content = true;
          if (name == "META-INF/MANIFEST.MF") jar = true;
          if (name == "AndroidManifest.xml") apk = true;
          p += 46u + nl + xl2 + cl;
        }
        if (content && word) c.type = "docx"; else if (content && xl) c.type = "xlsx"; else if (content && ppt) c.type = "pptx";
        else if (apk) c.type = "apk"; else if (jar) c.type = "jar";
        return c;
      }
    }
    from = *hit + 1;
    if (r.error()) break;
  }
  // No EOCD: walk local headers while sizes are known
  std::uint64_t pos = off; int n = 0;
  for (;; ++n) {
    std::uint8_t h[30];
    if (!r.read(pos, h, 30) || std::memcmp(h, "PK\x03\x04", 4) != 0) break;
    std::uint16_t flags = le16(h + 6);
    if (flags & 8) break;                                  // sizes unknown (data descriptor)
    std::uint64_t next = pos + 30 + le16(h + 26) + le16(h + 28) + std::uint64_t(le32(h + 18));
    if (next > maxEnd) break;
    pos = next;
  }
  if (n > 0) { c.valid = true; c.length = pos - off; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "no central directory; truncated after last complete local entry"; }
  return c;
}

// ================= MP4 / ISO BMFF =================
// ISO/IEC 14496-12 box types are open-ended by design: any ASCII-printable four-byte code is a
// legal box type, and a compliant reader must skip over box types it does not specifically handle
// rather than treat them as the end of the file. Real-world MP4/MOV files routinely carry box
// types beyond any fixed list an outside tool enumerates (vendor/metadata boxes such as "prft",
// camera-specific "uuid" payloads, etc.) - a walker that stops at the first type it does not
// recognise will silently truncate otherwise-valid files right before such a box, which is exactly
// the earlier bug here: a file could be marked Complete/High confidence while missing real trailing
// media (additional moof/mdat fragments, etc.) that came after a box type not on the old whitelist.
bool looksLikeBoxType(const std::uint8_t t[4]) {
  for (int i = 0; i < 4; ++i)
    if (t[i] < 0x20 || t[i] > 0x7e) return false;   // box types are always printable ASCII in practice
  return true;
}

Cand validateMp4(Reader& r, std::uint64_t off, std::uint64_t maxEnd) {
  Cand c; c.type = "mp4";
  std::uint64_t pos = off;
  bool moov = false, mdat = false, truncatedBox = false;
  int boxes = 0;
  for (int guard = 0; guard < 100000; ++guard) {
    bool ok;
    std::uint32_t sz = r.be32(pos, ok);
    std::uint8_t t[4];
    if (!ok || !r.read(pos + 4, t, 4)) break;
    if (!looksLikeBoxType(t)) break;
    if (boxes == 0 && (std::memcmp(t, "ftyp", 4) != 0 || sz < 12 || sz > 1024)) break;
    std::uint64_t size = sz;
    if (sz == 1) { std::uint8_t b[8]; if (!r.read(pos + 8, b, 8)) break; size = 0; for (int i = 0; i < 8; ++i) size = size << 8 | b[i]; if (size < 16) break; }
    else if (sz == 0) { size = maxEnd - pos; }
    if (size < 8) break;
    auto next = checkedAdd(pos, size);   // a crafted/corrupt 64-bit largesize must not wrap pos around
    if (!next || *next > maxEnd) { truncatedBox = true; ++boxes; if (!std::memcmp(t, "moov", 4)) moov = true; if (!std::memcmp(t, "mdat", 4)) mdat = true; pos = maxEnd; break; }
    if (!std::memcmp(t, "moov", 4)) moov = true;
    if (!std::memcmp(t, "mdat", 4)) mdat = true;
    pos = *next; ++boxes;
    if (sz == 0) break;
  }
  if (boxes == 0) return c;
  c.valid = true; c.length = pos - off;
  if (truncatedBox) { c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "last box extends beyond available data"; }
  else if (moov && mdat) { c.comp = Completeness::Complete; c.conf = Confidence::High; c.note = "box structure valid with moov and mdat"; }
  else { c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = moov ? "no mdat box" : "no moov box (media not indexed)"; }
  return c;
}

struct Sig {
  SignatureInfo info;
  std::size_t headerOffset;
  Bytes header;
};

const std::vector<Sig>& sigs() {
  static const std::vector<Sig> v = {
      {{"jpeg", "jpg", "image/jpeg", "JPEG image", 64 * MiB}, 0, {0xFF, 0xD8, 0xFF}},
      {{"png", "png", "image/png", "PNG image", 64 * MiB}, 0, {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}},
      {{"pdf", "pdf", "application/pdf", "PDF document", 128 * MiB}, 0, {'%', 'P', 'D', 'F', '-'}},
      {{"zip", "zip", "application/zip", "ZIP archive / Office Open XML", 256 * MiB}, 0, {'P', 'K', 0x03, 0x04}},
      {{"mp4", "mp4", "video/mp4", "MP4 / ISO base media", 4096 * MiB}, 4, {'f', 't', 'y', 'p'}},
  };
  return v;
}

std::string extFor(const std::string& type) {
  if (type == "jpeg") return "jpg";
  return type;
}
std::string mimeFor(const std::string& type) {
  if (type == "jpeg") return "image/jpeg";
  if (type == "png") return "image/png";
  if (type == "pdf") return "application/pdf";
  if (type == "docx") return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
  if (type == "xlsx") return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
  if (type == "pptx") return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
  if (type == "mp4") return "video/mp4";
  if (type == "jar") return "application/java-archive";
  if (type == "apk") return "application/vnd.android.package-archive";
  return "application/zip";
}

}  // namespace

const std::string& signaturePackVersion() { static const std::string v = "rx-builtin-1.0"; return v; }

const std::vector<SignatureInfo>& builtinSignatures() {
  static const std::vector<SignatureInfo> v = [] { std::vector<SignatureInfo> o; for (auto& s : sigs()) o.push_back(s.info); return o; }();
  return v;
}

CarveResult carve(IBlockSource& src, const CarveOptions& opt) {
  CarveResult res;
  res.signaturePack = signaturePackVersion();
  std::uint64_t end = opt.rangeEnd ? std::min(opt.rangeEnd, src.size()) : src.size();
  std::uint64_t begin = opt.rangeBegin;
  if (begin >= end) return res;
  std::uint32_t align = std::max<std::uint32_t>(1, opt.alignment);
  std::uint32_t sector = std::max<std::uint32_t>(1, src.sectorSize());
  std::vector<const Sig*> active;
  for (auto& s : sigs()) if (opt.types.empty() || opt.types.count(s.info.type)) active.push_back(&s);
  std::size_t maxHdr = 0;
  for (auto* s : active) maxHdr = std::max(maxHdr, s->headerOffset + s->header.size());
  std::uint64_t nextId = opt.firstId;
  std::uint32_t window = std::max<std::uint32_t>(opt.window, 4096);
  Bytes buf(window + maxHdr);

  auto addSkipped = [&](std::uint64_t o, std::uint64_t l, ErrorCode c) {
    if (!res.skipped.empty() && res.skipped.back().offset + res.skipped.back().length == o && res.skipped.back().code == c) res.skipped.back().length += l;
    else res.skipped.push_back({o, l, c});
  };

  for (std::uint64_t base = begin - begin % window; base < end; base += window) {
    if (opt.cancel && opt.cancel->load()) { res.warnings.push_back("scan cancelled"); break; }
    std::uint64_t wBegin = std::max(base, begin), wEnd = std::min(base + window, end);
    std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(wEnd - wBegin + maxHdr, src.size() - wBegin));
    auto rr = src.read(wBegin, MutByteSpan(buf.data(), want));
    std::size_t valid = rr.bytes;
    std::vector<bool> good;   // empty => whole window readable
    if (!rr.ok()) {
      // unreadable: read sector by sector, remember what we skipped; never treat missing bytes as zeros
      Bytes sec(sector);
      std::fill(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(want), 0);
      good.assign(want, false);
      std::uint64_t scanEnd = wBegin + want;
      for (std::uint64_t o = wBegin; o < scanEnd; ) {
        std::uint64_t n = std::min<std::uint64_t>(sector - o % sector, scanEnd - o);
        auto sr = src.read(o, MutByteSpan(sec.data(), static_cast<std::size_t>(n)));
        if (sr.ok()) { std::memcpy(buf.data() + (o - wBegin), sec.data(), static_cast<std::size_t>(n)); std::fill_n(good.begin() + static_cast<std::ptrdiff_t>(o - wBegin), n, true); }
        else if (o < wEnd) addSkipped(o, std::min<std::uint64_t>(n, wEnd - o), sr.code);
        o += n;
      }
      valid = want;
    }
    for (std::uint64_t o = wBegin + ((align - wBegin % align) % align); o < wEnd; o += align) {
      std::size_t rel = static_cast<std::size_t>(o - wBegin);
      for (auto* s : active) {
        std::size_t need = s->headerOffset + s->header.size();
        if (rel + need > valid) continue;
        if (!good.empty()) { bool all = true; for (std::size_t k = 0; k < need; ++k) if (!good[rel + k]) { all = false; break; } if (!all) continue; }
        if (std::memcmp(buf.data() + rel + s->headerOffset, s->header.data(), s->header.size()) != 0) continue;
        std::uint64_t cap = opt.maxCandidateSize ? std::min(opt.maxCandidateSize, s->info.defaultMaxSize) : s->info.defaultMaxSize;
        std::uint64_t limit = std::min(end, o + cap);
        Reader rd(src, o, limit);
        Cand c;
        if (s->info.type == "jpeg") c = validateJpeg(rd, o);
        else if (s->info.type == "png") c = validatePng(rd, o);
        else if (s->info.type == "pdf") c = validatePdf(rd, o, limit);
        else if (s->info.type == "zip") c = validateZip(rd, o, limit);
        else if (s->info.type == "mp4") c = validateMp4(rd, o, limit);
        if (!c.valid || c.length == 0) continue;
        if (o + c.length > limit) {      // never let a candidate extend past the readable limit
          c.length = limit - o; c.comp = Completeness::Partial; c.conf = Confidence::Low;
          c.note = "candidate extends beyond available data";
        }
        if (c.length > cap) { c.length = cap; c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note = "candidate exceeds maximum size"; }
        if (rd.error() && c.comp == Completeness::Complete) { c.comp = Completeness::Partial; c.conf = Confidence::Low; c.note += "; read errors encountered"; }
        Finding f;
        f.id = nextId++;
        f.method = Method::Carving; f.state = FileState::Carved;
        f.completeness = c.comp; f.confidence = c.conf;
        f.fileType = c.type; f.mimeType = mimeFor(c.type);
        char nm[48]; std::snprintf(nm, sizeof nm, "carved_%012llx.%s", (unsigned long long)o, extFor(c.type).c_str());
        f.name = nm; f.nameIsOriginal = false; f.pathIsOriginal = false;
        f.size = c.length; f.sourceOffset = o; f.extents.push_back({o, c.length});
        f.scanMethod = "carve:" + s->info.type; f.signaturePack = signaturePackVersion(); f.rationale = c.note;
        if (c.comp != Completeness::Complete) f.warnings.push_back("candidate is not complete: " + c.note);
        if (rd.error()) f.warnings.push_back(std::string("unreadable or missing source bytes encountered (") + toString(rd.lastError()) + ")");
        res.findings.push_back(std::move(f));
      }
    }
    res.bytesScanned += wEnd - wBegin;
    if (opt.progress) opt.progress(wEnd - begin, end - begin);
  }
  return res;
}

void markOverlaps(std::vector<Finding>& fs) {
  // Containers are carved candidates or contiguous metadata findings; contained items are always carved
  // candidates (the same bytes found a second way). The relationship is shown, nothing is hidden.
  std::vector<std::size_t> idx;
  for (std::size_t i = 0; i < fs.size(); ++i) if (fs[i].size > 0 && fs[i].extents.size() == 1) idx.push_back(i);
  std::sort(idx.begin(), idx.end(), [&](auto a, auto b) {
    if (fs[a].sourceOffset != fs[b].sourceOffset) return fs[a].sourceOffset < fs[b].sourceOffset;
    if (fs[a].size != fs[b].size) return fs[a].size > fs[b].size;
    return fs[a].method < fs[b].method;       // metadata findings win ties: they carry names and paths
  });
  for (std::size_t a = 0; a < idx.size(); ++a) {
    auto& A = fs[idx[a]];
    for (std::size_t b = a + 1; b < idx.size(); ++b) {
      auto& B = fs[idx[b]];
      if (B.sourceOffset >= A.sourceOffset + A.size) break;
      if (B.method != Method::Carving || B.containedIn || &A == &B) continue;
      if (B.sourceOffset + B.size <= A.sourceOffset + A.size) B.containedIn = A.id;
    }
  }
}

void markDuplicates(IBlockSource& src, std::vector<Finding>& fs, std::uint64_t maxBytes) {
  std::map<std::string, std::uint64_t> seen;
  for (auto& f : fs) {
    if (f.size == 0 || f.size > maxBytes) continue;
    if (f.sha256.empty()) {
      Bytes data;
      std::vector<Gap> gaps;
      if (!readFinding(src, f, data, &gaps, maxBytes) || !gaps.empty()) continue;   // unreadable content is never hashed as if valid
      f.sha256 = Sha256::hashHex(data);
    }
    auto it = seen.find(f.sha256);
    if (it == seen.end()) seen[f.sha256] = f.id; else f.duplicateOf = it->second;
  }
}

}  // namespace rx
