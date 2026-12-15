#include "luks_builder.hpp"
#include "test_util.hpp"
#include "recoverx/crypto_volume.hpp"
#include <gtest/gtest.h>
using namespace rx;
using namespace rxt;

namespace {
SourcePtr mem(Bytes b) { return std::make_shared<MemorySource>(std::move(b)); }
}  // namespace

// ---- detection: header-only, needs no secret, never attempts a decrypt ----
TEST(EncryptionDetect, Luks1HeaderIsIdentifiedWithoutAPassword) {
  auto img = buildLuks1("correct horse battery staple", rxt::pattern(8192, 7));
  auto src = mem(img);
  auto info = identifyEncryption(*src);
  EXPECT_EQ(info.type, EncryptionType::Luks1);
  EXPECT_EQ(info.confidence, Confidence::High);
  EXPECT_EQ(info.cipher, "aes-xts-plain64");
  EXPECT_EQ(info.uuid, "11111111-2222-3333-4444-555555555555");
  EXPECT_FALSE(info.evidence.empty());
  EXPECT_TRUE(info.notes.empty());                 // supported cipher: no caveat needed
}
TEST(EncryptionDetect, UnsupportedLuks1CipherIsIdentifiedWithACaveat) {
  Luks1BuildOptions o; o.corruptCipherMode = true;
  auto img = buildLuks1("pw", rxt::pattern(4096, 2), o);
  auto info = identifyEncryption(*mem(img));
  EXPECT_EQ(info.type, EncryptionType::Luks1);
  ASSERT_FALSE(info.notes.empty());
  EXPECT_NE(info.notes[0].find("aes-xts-plain64"), std::string::npos);
}
TEST(EncryptionDetect, MalformedLuksMagicIsNotClaimedAsALuks1Version) {
  Luks1BuildOptions o; o.corruptMagic = true;
  auto img = buildLuks1("pw", rxt::pattern(2048), o);
  auto info = identifyEncryption(*mem(img));
  EXPECT_EQ(info.type, EncryptionType::None);       // the "LUKS" magic is gone; not a false positive
}
TEST(EncryptionDetect, BitLockerSignatureIsRecognisedAndUnlockIsNotClaimed) {
  Bytes b(4096, 0);
  std::memcpy(&b[3], "-FVE-FS-", 8);
  auto info = identifyEncryption(*mem(b));
  EXPECT_EQ(info.type, EncryptionType::BitLocker);
  ASSERT_FALSE(info.notes.empty());
  EXPECT_NE(info.notes[0].find("not implemented"), std::string::npos);
}
TEST(EncryptionDetect, OrdinaryFilesystemIsNotFlaggedAsEncrypted) {
  Bytes b(8192, 0);
  b[510] = 0x55; b[511] = 0xAA;   // looks like a boot sector, zero-filled otherwise: low entropy
  auto info = identifyEncryption(*mem(b));
  EXPECT_EQ(info.type, EncryptionType::None);
}
TEST(EncryptionDetect, HighEntropyDataIsFlaggedOnlyAsAPossibilityNeverAClaim) {
  auto info = identifyEncryption(*mem(pattern(8192, 99)));   // pseudo-random, no header at all
  EXPECT_EQ(info.type, EncryptionType::Unknown);
  EXPECT_NE(info.confidence, Confidence::High);
  bool caveat = false;
  for (auto& n : info.notes) if (n.find("not proof") != std::string::npos) caveat = true;
  EXPECT_TRUE(caveat);
}

