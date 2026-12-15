#include "recoverx/common.hpp"
#include <chrono>
#include <ctime>

namespace rx {

const char* toString(ErrorCode c) noexcept {
  switch (c) {
    case ErrorCode::Ok: return "ok";
    case ErrorCode::IoError: return "io_error";
    case ErrorCode::OutOfBounds: return "out_of_bounds";
    case ErrorCode::Overflow: return "overflow";
    case ErrorCode::ShortRead: return "short_read";
    case ErrorCode::Timeout: return "timeout";
    case ErrorCode::Disconnected: return "disconnected";
    case ErrorCode::MissingRange: return "missing_range";
    case ErrorCode::PermissionDenied: return "permission_denied";
    case ErrorCode::Busy: return "busy";
    case ErrorCode::Invalid: return "invalid";
  }
  return "unknown";
}

ErrorCode errorFromString(const std::string& s) noexcept {
  for (int i = 0; i <= static_cast<int>(ErrorCode::Invalid); ++i) {
    auto c = static_cast<ErrorCode>(i);
    if (s == toString(c)) return c;
  }
  return ErrorCode::Invalid;
}

std::string utcNowIso() {
  auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

std::string toHex(ByteSpan b) {
  static const char* d = "0123456789abcdef";
  std::string s;
  s.reserve(b.size() * 2);
  for (auto v : b) { s.push_back(d[v >> 4]); s.push_back(d[v & 15]); }
  return s;
}

std::optional<Bytes> fromHex(const std::string& s) {
  if (s.size() % 2) return std::nullopt;
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  Bytes out;
  for (std::size_t i = 0; i < s.size(); i += 2) {
    int a = nib(s[i]), b = nib(s[i + 1]);
    if (a < 0 || b < 0) return std::nullopt;
    out.push_back(static_cast<std::uint8_t>(a * 16 + b));
  }
  return out;
}

}  // namespace rx
