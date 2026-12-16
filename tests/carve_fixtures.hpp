#pragma once
// Generates structurally valid sample files (ground truth for carving tests).
#include "fixtures.hpp"
#include "test_util.hpp"
#include "recoverx/common.hpp"
#include <algorithm>
#include <string>

namespace rxt {

inline Bytes entropyNoFF(std::size_t n, std::uint32_t seed) {
  Bytes b(n); std::uint32_t x = seed * 2246822519u + 7;
  for (auto& v : b) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = std::uint8_t(x); if (v == 0xFF) v = 0xFE; }
  return b;
}
inline void be16(Bytes& b, std::uint16_t v) { b.push_back(std::uint8_t(v >> 8)); b.push_back(std::uint8_t(v)); }
inline void be32(Bytes& b, std::uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back(std::uint8_t(v >> (8 * i))); }
inline void le32a(Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(v >> (8 * i))); }
inline void le16a(Bytes& b, std::uint16_t v) { b.push_back(std::uint8_t(v)); b.push_back(std::uint8_t(v >> 8)); }
inline void str(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }

inline Bytes makeJpeg(std::size_t scanBytes, std::uint16_t w = 64, std::uint16_t h = 48, std::uint32_t seed = 1) {
  Bytes j{0xFF, 0xD8};
  j.insert(j.end(), {0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0});   // APP0
  j.insert(j.end(), {0xFF, 0xDB, 0x00, 0x43, 0x00}); j.insert(j.end(), 64, 8);                    // DQT
  j.insert(j.end(), {0xFF, 0xC0, 0x00, 0x0B, 0x08}); be16(j, h); be16(j, w); j.insert(j.end(), {1, 1, 0x11, 0});  // SOF0
  j.insert(j.end(), {0xFF, 0xDA, 0x00, 0x08, 1, 1, 0, 0, 0x3F, 0});                              // SOS
  auto e = entropyNoFF(scanBytes, seed);
  for (std::size_t i = 0; i < e.size(); ++i) { j.push_back(e[i]); if (i % 97 == 0) { j.push_back(0xFF); j.push_back(0x00); } }  // stuffed bytes
  j.insert(j.end(), {0xFF, 0xD9});
  return j;
}