// ---- unlock: only with a user-supplied credential; wrong credentials fail closed ----
TEST(Luks1Unlock, CorrectPasswordUnlocksAndDecryptsExactly) {
  auto payload = rxt::pattern(32768, 5);
  auto img = buildLuks1("hunter2-but-better", payload);
  std::string pw = "hunter2-but-better";
  auto r = unlockLuks1(mem(img), pw);
  ASSERT_TRUE(r.ok) << r.error;
  EXPECT_EQ(r.cipher, "aes-xts-plain64");
  EXPECT_EQ(r.keyslotUsed, 0u);
  EXPECT_TRUE(pw.empty());                          // password is wiped from the caller's buffer
  ASSERT_TRUE(r.plaintext);
  ASSERT_GE(r.plaintext->size(), payload.size());
  Bytes got(payload.size());
  ASSERT_TRUE(r.plaintext->read(0, got).ok());
  EXPECT_EQ(got, payload);
  EXPECT_TRUE(r.plaintext->readOnly());
}
TEST(Luks1Unlock, Aes128VariantAlsoWorks) {
  Luks1BuildOptions o; o.keyBytes = 32;
  auto payload = rxt::pattern(4096, 9);
  auto img = buildLuks1("shorter-key-pw", payload, o);
  std::string pw = "shorter-key-pw";
  auto r = unlockLuks1(mem(img), pw);
  ASSERT_TRUE(r.ok) << r.error;
  Bytes got(payload.size());
  ASSERT_TRUE(r.plaintext->read(0, got).ok());
  EXPECT_EQ(got, payload);
}
TEST(Luks1Unlock, WrongPasswordFailsClosedWithNoPartialDisclosure) {
  auto img = buildLuks1("the-real-password", rxt::pattern(8192, 3));
  std::string pw = "a-wrong-guess";
  auto r = unlockLuks1(mem(img), pw);
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.plaintext);
  EXPECT_FALSE(r.error.empty());
  EXPECT_TRUE(pw.empty());                           // wiped even on failure
  EXPECT_EQ(r.error.find("the-real-password"), std::string::npos);
  EXPECT_EQ(r.error.find("a-wrong-guess"), std::string::npos);   // the secret never appears in error text
}
TEST(Luks1Unlock, EmptyPasswordIsRejectedWithoutAttempting) {
  auto img = buildLuks1("pw", rxt::pattern(2048));
  std::string empty;
  auto r = unlockLuks1(mem(img), empty);
  EXPECT_FALSE(r.ok);
}
TEST(Luks1Unlock, UnsupportedCipherIsRefusedNotApproximated) {
  Luks1BuildOptions o; o.corruptCipherMode = true;
  auto img = buildLuks1("pw", rxt::pattern(2048), o);
  std::string pw = "pw";
  auto r = unlockLuks1(mem(img), pw);
  EXPECT_FALSE(r.ok);
  EXPECT_NE(r.error.find("aes-xts-plain64"), std::string::npos);
}
TEST(Luks1Unlock, NonLuksSourceIsRejectedCleanly) {
  std::string pw = "pw";
  auto r = unlockLuks1(mem(rxt::pattern(4096, 1)), pw);
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.error.empty());
}
TEST(Luks1Unlock, TruncatedOrMissingSourceIsHandledWithoutCrashing) {
  std::string pw = "pw";
  EXPECT_FALSE(unlockLuks1(nullptr, pw).ok);
  std::string pw2 = "pw";
  EXPECT_FALSE(unlockLuks1(mem(Bytes(100, 0)), pw2).ok);
}

// decrypted source behaves like any other read-only source: bounds-checked, partition/FS scanning works on it
TEST(Luks1Unlock, DecryptedSourceIsBoundsCheckedAndComposesWithOrdinaryScanning) {
  auto payload = rxt::pattern(65536, 4);
  auto img = buildLuks1("compose-pw", payload);
  std::string pw = "compose-pw";
  auto r = unlockLuks1(mem(img), pw);
  ASSERT_TRUE(r.ok);
  Bytes probe(16);
  EXPECT_EQ(r.plaintext->read(r.plaintext->size() - 8, probe).code, ErrorCode::OutOfBounds);
  auto region = BoundedRegion::make(r.plaintext, 0, 4096);
  ASSERT_TRUE(region);
  Bytes got(4096);
  ASSERT_TRUE(region->read(0, got).ok());
  EXPECT_TRUE(std::equal(got.begin(), got.end(), payload.begin()));
}

// FR-ENC-002: the credential is never persisted anywhere this module touches
TEST(Luks1Unlock, PasswordNeverAppearsInIdentityOrErrorStrings) {
  auto img = buildLuks1("do-not-leak-me-0xDEADBEEF", rxt::pattern(4096, 6));
  auto info = identifyEncryption(*mem(img));
  for (auto& s : info.evidence) EXPECT_EQ(s.find("do-not-leak-me"), std::string::npos);
  for (auto& s : info.notes) EXPECT_EQ(s.find("do-not-leak-me"), std::string::npos);
  std::string wrong = "nope";
  auto r = unlockLuks1(mem(img), wrong);
  EXPECT_EQ(r.error.find("do-not-leak-me"), std::string::npos);
  std::string right = "do-not-leak-me-0xDEADBEEF";
  auto ok = unlockLuks1(mem(img), right);
  ASSERT_TRUE(ok.ok);
  EXPECT_EQ(ok.plaintext->identity().find("do-not-leak-me"), std::string::npos);
}

