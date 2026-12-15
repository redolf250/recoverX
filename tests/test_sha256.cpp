#include "recoverx/sha256.hpp"
#include <gtest/gtest.h>
using namespace rx;

static std::string h(const std::string& s) {
  return Sha256::hashHex(ByteSpan(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()));
}

// FR-ACQ-004: NIST FIPS 180-4 / CAVS vectors
TEST(Sha256, NistEmpty) {
  EXPECT_EQ(h(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}
TEST(Sha256, NistAbc) {
  EXPECT_EQ(h("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
TEST(Sha256, NistTwoBlock) {
  EXPECT_EQ(h("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}
TEST(Sha256, NistMillionA) {
  Sha256 s;
  std::string chunk(1000, 'a');
  for (int i = 0; i < 1000; ++i) s.update(chunk.data(), chunk.size());
  EXPECT_EQ(s.finishHex(), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
TEST(Sha256, IncrementalEqualsOneShot) {
  std::string m(1234, 'x');
  Sha256 s;
  for (std::size_t i = 0; i < m.size(); i += 7) s.update(m.data() + i, std::min<std::size_t>(7, m.size() - i));
  EXPECT_EQ(s.finishHex(), h(m));
}
