#pragma once
#include "recoverx/common.hpp"
#include <array>

namespace rx {

// Self-contained SHA-256 (FIPS 180-4). Validated against NIST vectors in tests.
class Sha256 {
 public:
  Sha256() { reset(); }
  void reset() noexcept;
  void update(const void* data, std::size_t len) noexcept;
  void update(ByteSpan b) noexcept { update(b.data(), b.size()); }
  std::array<std::uint8_t, 32> finish() noexcept;  // object must be reset() before reuse
  std::string finishHex();
  static std::string hashHex(ByteSpan b);

 private:
  void block(const std::uint8_t* p) noexcept;
  std::uint32_t h_[8];
  std::uint8_t buf_[64];
  std::size_t bufLen_ = 0;
  std::uint64_t total_ = 0;
};

}  // namespace rx
