#pragma once
// Common types, checked arithmetic and helpers. No Qt dependency (SRS 4.2).
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rx {

using Bytes = std::vector<std::uint8_t>;
using ByteSpan = std::span<const std::uint8_t>;
using MutByteSpan = std::span<std::uint8_t>;

enum class ErrorCode : std::uint8_t {
  Ok = 0,
  IoError,          // generic read failure (unreadable sector etc.)
  OutOfBounds,      // request outside source/region bounds
  Overflow,         // offset arithmetic would wrap
  ShortRead,        // fewer bytes than requested without a specific cause
  Timeout,
  Disconnected,
  MissingRange,     // bytes are known to be absent (partial image) - NEVER zero-filled
  PermissionDenied,
  Busy,
  Invalid,          // malformed input / argument
};

const char* toString(ErrorCode c) noexcept;
ErrorCode errorFromString(const std::string& s) noexcept;

// Confidence labels (SRS 10.6). A numeric score is never presented as a probability.
enum class Confidence : std::uint8_t { Unverified = 0, Low, Medium, High, Partial };
const char* toString(Confidence c) noexcept;

// little-endian field readers over a byte buffer; callers must have bounds-checked.
inline std::uint16_t le16(const std::uint8_t* p) noexcept { return std::uint16_t(p[0] | (p[1] << 8)); }
inline std::uint32_t le32(const std::uint8_t* p) noexcept {
  return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
inline std::uint64_t le64(const std::uint8_t* p) noexcept { return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32); }

// big-endian field readers (LUKS and other on-disk formats use network byte order)
inline std::uint16_t be16(const std::uint8_t* p) noexcept { return std::uint16_t((p[0] << 8) | p[1]); }
inline std::uint32_t be32(const std::uint8_t* p) noexcept {
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}
inline std::uint64_t be64(const std::uint8_t* p) noexcept { return (std::uint64_t(be32(p)) << 32) | std::uint64_t(be32(p + 4)); }

std::uint32_t crc32(const std::uint8_t* data, std::size_t len, std::uint32_t seed = 0) noexcept;

// ---- checked arithmetic (NFR-REL-003, SRS 9.1 integer-overflow guard) ----
inline std::optional<std::uint64_t> checkedAdd(std::uint64_t a, std::uint64_t b) noexcept {
  std::uint64_t r;
  if (__builtin_add_overflow(a, b, &r)) return std::nullopt;
  return r;
}
inline std::optional<std::uint64_t> checkedMul(std::uint64_t a, std::uint64_t b) noexcept {
  std::uint64_t r;
  if (__builtin_mul_overflow(a, b, &r)) return std::nullopt;
  return r;
}
// true iff [off, off+len) lies inside [0, size) with no overflow.
inline bool rangeWithin(std::uint64_t off, std::uint64_t len, std::uint64_t size) noexcept {
  auto end = checkedAdd(off, len);
  return end && *end <= size;
}

// UTF-8 std::string -> filesystem path (replaces deprecated u8path)
inline std::filesystem::path fsPath(const std::string& s) {
  return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

// ISO-8601 UTC timestamp, e.g. 2026-12-15T10:20:30Z
std::string utcNowIso();

std::string toHex(ByteSpan b);
std::optional<Bytes> fromHex(const std::string& s);

}  // namespace rx
