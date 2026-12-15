#pragma once
// Builds a real LUKS1 container (aes-xts-plain64) from a passphrase and payload, independently of
// core/src/crypto_volume.cpp, so these tests exercise the decoder against a genuine encoder rather
// than against itself. Uses OpenSSL directly, mirroring the LUKS1 on-disk format spec.
#include "recoverx/common.hpp"
#include <array>
#include <cstring>
#include <openssl/evp.h>

namespace rxt {
using rx::Bytes;

namespace luks_detail {

inline void beU16(Bytes& b, std::size_t off, std::uint16_t v) { b[off] = std::uint8_t(v >> 8); b[off + 1] = std::uint8_t(v); }
inline void beU32(Bytes& b, std::size_t off, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[off + std::size_t(i)] = std::uint8_t(v >> (8 * (3 - i))); }
inline void putStr(Bytes& b, std::size_t off, std::size_t len, const std::string& s) { std::memcpy(&b[off], s.data(), std::min(len, s.size())); }

inline bool pbkdf2(const std::string& pass, const Bytes& salt, std::uint32_t iters, std::size_t outLen, Bytes& out) {
  out.assign(outLen, 0);
  return PKCS5_PBKDF2_HMAC(pass.data(), int(pass.size()), salt.data(), int(salt.size()), int(iters), EVP_sha1(), int(outLen), out.data()) == 1;
}
inline bool sha1(const Bytes& a, const Bytes& b, std::uint8_t out[20]) {
  const EVP_MD* md = EVP_sha1();
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  bool ok = ctx && EVP_DigestInit_ex(ctx, md, nullptr) == 1 && EVP_DigestUpdate(ctx, a.data(), a.size()) == 1 && (b.empty() || EVP_DigestUpdate(ctx, b.data(), b.size()) == 1);
  unsigned int len = 0;
  if (ok) ok = EVP_DigestFinal_ex(ctx, out, &len) == 1 && len == 20;
  if (ctx) EVP_MD_CTX_free(ctx);
  return ok;
}
inline Bytes diffuse(const Bytes& src) {
  Bytes dst(src.size(), 0);
  std::size_t full = src.size() / 20, rem = src.size() % 20;
  for (std::size_t i = 0; i < full; ++i) {
    Bytes idx(4); beU32(idx, 0, std::uint32_t(i));
    Bytes chunk(src.begin() + std::ptrdiff_t(i * 20), src.begin() + std::ptrdiff_t(i * 20 + 20));
    sha1(idx, chunk, &dst[i * 20]);
  }
  if (rem) {
    Bytes idx(4); beU32(idx, 0, std::uint32_t(full));
    Bytes chunk(src.begin() + std::ptrdiff_t(full * 20), src.end());
    std::uint8_t tmp[20];
    sha1(idx, chunk, tmp);
    std::copy(tmp, tmp + rem, dst.begin() + std::ptrdiff_t(full * 20));
  }
  return dst;
}
// AFsplit: turns a `blockSize`-byte secret into `stripes` blocks whose AF_merge recovers it exactly.
inline Bytes afSplit(const Bytes& secret, std::uint32_t stripes, std::uint32_t seed) {
  std::size_t bs = secret.size();
  Bytes out(std::size_t(stripes) * bs);
  Bytes acc(bs, 0);
  std::uint32_t x = seed * 2654435761u + 7;
  for (std::uint32_t i = 0; i + 1 < stripes; ++i) {
    for (std::size_t k = 0; k < bs; ++k) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; out[std::size_t(i) * bs + k] = std::uint8_t(x); }
    for (std::size_t k = 0; k < bs; ++k) acc[k] ^= out[std::size_t(i) * bs + k];
    acc = diffuse(acc);
  }
  for (std::size_t k = 0; k < bs; ++k) out[std::size_t(stripes - 1) * bs + k] = acc[k] ^ secret[k];
  return out;
}
inline bool xtsSector(const Bytes& key, bool enc, std::uint64_t sector, std::uint8_t* buf, std::size_t len) {
  const EVP_CIPHER* c = key.size() == 64 ? EVP_aes_256_xts() : key.size() == 32 ? EVP_aes_128_xts() : nullptr;
  if (!c) return false;
  std::uint8_t tweak[16] = {0};
  for (int i = 0; i < 8; ++i) tweak[i] = std::uint8_t(sector >> (8 * i));
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  bool ok = ctx && EVP_CipherInit_ex(ctx, c, nullptr, key.data(), tweak, enc ? 1 : 0) == 1;
  int o1 = 0, o2 = 0;
  if (ok) ok = EVP_CipherUpdate(ctx, buf, &o1, buf, int(len)) == 1;
  if (ok) ok = EVP_CipherFinal_ex(ctx, buf + o1, &o2) == 1;
  if (ctx) EVP_CIPHER_CTX_free(ctx);
  return ok;
}
inline bool xtsSectors(const Bytes& key, bool enc, std::uint64_t firstSector, Bytes& buf) {
  for (std::size_t s = 0; s * 512 < buf.size(); ++s)
    if (!xtsSector(key, enc, firstSector + s, &buf[s * 512], 512)) return false;
  return true;
}

}  // namespace luks_detail

