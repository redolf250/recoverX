#pragma once
// Safe selective export of findings (FR-EXP-003..007) and non-executing previews (FR-EXP-001).
#include "recoverx/finding.hpp"
#include <atomic>

namespace rx {

struct DestinationCheck {
  bool ok = false;
  std::string error;
  std::vector<std::string> warnings;
};
// FR-EXP-004: destination must be separate from the source; checks free space when known.
DestinationCheck checkDestination(const std::string& destDir, const std::string& sourceIdentity, std::uint64_t bytesNeeded = 0);

// Produces a safe single path component (no separators, traversal, control chars, reserved names).
std::string sanitizeFileName(const std::string& name);

struct ExportRecord {
  std::uint64_t findingId = 0;
  bool ok = false;
  std::string error;
  std::string outputPath;
  std::uint64_t size = 0;
  std::string sha256;
  std::string timestamp;
  std::string validation;            // completeness label of the finding (FR-EXP-007)
  std::string confidence;
  std::vector<Gap> gaps;             // unreadable output ranges (zero-filled in the file)
  bool renamedForCollision = false;
};

struct ExportOptions {
  std::string destDir;
  std::string sourceIdentity;
  std::uint64_t maxBytesPerFile = 1ull << 32;
  std::string manifestName = "recoverx_export_manifest.json";
  std::atomic_bool* cancel = nullptr;
};

struct ExportReport {
  bool ok = false;
  std::string error;
  std::string manifestPath;
  std::vector<ExportRecord> records;
  std::vector<std::string> warnings;
};

// Exports only the findings whose ids are in `selected`. Never overwrites an existing file.
ExportReport exportFindings(IBlockSource& src, const std::vector<Finding>& findings,
                            const std::set<std::uint64_t>& selected, const ExportOptions& opt);

struct Preview {
  std::string kind;                  // image | text | document | archive | video | binary
  std::string summary;
  std::uint32_t width = 0, height = 0;
  std::string hexHead;               // first bytes as hex dump
  std::string textHead;              // sanitized text (control chars removed)
  bool partial = false;
  bool executedContent = false;      // invariant: always false
};
Preview previewFinding(IBlockSource& src, const Finding& f, std::size_t maxBytes = 4096);

}  // namespace rx