// Security hardening (NFR-REL-001, SRS 9.2 "resource limits"): `stripes` and the iteration counts
// are untrusted 32-bit header fields. A pathological value must be refused quickly, never trigger
// a multi-gigabyte allocation or an effectively-infinite PBKDF2 call. These tests pass only because
// the cap exists; without it, `kMaxStripes`'s test would try to allocate ~512 GiB and this one would
// run PBKDF2-SHA1 for 0xFFFFFFFF iterations (i.e. hang) - either way this test would never finish,
// which is exactly the failure mode being guarded against.
TEST(Luks1Unlock, ImplausibleStripeCountIsRejectedNotAllocated) {
  auto img = buildLuks1("pw", rxt::pattern(2048, 8));
  luks_detail::beU32(img, 208 + 44, 0xFFFFFFFFu);   // slot 0 stripe count, corrupted to ~4 billion
  std::string pw = "pw";
  auto r = unlockLuks1(mem(img), pw);
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.plaintext);
}
TEST(Luks1Unlock, ImplausibleIterationCountIsRejectedNotHung) {
  auto img = buildLuks1("pw", rxt::pattern(2048, 9));
  luks_detail::beU32(img, 164, 0xFFFFFFFFu);        // master-key digest iteration count, corrupted
  std::string pw = "pw";
  auto r = unlockLuks1(mem(img), pw);
  EXPECT_FALSE(r.ok);
  EXPECT_NE(r.error.find("implausible"), std::string::npos);
}
TEST(Luks1Unlock, ImplausibleSlotIterationCountIsRejected) {
  auto img = buildLuks1("pw", rxt::pattern(2048, 10));
  luks_detail::beU32(img, 208 + 4, 0xFFFFFFFFu);    // slot 0 iteration count, corrupted
  std::string pw = "pw";
  auto r = unlockLuks1(mem(img), pw);
  EXPECT_FALSE(r.ok);
}

// NFR-REL-001: malformed/hostile input must never crash, hang, or over-allocate, whatever password
// is supplied. Mirrors the mutation-fuzz tests already used for MBR/GPT and FAT32 (Partition.
// MutationFuzzNeverCrashes, Fat32.MutationFuzzNeverCrashesOrReadsOutOfBounds).
TEST(Luks1Unlock, MutationFuzzNeverCrashesOrHangs) {
  auto base = buildLuks1("fuzz-password", rxt::pattern(8192, 77));
  std::uint32_t x = 2026;
  for (int iter = 0; iter < 400; ++iter) {
    Bytes img = base;
    for (int k = 0; k < 10; ++k) {
      x = x * 1664525u + 1013904223u;
      std::size_t pos = (x >> 8) % img.size();
      img[pos] = std::uint8_t(x >> 3);
    }
    auto id = identifyEncryption(*mem(img));   // must never crash regardless of mutation
    (void)id;
    std::string pw = "fuzz-password";
    auto r = unlockLuks1(mem(img), pw);        // must never crash, hang, or allocate unreasonably
    if (r.ok) {
      ASSERT_TRUE(r.plaintext);
      Bytes probe(16);
      r.plaintext->read(0, probe);              // must not read out of bounds either
    }
  }
}
TEST(Luks1Unlock, TruncatedHeaderAtEveryLengthNeverCrashes) {
  auto full = buildLuks1("pw", rxt::pattern(1024, 3));
  for (std::size_t len = 0; len <= 600; len += 7) {
    Bytes truncated(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(len));
    auto id = identifyEncryption(*mem(truncated));
    (void)id;
    std::string pw = "pw";
    auto r = unlockLuks1(mem(truncated), pw);
    EXPECT_FALSE(r.ok);
  }
}

TEST(Crypto, BackendAvailability) {
  // this test build links OpenSSL; assert the module agrees (keeps the #ifdef branches honest)
  EXPECT_TRUE(cryptoBackendAvailable());
}