struct Luks1BuildOptions {
  std::uint32_t keyBytes = 64;         // 64 = aes-256-xts, 32 = aes-128-xts
  std::uint32_t slotIterations = 1000; // kept low: real volumes use far more; tests need speed, not security
  std::uint32_t mkIterations = 1000;
  std::uint32_t stripes = 400;         // real LUKS uses 4000; fewer keeps AF-merge fast in tests
  std::uint32_t payloadOffsetSectors = 16;
  bool corruptCipherMode = false;      // for negative tests: claims an unsupported cipher mode
  bool corruptMagic = false;
};

// Builds a full LUKS1 container: header + one active key slot (slot 0) unlockable with `password`,
// encrypting `payload` as the device contents. Returns the complete container image.
inline Bytes buildLuks1(const std::string& password, const Bytes& payload, const Luks1BuildOptions& o = {}, std::uint32_t seed = 1) {
  using namespace luks_detail;
  Bytes masterKey(o.keyBytes);
  { std::uint32_t x = seed * 1664525u + 1013904223u; for (auto& v : masterKey) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = std::uint8_t(x); } }

  Bytes h(592, 0);
  std::memcpy(&h[0], "LUKS", 4); h[4] = 0xBA; h[5] = 0xBE;
  beU16(h, 6, 1);
  putStr(h, 8, 32, "aes");
  putStr(h, 40, 32, o.corruptCipherMode ? "cbc-essiv:sha256" : "xts-plain64");
  putStr(h, 72, 32, "sha1");
  beU32(h, 108, o.keyBytes);
  beU32(h, 164, o.mkIterations);
  putStr(h, 168, 40, "11111111-2222-3333-4444-555555555555");

  Bytes mkSalt(32); { std::uint32_t x = seed * 97u + 3; for (auto& v : mkSalt) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = std::uint8_t(x); } }
  std::copy(mkSalt.begin(), mkSalt.end(), h.begin() + 132);
  Bytes mkDigest;
  pbkdf2(std::string(reinterpret_cast<const char*>(masterKey.data()), masterKey.size()), mkSalt, o.mkIterations, 20, mkDigest);
  std::copy(mkDigest.begin(), mkDigest.end(), h.begin() + 112);

  // slot 0: active, the rest inactive
  const std::size_t slot0 = 208;
  beU32(h, slot0 + 0, 0x00AC71F3u);
  beU32(h, slot0 + 4, o.slotIterations);
  Bytes slotSalt(32); { std::uint32_t x = seed * 131u + 11; for (auto& v : slotSalt) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = std::uint8_t(x); } }
  std::copy(slotSalt.begin(), slotSalt.end(), h.begin() + std::ptrdiff_t(slot0 + 8));
  std::uint32_t matBytesSectors = (o.stripes * o.keyBytes + 511) / 512;
  std::uint32_t keyMatOffset = 8;   // sectors, right after the 592-byte header (well clear of it)
  // The payload must start after the key-slot material ends, or writing the payload would
  // overwrite part of the (still-needed) key material. Real cryptsetup lays slots out the same way.
  std::uint32_t payloadOffsetSectors = std::max(o.payloadOffsetSectors, keyMatOffset + matBytesSectors + 8);
  beU32(h, 104, payloadOffsetSectors);
  beU32(h, slot0 + 40, keyMatOffset);
  beU32(h, slot0 + 44, o.stripes);
  for (int i = 1; i < 8; ++i) beU32(h, 208 + std::size_t(i) * 48, 0x0000DEADu);

  Bytes derived;
  pbkdf2(password, slotSalt, o.slotIterations, o.keyBytes, derived);
  Bytes material = afSplit(masterKey, o.stripes, seed + 500);
  material.resize(std::size_t(matBytesSectors) * 512, 0);     // pad to whole sectors before encrypting
  xtsSectors(derived, /*enc=*/true, 0, material);

  if (o.corruptMagic) h[0] = 'X';

  Bytes img(592, 0);
  img = h;
  std::size_t keyMatOff = std::size_t(keyMatOffset) * 512;
  img.resize(std::max(img.size(), keyMatOff + material.size()), 0);
  std::copy(material.begin(), material.end(), img.begin() + std::ptrdiff_t(keyMatOff));

  std::size_t payloadOff = std::size_t(payloadOffsetSectors) * 512;
  img.resize(std::max(img.size(), payloadOff), 0);
  Bytes enc = payload;
  std::size_t pad = (512 - enc.size() % 512) % 512;
  enc.resize(enc.size() + pad, 0);
  xtsSectors(masterKey, /*enc=*/true, 0, enc);
  img.resize(payloadOff + enc.size(), 0);
  std::copy(enc.begin(), enc.end(), img.begin() + std::ptrdiff_t(payloadOff));
  return img;
}

}  // namespace rxt
