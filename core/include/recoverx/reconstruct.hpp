#pragma once
// EXPERIMENTAL fragment reconstruction (FR-FRG-*): bifragment gap carving for formats that carry their own
// integrity checks (PNG chunk CRCs, ZIP central directory). Files in more than two fragments, and formats
// without an integrity check (e.g. JPEG), are deliberately not supported - guessing would produce plausible fakes.
#include "recoverx/carver.hpp"

namespace rx {

struct ReconOptions {
  std::uint32_t clusterSize = 512;          // fragment boundaries are searched on this grid
  std::uint32_t maxGapClusters = 128;       // largest gap between the two fragments
  std::uint32_t maxFileClusters = 4096;
  std::uint32_t searchSlackClusters = 80;   // how far past the first failure the split point is searched
  std::size_t maxAlternatives = 5;
  std::uint64_t maxAttempts = 200000;       // hard bound on validation attempts
};

struct ReconCandidate {
  std::vector<Extent> extents;              // source-offset map of the assembled file (FR-FRG-006)
  double score = 0;                         // ordering heuristic, NOT a probability (FR-FRG-005)
  Confidence confidence = Confidence::Low;
  Completeness completeness = Completeness::Uncertain;
  std::uint32_t gapClusters = 0;
  std::string type;
  std::string rationale;
};

struct ReconResult {
  std::vector<ReconCandidate> candidates;   // best first; ambiguous cases keep alternatives (FR-FRG-003)
  std::uint64_t attempts = 0;
  bool supported = true;                    // false if the format has no verifier
  std::string note;
};

bool reconstructionSupported(const std::string& fileType);

// `headerOffset` is the start of a carved candidate of `fileType` that is not complete.
ReconResult reconstructBifragment(IBlockSource& src, std::uint64_t headerOffset, const std::string& fileType, const ReconOptions& opt = {});

// Convenience for scan(): turns candidates into findings.
std::vector<Finding> reconstructionFindings(IBlockSource& src, const std::vector<Finding>& carved, const ReconOptions& opt, std::uint64_t firstId);

}  // namespace rx
