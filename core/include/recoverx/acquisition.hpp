#pragma once
#include "recoverx/block_source.hpp"
#include "recoverx/range_map.hpp"
#include <atomic>
#include <functional>

namespace rx {

enum class AcqStatus { Complete, CompleteWithErrors, Cancelled, Interrupted, Failed };
const char* toString(AcqStatus s) noexcept;

struct RetryPolicy {
  std::uint32_t maxRetries = 2;      // extra attempts per sector after the first (0 = no retry)
  std::uint32_t delayMs = 0;         // delay between attempts
};

struct AcquireOptions {
  SourcePtr source;
  std::string imagePath;             // destination image file (must differ from source)
  std::string mapPath;               // persistent acquisition map (defaults to imagePath + ".rxmap")
  std::uint64_t rangeBegin = 0;      // source scope (FR-ACQ-008). rangeEnd==0 => to end of source
  std::uint64_t rangeEnd = 0;
  std::uint32_t blockSize = 1u << 20;
  RetryPolicy retry;
  bool healthyFirst = true;          // FR-ACQ-014: defer failing regions to a later pass
  std::uint32_t maxConsecutiveFailures = 0;  // 0 = unlimited; else stop & recommend halting (SRS 10.1)
  bool resume = true;                // continue from an existing map/image if present
  std::atomic<bool>* cancel = nullptr;
  std::function<void(std::uint64_t done, std::uint64_t total)> progress;
  std::string operator_;             // examiner/operator for audit
};

// One entry per I/O anomaly: exact offsets/lengths/codes/retries/timestamps (FR-ACQ-015).
struct AcqEvent {
  std::uint64_t offset = 0, length = 0;   // image-relative; add rangeBegin for source offset
  ErrorCode code = ErrorCode::Ok;
  std::uint32_t retries = 0;
  std::string timestamp;
  std::string note;
};

struct AcquireReport {
  AcqStatus status = AcqStatus::Failed;
  std::string error;                 // set when status==Failed
  std::string sourceIdentity;
  std::uint64_t sourceSize = 0, rangeBegin = 0, rangeEnd = 0;
  std::uint32_t sectorSize = 0, blockSize = 0;
  std::string startedAt, finishedAt;
  std::uint64_t bytesAcquired = 0, bytesUnreadable = 0, bytesPending = 0, bytesSkipped = 0;
  std::uint64_t totalRetries = 0;
  bool resumed = false;
  bool stoppedEarly = false;         // consecutive-failure guard tripped
  std::vector<std::string> warnings;
  std::vector<AcqEvent> events;
  std::string imageSha256;           // SHA-256 over the whole image file (scope: image bytes)
  std::string sourceStreamSha256;    // only when acquisition was a single clean in-order pass
  RangeMap map;
  double coverage() const {          // acquired / total bytes in selected range (SRS 13.3)
    auto t = bytesAcquired + bytesUnreadable + bytesPending + bytesSkipped;
    return t ? double(bytesAcquired) / double(t) : 0.0;
  }
};

// True if two paths may refer to the same file (destination validation, FR-ACQ-002).
bool sameFile(const std::string& a, const std::string& b);

AcquireReport acquire(AcquireOptions& opt);

// FR-ACQ-005: re-read the image and compare with the expected hash.
bool verifyImage(const std::string& imagePath, const std::string& expectedSha256, std::string* actual = nullptr);
std::string hashFile(const std::string& path, std::string* err = nullptr);

// A completed/partial image seen through its acquisition map. Un-acquired bytes are reported as
// MissingRange and are never returned as zeros (FR-ACQ-016).
class PartialImageSource final : public IBlockSource {
 public:
  static SourcePtr open(const std::string& imagePath, const std::string& mapPath, std::string* err = nullptr);
  std::uint64_t size() const override { return inner_->size(); }
  std::uint32_t sectorSize() const override { return inner_->sectorSize(); }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override;
  std::string identity() const override { return inner_->identity(); }
  const RangeMap& map() const { return map_; }

 private:
  PartialImageSource(SourcePtr in, RangeMap m) : inner_(std::move(in)), map_(std::move(m)) {}
  SourcePtr inner_;
  RangeMap map_;
};

}  // namespace rx
