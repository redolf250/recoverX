#include "recoverx/crypto_volume.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#ifdef RX_HAVE_OPENSSL
#include <openssl/evp.h>
#endif

namespace rx {

const char* toString(EncryptionType t) noexcept {
  switch (t) {
    case EncryptionType::None: return "none";
    case EncryptionType::Luks1: return "LUKS1";
    case EncryptionType::Luks2: return "LUKS2";
    case EncryptionType::BitLocker: return "BitLocker";
    case EncryptionType::Unknown: return "unknown (possibly encrypted)";
  }
  return "?";
}

bool cryptoBackendAvailable() noexcept {
#ifdef RX_HAVE_OPENSSL
  return true;
#else
  return false;
#endif
}

namespace {

std::string trimNul(const std::uint8_t* p, std::size_t n) {
  std::string s(reinterpret_cast<const char*>(p), n);
  auto z = s.find('\0');
  if (z != std::string::npos) s.resize(z);
  return s;
}

// LUKS1 fixed binary header (big-endian), total 592 bytes. Field offsets per the LUKS1 on-disk format
// (Clemens Fruhwirth, "LUKS On-Disk Format Specification", version 1.2.x).
struct Luks1Header {
  std::string cipherName, cipherMode, hashSpec, uuid;
  std::uint32_t payloadOffsetSectors = 0, keyBytes = 0, mkDigestIterations = 0;
  std::array<std::uint8_t, 20> mkDigest{};
  std::array<std::uint8_t, 32> mkDigestSalt{};
  struct Slot { bool active = false; std::uint32_t iterations = 0, keyMaterialOffsetSectors = 0, stripes = 0; std::array<std::uint8_t, 32> salt{}; };
  std::array<Slot, 8> slots;
};

constexpr std::size_t kLuks1HeaderSize = 592;
constexpr std::uint32_t kSlotActive = 0x00AC71F3u;
constexpr std::uint32_t kDiskSector = 512;   // LUKS1 always uses 512-byte sectors for XTS tweaks, regardless of device geometry

// Security hardening (NFR-REL-001, SRS 9.2 "maliciously crafted ... metadata" -> "resource limits"):
// `stripes` and the two iteration counts come straight from an untrusted on-disk header and are
// otherwise unbounded 32-bit values. Without a cap, a crafted or corrupted container could force an
// allocation of tens of gigabytes (stripes * keyBytes) or a PBKDF2 call that never finishes in
// practice, turning "examine this image" into an out-of-memory or hang. Real LUKS1 containers use
// small values (stripes is conventionally 4000; iteration counts are calibrated to ~1 second of
// CPU time), so these caps are generous relative to any real volume and only reject the pathological
// case.
constexpr std::uint32_t kMaxStripes = 1u << 16;          // material <= 65536 * 128 = 8 MiB
constexpr std::uint32_t kMaxPbkdf2Iterations = 50'000'000u;

bool parseLuks1(const Bytes& h, Luks1Header& out, std::string* err) {
  if (h.size() < kLuks1HeaderSize) { if (err) *err = "header too short for LUKS1"; return false; }
  static const std::uint8_t magic[6] = {'L', 'U', 'K', 'S', 0xBA, 0xBE};
  if (std::memcmp(h.data(), magic, 6) != 0) { if (err) *err = "not a LUKS container (magic missing)"; return false; }
  std::uint16_t version = be16(&h[6]);
  if (version != 1) { if (err) *err = "not a LUKS1 container (version " + std::to_string(version) + ")"; return false; }
  out.cipherName = trimNul(&h[8], 32);
  out.cipherMode = trimNul(&h[40], 32);
  out.hashSpec = trimNul(&h[72], 32);
  out.payloadOffsetSectors = be32(&h[104]);
  out.keyBytes = be32(&h[108]);
  std::copy(h.begin() + 112, h.begin() + 132, out.mkDigest.begin());
  std::copy(h.begin() + 132, h.begin() + 164, out.mkDigestSalt.begin());
  out.mkDigestIterations = be32(&h[164]);
  out.uuid = trimNul(&h[168], 40);
  for (int i = 0; i < 8; ++i) {
    const std::uint8_t* s = &h[208 + static_cast<std::size_t>(i) * 48];
    auto& slot = out.slots[static_cast<std::size_t>(i)];
    slot.active = be32(s) == kSlotActive;
    slot.iterations = be32(s + 4);
    std::copy(s + 8, s + 40, slot.salt.begin());
    slot.keyMaterialOffsetSectors = be32(s + 40);
    slot.stripes = be32(s + 44);
  }
  if (out.keyBytes == 0 || out.keyBytes > 128) { if (err) *err = "implausible key length in header"; return false; }
  return true;
}

}  // namespace

EncryptionInfo identifyEncryption(IBlockSource& src) {
  EncryptionInfo info;
  if (src.size() < kLuks1HeaderSize) return info;
  Bytes h(kLuks1HeaderSize);
  if (!readFully(src, 0, h).ok()) return info;
  static const std::uint8_t magic[6] = {'L', 'U', 'K', 'S', 0xBA, 0xBE};
  if (std::memcmp(h.data(), magic, 6) == 0) {
    std::uint16_t version = be16(&h[6]);
    if (version == 1) {
      Luks1Header lh;
      std::string err;
      if (parseLuks1(h, lh, &err)) {
        info.type = EncryptionType::Luks1;
        info.confidence = Confidence::High;
        info.cipher = lh.cipherName + "-" + lh.cipherMode;
        info.uuid = lh.uuid;
        info.evidence.push_back("LUKS1 magic and version matched");
        int active = 0;
        for (auto& s : lh.slots) if (s.active) ++active;
        info.evidence.push_back(std::to_string(active) + " active key slot(s)");
        if (!(lh.cipherName == "aes" && lh.cipherMode == "xts-plain64" && (lh.keyBytes == 32 || lh.keyBytes == 64)))
          info.notes.push_back("unlock is only implemented for aes-xts-plain64 with a 256- or 512-bit key; this volume uses " + info.cipher);
      } else {
        info.type = EncryptionType::Unknown;
        info.confidence = Confidence::Medium;
        info.evidence.push_back("LUKS magic matched but the header is malformed: " + err);
      }
      return info;
    }
    if (version == 2) {
      info.type = EncryptionType::Luks2;
      info.confidence = Confidence::High;
      info.evidence.push_back("LUKS2 magic and version matched");
      info.notes.push_back("unlock is not implemented for LUKS2 in this release (Argon2id key derivation, JSON metadata)");
      return info;
    }
  }
  // BitLocker: "-FVE-FS-" signature at byte offset 3 of the volume boot sector (FVE = Full Volume Encryption)
  if (src.size() >= 512) {
    Bytes b(512);
    if (readFully(src, 0, b).ok() && std::memcmp(&b[3], "-FVE-FS-", 8) == 0) {
      info.type = EncryptionType::BitLocker;
      info.confidence = Confidence::High;
      info.evidence.push_back("BitLocker (-FVE-FS-) signature matched");
      info.notes.push_back("unlock is not implemented in this release; use a recovery key/password with the operating system's own unlock, "
                           "then open the resulting unlocked volume as a normal source (SRS 2.3: an approved platform unlock mechanism)");
      return info;
    }
  }
  // Heuristic: uniformly high-entropy data with no recognised filesystem/partition signature is
  // reported as a possibility, never a claim - VeraCrypt/TrueCrypt volumes carry no plaintext header.
  if (src.size() >= 4096) {
    Bytes b(4096);
    if (readFully(src, 0, b).ok()) {
      std::array<std::uint32_t, 256> hist{};
      for (auto v : b) ++hist[v];
      double entropy = 0;
      for (auto c : hist) if (c) { double p = double(c) / double(b.size()); entropy -= p * std::log2(p); }
      if (entropy > 7.9) {
        info.type = EncryptionType::Unknown;
        info.confidence = Confidence::Low;
        info.evidence.push_back("data has no recognised filesystem signature and is uniformly high-entropy "
                                "(possible VeraCrypt/TrueCrypt or unrecognised encrypted container)");
        info.notes.push_back("high entropy alone is not proof of encryption; compressed or already-random data looks the same");
      }
    }
  }
  return info;
}

#ifdef RX_HAVE_OPENSSL
namespace {

bool pbkdf2(const std::string& pass, ByteSpan salt, std::uint32_t iterations, const std::string& hashName, Bytes& out) {
  const EVP_MD* md = EVP_get_digestbyname(hashName.empty() ? "sha1" : hashName.c_str());
  if (!md || iterations == 0) return false;
  return PKCS5_PBKDF2_HMAC(pass.data(), static_cast<int>(pass.size()), salt.data(), static_cast<int>(salt.size()),
                          static_cast<int>(iterations), md, static_cast<int>(out.size()), out.data()) == 1;
}

// One-shot SHA-1 via EVP. The LUKS1 anti-forensic splitter always uses SHA-1 for diffusion,
// independent of the volume's configured PBKDF2 hash (per the LUKS1 specification).
bool sha1(ByteSpan a, ByteSpan b, std::uint8_t out[20]) {
  const EVP_MD* md = EVP_sha1();
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  if (!ctx) return false;
  bool ok = EVP_DigestInit_ex(ctx, md, nullptr) == 1 && EVP_DigestUpdate(ctx, a.data(), a.size()) == 1 &&
            (b.empty() || EVP_DigestUpdate(ctx, b.data(), b.size()) == 1);
  unsigned int len = 0;
  if (ok) ok = EVP_DigestFinal_ex(ctx, out, &len) == 1 && len == 20;
  EVP_MD_CTX_free(ctx);
  return ok;
}

// AFsplitter diffusion step (Fruhwirth): split `src` into ceil(size/20) chunks, SHA-1 each one
// prefixed with its big-endian chunk index, and concatenate the digests (last chunk truncated).
bool afDiffuse(const Bytes& src, Bytes& dst) {
  constexpr std::size_t kDigest = 20;
  dst.assign(src.size(), 0);
  std::size_t full = src.size() / kDigest, rem = src.size() % kDigest;
  std::uint8_t idx[4];
  for (std::size_t i = 0; i < full; ++i) {
    idx[0] = std::uint8_t(i >> 24); idx[1] = std::uint8_t(i >> 16); idx[2] = std::uint8_t(i >> 8); idx[3] = std::uint8_t(i);
    if (!sha1(ByteSpan(idx, 4), ByteSpan(&src[i * kDigest], kDigest), &dst[i * kDigest])) return false;
  }
  if (rem) {
    idx[0] = std::uint8_t(full >> 24); idx[1] = std::uint8_t(full >> 16); idx[2] = std::uint8_t(full >> 8); idx[3] = std::uint8_t(full);
    std::uint8_t tmp[kDigest];
    if (!sha1(ByteSpan(idx, 4), ByteSpan(&src[full * kDigest], rem), tmp)) return false;
    std::copy(tmp, tmp + rem, dst.begin() + static_cast<std::ptrdiff_t>(full * kDigest));
  }
  return true;
}

// AF_merge: recombine `stripes` blocks of `blockSize` bytes (as stored in a LUKS1 keyslot) into the
// original `blockSize`-byte secret (here, the candidate master key).
bool afMerge(const Bytes& stripesData, std::uint32_t stripes, std::size_t blockSize, Bytes& out) {
  if (stripes == 0 || stripesData.size() != std::size_t(stripes) * blockSize) return false;
  Bytes acc(blockSize, 0), diffused;
  for (std::uint32_t i = 0; i + 1 < stripes; ++i) {
    for (std::size_t k = 0; k < blockSize; ++k) acc[k] ^= stripesData[std::size_t(i) * blockSize + k];
    if (!afDiffuse(acc, diffused)) return false;
    acc = diffused;
  }
  out.assign(blockSize, 0);
  for (std::size_t k = 0; k < blockSize; ++k) out[k] = acc[k] ^ stripesData[std::size_t(stripes - 1) * blockSize + k];
  return true;
}

// One AES-XTS "plain64" sector: tweak = 64-bit little-endian sector number in a 16-byte buffer.
bool xtsSector(const Bytes& key, bool encrypt, std::uint64_t sectorNumber, const std::uint8_t* in, std::uint8_t* out, std::size_t len) {
  const EVP_CIPHER* cipher = key.size() == 64 ? EVP_aes_256_xts() : key.size() == 32 ? EVP_aes_128_xts() : nullptr;
  if (!cipher) return false;
  std::uint8_t tweak[16] = {0};
  for (int i = 0; i < 8; ++i) tweak[i] = std::uint8_t((sectorNumber >> (8 * i)) & 0xFF);
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return false;
  bool ok = EVP_CipherInit_ex(ctx, cipher, nullptr, key.data(), tweak, encrypt ? 1 : 0) == 1;
  int outl = 0, outl2 = 0;
  if (ok) ok = EVP_CipherUpdate(ctx, out, &outl, in, static_cast<int>(len)) == 1;
  if (ok) ok = EVP_CipherFinal_ex(ctx, out + outl, &outl2) == 1;
  EVP_CIPHER_CTX_free(ctx);
  return ok;
}

// Decrypts `n` contiguous 512-byte sectors starting at absolute sector `firstSector`, in place.
bool xtsSectors(const Bytes& key, bool encrypt, std::uint64_t firstSector, Bytes& buf) {
  if (buf.size() % kDiskSector) return false;
  std::size_t n = buf.size() / kDiskSector;
  for (std::size_t s = 0; s < n; ++s)
    if (!xtsSector(key, encrypt, firstSector + s, &buf[s * kDiskSector], &buf[s * kDiskSector], kDiskSector)) return false;
  return true;
}

class DecryptingSource final : public IBlockSource {
 public:
  DecryptingSource(SourcePtr parent, std::uint64_t payloadOffsetBytes, Bytes key)
      : parent_(std::move(parent)), payloadOffset_(payloadOffsetBytes), key_(std::move(key)) {
    std::uint64_t avail = parent_->size() > payloadOffset_ ? parent_->size() - payloadOffset_ : 0;
    size_ = avail - avail % kDiskSector;   // a partial trailing sector cannot be decrypted meaningfully
  }
  std::uint64_t size() const override { return size_; }
  std::uint32_t sectorSize() const override { return kDiskSector; }
  std::string identity() const override { return parent_->identity() + "#decrypted"; }
  bool readOnly() const noexcept override { return true; }

