#pragma once
// Filesystem identification using multiple structural indicators (FR-FS-001).
#include "recoverx/block_source.hpp"

namespace rx {

enum class FsType : std::uint8_t { Unknown = 0, Fat32, ExFat, Ntfs, Ext2, Ext3, Ext4 };
const char* toString(FsType t) noexcept;

struct FsIdentity {
  FsType type = FsType::Unknown;
  Confidence confidence = Confidence::Unverified;
  int checksPassed = 0, checksTotal = 0;      // evidence behind the label
  std::vector<std::string> evidence;           // human-readable passed checks
  std::vector<std::string> warnings;           // failed/suspicious structure
  std::uint64_t volumeBytes = 0;               // size claimed by the filesystem (0 if unknown)
  std::uint32_t bytesPerSector = 0, clusterBytes = 0;
  std::string label;
};

// Inspects the start of `region` (a partition, candidate region or whole image) without
// reading outside it. Never throws; malformed structure yields warnings (FR-FS-006).
FsIdentity identifyFilesystem(IBlockSource& region);

}  // namespace rx
