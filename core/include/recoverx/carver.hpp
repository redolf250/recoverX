#pragma once
// Signature-based file carving (FR-CAR-*). Streaming windowed scan; read-only.
#include "recoverx/finding.hpp"
#include <atomic>
#include <functional>

namespace rx {

struct SignatureInfo {
  std::string type;          // "jpeg"
  std::string extension;     // "jpg"
  std::string mime;
  std::string description;
  std::uint64_t defaultMaxSize = 0;
};
const std::string& signaturePackVersion();
const std::vector<SignatureInfo>& builtinSignatures();

struct CarveOptions {
  std::set<std::string> types;          // empty = all built-in types (FR-CAR-006)
  std::uint64_t rangeBegin = 0, rangeEnd = 0;   // 0 end => to end of source
  std::uint64_t maxCandidateSize = 0;   // 0 = per-type default; otherwise global cap
  std::uint32_t alignment = 512;        // headers are only tested at multiples of this (1 = byte scan)
  std::uint32_t window = 1u << 20;
  std::uint64_t firstId = 1;
  std::atomic_bool* cancel = nullptr;
  std::function<void(std::uint64_t done, std::uint64_t total)> progress;
};

struct SkippedRange { std::uint64_t offset = 0, length = 0; ErrorCode code = ErrorCode::Ok; };

struct CarveResult {
  std::vector<Finding> findings;
  std::vector<SkippedRange> skipped;     // unreadable/missing ranges that were not scanned
  std::vector<std::string> warnings;
  std::string signaturePack;
  std::uint64_t bytesScanned = 0;
};

CarveResult carve(IBlockSource& src, const CarveOptions& opt = {});

// FR-CAR-005: flag candidates fully contained in another (containedIn) .
void markOverlaps(std::vector<Finding>& findings);
// Hash every finding (<= maxBytes) and set duplicateOf for identical content.
void markDuplicates(IBlockSource& src, std::vector<Finding>& findings, std::uint64_t maxBytes = 256ull << 20);

}  // namespace rx