  ReadResult read(std::uint64_t offset, MutByteSpan out) override {
    if (!rangeWithin(offset, out.size(), size_)) return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
    if (out.empty()) return {0, ErrorCode::Ok};
    std::uint64_t firstSector = offset / kDiskSector, lastSector = (offset + out.size() - 1) / kDiskSector;
    Bytes buf((lastSector - firstSector + 1) * kDiskSector);
    auto r = parent_->read(payloadOffset_ + firstSector * kDiskSector, MutByteSpan(buf.data(), buf.size()));
    std::size_t goodSectors = r.bytes / kDiskSector;
    for (std::size_t s = 0; s < goodSectors; ++s)
      if (!xtsSector(key_, false, firstSector + s, &buf[s * kDiskSector], &buf[s * kDiskSector], kDiskSector)) { goodSectors = s; break; }
    std::size_t avail = goodSectors * kDiskSector;
    std::size_t begin = static_cast<std::size_t>(offset - firstSector * kDiskSector);
    std::size_t n = avail > begin ? std::min(out.size(), avail - begin) : 0;
    if (n) std::copy_n(buf.begin() + static_cast<std::ptrdiff_t>(begin), n, out.begin());
    if (n == out.size()) return {n, ErrorCode::Ok};
    return {n, r.code == ErrorCode::Ok ? ErrorCode::IoError : r.code};
  }

