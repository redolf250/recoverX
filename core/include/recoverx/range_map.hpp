#pragma once
#include "recoverx/common.hpp"
#include <string>
#include <vector>

namespace rx {

// Acquisition-map states (FR-ACQ-011 / SRS glossary).
enum class RangeState : std::uint8_t { Pending = 0, Acquired, Unreadable, Skipped };
const char* toString(RangeState s) noexcept;

struct Range {
  std::uint64_t begin = 0, end = 0;  // [begin, end)
  RangeState state = RangeState::Pending;
  ErrorCode lastError = ErrorCode::Ok;  // meaningful for Unreadable
  std::uint64_t length() const { return end - begin; }
};

// Fully-covering interval map over [0,total). Adjacent equal ranges are merged.
class RangeMap {
 public:
  explicit RangeMap(std::uint64_t total = 0);
  std::uint64_t total() const { return total_; }
  // Returns false (no change) if the range is empty-reversed or outside [0,total).
  bool set(std::uint64_t begin, std::uint64_t end, RangeState st, ErrorCode err = ErrorCode::Ok);
  const std::vector<Range>& ranges() const { return r_; }
  std::uint64_t bytesIn(RangeState s) const;
  // true iff every byte of [begin,end) is Acquired
  bool fullyAcquired(std::uint64_t begin, std::uint64_t end) const;
  // First offset in [begin,end) that is not Acquired, or `end` if none.
  std::uint64_t firstMissing(std::uint64_t begin, std::uint64_t end) const;

  // Persistence (survives restart): atomic write via temp file + rename.
  bool save(const std::string& path, std::string* err = nullptr) const;
  static bool load(const std::string& path, RangeMap& out, std::string* err = nullptr);

 private:
  void normalize();
  std::uint64_t total_;
  std::vector<Range> r_;
};

}  // namespace rx
