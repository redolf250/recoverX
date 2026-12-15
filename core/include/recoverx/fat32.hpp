#pragma once
// FAT32 metadata analysis: allocated and deleted file recovery (FR-FS-002..006).
#include "recoverx/filesystem_id.hpp"
#include "recoverx/finding.hpp"
#include <atomic>

namespace rx {

struct Fat32Options {
  std::uint64_t baseOffset = 0;        // added to every extent (when `region` is a window of a bigger source)
  std::uint32_t maxDirEntries = 1u << 20;
  std::uint32_t maxDepth = 32;
  std::uint64_t maxFileBytes = 1ull << 36;
  bool includeAllocated = true;
  std::atomic_bool* cancel = nullptr;
};

struct Fat32Result {
  bool ok = false;
  std::string error;
  FsIdentity identity;
  std::vector<Finding> findings;
  std::vector<std::string> warnings;   // bounded parser warnings (FR-FS-006)
};

// Analyses a FAT32 volume. `region` is the volume (partition or whole-image) starting at byte 0.
// Findings' extents are expressed as `baseOffset + volume-relative offset`.
Fat32Result analyzeFat32(IBlockSource& region, const Fat32Options& opt = {});

}  // namespace rx
