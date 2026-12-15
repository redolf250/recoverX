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