inline Bytes makePng(std::uint32_t w, std::uint32_t h, std::size_t idat, std::uint32_t seed = 1) {
  Bytes p{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  auto chunk = [&](const char* type, const Bytes& d) {
    be32(p, std::uint32_t(d.size()));
    Bytes td(type, type + 4); td.insert(td.end(), d.begin(), d.end());
    p.insert(p.end(), td.begin(), td.end());
    be32(p, rx::crc32(td.data(), td.size()));
  };
  Bytes ih; be32(ih, w); be32(ih, h); ih.insert(ih.end(), {8, 2, 0, 0, 0});
  chunk("IHDR", ih);
  chunk("IDAT", pattern(idat, seed));
  chunk("IEND", {});
  return p;
}

inline Bytes makePdf(std::size_t bodyBytes, std::uint32_t seed = 1) {
  Bytes d; str(d, "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n2 0 obj\n<< /Type /Pages /Count 0 /Kids [] >>\nendobj\n");
  str(d, "3 0 obj\n<< /Length " + std::to_string(bodyBytes) + " >>\nstream\n");
  auto e = entropyNoFF(bodyBytes, seed);
  for (auto& v : e) if (v == '%' ) v = 'p';
  d.insert(d.end(), e.begin(), e.end());
  str(d, "\nendstream\nendobj\ntrailer\n<< /Root 1 0 R >>\nstartxref\n0\n%%EOF\n");
  return d;
}

struct ZipEntry { std::string name; Bytes data; };
inline Bytes makeZip(const std::vector<ZipEntry>& files, const std::string& comment = "") {
  Bytes z; std::vector<std::pair<std::uint32_t, const ZipEntry*>> offs;
  Bytes cd;
  for (auto& f : files) {
    std::uint32_t off = std::uint32_t(z.size());
    std::uint32_t crc = rx::crc32(f.data.data(), f.data.size());
    str(z, "PK\x03\x04"); le16a(z, 20); le16a(z, 0); le16a(z, 0); le16a(z, 0); le16a(z, 0x21);
    le32a(z, crc); le32a(z, std::uint32_t(f.data.size())); le32a(z, std::uint32_t(f.data.size()));
    le16a(z, std::uint16_t(f.name.size())); le16a(z, 0); str(z, f.name); z.insert(z.end(), f.data.begin(), f.data.end());
    str(cd, "PK\x01\x02"); le16a(cd, 20); le16a(cd, 20); le16a(cd, 0); le16a(cd, 0); le16a(cd, 0); le16a(cd, 0x21);
    le32a(cd, crc); le32a(cd, std::uint32_t(f.data.size())); le32a(cd, std::uint32_t(f.data.size()));
    le16a(cd, std::uint16_t(f.name.size())); le16a(cd, 0); le16a(cd, 0); le16a(cd, 0); le16a(cd, 0); le32a(cd, 0); le32a(cd, off);
    str(cd, f.name);
  }
  std::uint32_t cdOff = std::uint32_t(z.size());
  z.insert(z.end(), cd.begin(), cd.end());
  str(z, "PK\x05\x06"); le16a(z, 0); le16a(z, 0); le16a(z, std::uint16_t(files.size())); le16a(z, std::uint16_t(files.size()));
  le32a(z, std::uint32_t(cd.size())); le32a(z, cdOff); le16a(z, std::uint16_t(comment.size())); str(z, comment);
  return z;
}
inline Bytes makeDocx(std::uint32_t seed = 1) {
  return makeZip({{"[Content_Types].xml", pattern(200, seed)}, {"_rels/.rels", pattern(100, seed + 1)}, {"word/document.xml", pattern(1500, seed + 2)}});
}

inline void box(Bytes& b, const char* type, const Bytes& payload) { be32(b, std::uint32_t(8 + payload.size())); str(b, type); b.insert(b.end(), payload.begin(), payload.end()); }
inline Bytes makeMp4(std::size_t mdatBytes, std::uint32_t seed = 1) {
  Bytes m;
  Bytes ft; str(ft, "isom"); be32(ft, 512); str(ft, "isomiso2mp41");
  box(m, "ftyp", ft);
  box(m, "moov", pattern(120, seed));
  box(m, "mdat", pattern(mdatBytes, seed + 1));
  return m;
}
// Real phone/camera-recorded MP4s commonly carry top-level box types a carver cannot enumerate in
// advance (e.g. "prft" producer-reference-time, vendor-specific metadata). A correct carver must
// skip over them, not treat them as the end of the file - this fixture reproduces that shape:
// ftyp, moov, an unrecognised box, then a trailing fragment (moof+mdat) that must still be included.
inline Bytes makeMp4WithUnknownBoxAndTrailingFragment(std::size_t mdatBytes, std::size_t fragBytes, std::uint32_t seed = 1) {
  Bytes m = makeMp4(mdatBytes, seed);
  box(m, "prft", pattern(16, seed + 2));          // box type unknown to any fixed carver whitelist
  box(m, "moof", pattern(64, seed + 3));
  box(m, "mdat", pattern(fragBytes, seed + 4));    // genuine trailing media that must not be dropped
  return m;
}

// Places `files` at sector-aligned offsets in a noise-filled disk image. Returns offsets.
struct Placed { std::size_t offset; Bytes data; };
inline Bytes buildDisk(std::size_t size, std::vector<Placed>& placed, std::uint32_t noiseSeed = 99) {
  Bytes d = entropyNoFF(size, noiseSeed);          // noise never contains FF => no accidental JPEG headers
  for (auto& v : d) if (v == 'P' || v == '%' || v == 0x89 || v == 'f') v = 'z';   // nor other signatures
  for (auto& p : placed) std::copy(p.data.begin(), p.data.end(), d.begin() + std::ptrdiff_t(p.offset));
  return d;
}

}  // namespace rxt