 private:
  SourcePtr parent_;
  std::uint64_t payloadOffset_, size_ = 0;
  Bytes key_;
};

void wipe(std::string& s) {
  std::fill(s.begin(), s.end(), '\0');
  s.clear();
  s.shrink_to_fit();
}

}  // namespace

UnlockResult unlockLuks1(SourcePtr src, std::string& password) {
  UnlockResult res;
  auto fail = [&](std::string m) { res.error = std::move(m); wipe(password); return res; };
  if (!src) return fail("no source");
  if (src->size() < kLuks1HeaderSize) return fail("source too small to hold a LUKS1 header");
  Bytes h(kLuks1HeaderSize);
  if (!readFully(*src, 0, h).ok()) return fail("header unreadable");
  Luks1Header lh;
  std::string perr;
  if (!parseLuks1(h, lh, &perr)) return fail(perr);
  res.cipher = lh.cipherName + "-" + lh.cipherMode;
  if (!(lh.cipherName == "aes" && lh.cipherMode == "xts-plain64" && (lh.keyBytes == 32 || lh.keyBytes == 64)))
    return fail("unsupported cipher '" + res.cipher + "' (only aes-xts-plain64 with a 256- or 512-bit key is implemented)");
  if (password.empty()) return fail("no password supplied");
  if (lh.mkDigestIterations == 0 || lh.mkDigestIterations > kMaxPbkdf2Iterations)
    return fail("the master-key digest iteration count in the header is implausible (corrupt or hostile container)");

  for (std::size_t i = 0; i < lh.slots.size(); ++i) {
    const auto& slot = lh.slots[i];
    if (!slot.active) continue;
    if (slot.iterations == 0 || slot.iterations > kMaxPbkdf2Iterations) continue;   // implausible: refuse, don't hang
    if (slot.stripes == 0 || slot.stripes > kMaxStripes) continue;                 // implausible: refuse, don't over-allocate
    Bytes derived(lh.keyBytes);
    if (!pbkdf2(password, ByteSpan(slot.salt.data(), slot.salt.size()), slot.iterations, lh.hashSpec, derived)) continue;
    std::uint64_t matBytes = std::uint64_t(slot.stripes) * lh.keyBytes;
    if (matBytes == 0 || matBytes % kDiskSector) continue;
    Bytes material(static_cast<std::size_t>(matBytes));
    auto rr = readFully(*src, std::uint64_t(slot.keyMaterialOffsetSectors) * kDiskSector, material);
    if (!rr.ok()) continue;
    if (!xtsSectors(derived, /*encrypt=*/false, 0, material)) continue;
    Bytes candidate;
    if (!afMerge(material, slot.stripes, lh.keyBytes, candidate)) continue;
    Bytes digest(20);
    if (!pbkdf2(std::string(reinterpret_cast<const char*>(candidate.data()), candidate.size()),
               ByteSpan(lh.mkDigestSalt.data(), lh.mkDigestSalt.size()), lh.mkDigestIterations, lh.hashSpec, digest))
      continue;
    if (!std::equal(digest.begin(), digest.end(), lh.mkDigest.begin())) continue;
    // match: this slot's passphrase recovers the master key
    res.ok = true;
    res.keyslotUsed = static_cast<std::uint32_t>(i);
    res.plaintext = std::make_shared<DecryptingSource>(src, std::uint64_t(lh.payloadOffsetSectors) * kDiskSector, std::move(candidate));
    wipe(password);
    return res;
  }
  return fail("the password did not match any key slot");
}

#else  // !RX_HAVE_OPENSSL

UnlockResult unlockLuks1(SourcePtr, std::string& password) {
  UnlockResult res;
  res.error = "this build has no crypto backend (OpenSSL); encrypted volumes can still be detected but not unlocked";
  std::fill(password.begin(), password.end(), '\0');
  password.clear();
  return res;
}

#endif

}  // namespace rx
