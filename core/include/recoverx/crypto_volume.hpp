#pragma once
// Encrypted-volume examination (FR-ENC-001..003, SRS 2.3/2.5, 9.1/9.3).
//
// RecoverX never bypasses encryption. This module:
//   (a) detects that a volume is encrypted, from header structure alone (no secret needed), and
//   (b) unlocks a volume ONLY when the user supplies a credential they already hold (a passphrase),
//       exposing the plaintext through a normal read-only IBlockSource so the rest of the engine
//       (partition/filesystem/carving) needs no special-casing.
//
// Invariants enforced here, not just documented:
//   - the supplied password is held only for the duration of the call and is wiped from memory
//     afterwards; it is never written to a log, session record or report;
//   - wrong credentials fail closed, with no retry loop and no partial disclosure;
//   - formats/ciphers this module cannot faithfully verify are refused, not approximated.
#include "recoverx/block_source.hpp"

namespace rx {

enum class EncryptionType : std::uint8_t { None = 0, Luks1, Luks2, BitLocker, Unknown };
const char* toString(EncryptionType t) noexcept;

struct EncryptionInfo {
  EncryptionType type = EncryptionType::None;
  Confidence confidence = Confidence::Unverified;
  std::string cipher;        // e.g. "aes-xts-plain64", when known from the header
  std::string uuid;
  std::vector<std::string> evidence;
  std::vector<std::string> notes;   // e.g. "unlock not implemented for this cipher/version"
};

// Reads only the container header (never attempts a decrypt). Safe to call on any source.
EncryptionInfo identifyEncryption(IBlockSource& src);

struct UnlockResult {
  bool ok = false;
  std::string error;                 // never includes the password
  SourcePtr plaintext;               // a read-only IBlockSource over the decrypted payload, on success
  std::string cipher;
  std::uint32_t keyslotUsed = 0;
};

// Attempts to unlock a LUKS1 container with a user-supplied passphrase (FR-ENC-001). `password` is
// consumed and overwritten with zeros before returning, regardless of outcome (best-effort wipe;
// the C++ standard library gives no stronger guarantee for std::string).
// Only cipher "aes-xts-plain64" with a 256- or 512-bit key is supported; other ciphers are refused
// with a clear reason rather than silently failing or guessing (FR-ENC-002 keeps the secret out of
// that reason).
UnlockResult unlockLuks1(SourcePtr src, std::string& password);

// Whether the build was compiled with a crypto backend (OpenSSL). When false, identifyEncryption()
// still works (it only reads headers); unlockLuks1() returns ok=false with an explanatory error.
bool cryptoBackendAvailable() noexcept;

}  // namespace rx
