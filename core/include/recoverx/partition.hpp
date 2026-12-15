#pragma once
// Partition table analysis (MBR/GPT, EBR chains) and lost-partition discovery (FR-PAR-*).
// Read-only: no repair or rewrite path exists (FR-PAR-005).
#include "recoverx/filesystem_id.hpp"
#include <atomic>

namespace rx {

enum class PartScheme : std::uint8_t { None = 0, Mbr, Gpt, Recovered };
const char* toString(PartScheme s) noexcept;

struct PartitionInfo {
  int index = 0;
  PartScheme scheme = PartScheme::None;
  std::uint64_t startByte = 0, lengthByte = 0;
  std::string typeId;               // MBR type "0x07" or GPT type GUID
  std::string typeName;             // best-effort friendly name
  std::string name;                 // GPT name when available
  std::string uniqueGuid;
  bool logical = false;             // MBR logical (EBR) partition
  bool bootable = false;
  Confidence confidence = Confidence::Unverified;   // reported with evidence, never silent
  std::string status;               // "confirmed" | "probable" | "damaged" | "candidate"
  FsType fs = FsType::Unknown;
  std::vector<std::string> evidence;
  std::vector<std::string> warnings;
};

struct PartitionScan {
  PartScheme scheme = PartScheme::None;
  bool protectiveMbr = false;
  bool primaryGptValid = false, backupGptValid = false;
  std::string diskGuid;
  std::vector<PartitionInfo> partitions;
  std::vector<std::string> warnings;
};

// Parses MBR / GPT (primary, falling back to backup) with full validation (CRC32, bounds,
// bounded allocation). Does not probe filesystems; see annotateFilesystems().
PartitionScan scanPartitionTable(IBlockSource& src);

// Fills fs/confidence for every partition by probing it through a BoundedRegion.
void annotateFilesystems(SourcePtr src, PartitionScan& scan);

struct LostScanOptions {
  std::uint64_t stepBytes = 1u << 20;     // probing stride (also tries classic 63/2048-sector offsets)
  std::uint64_t rangeBegin = 0, rangeEnd = 0;  // 0 end => whole source
  std::atomic_bool* cancel = nullptr;
};
// FR-PAR-003: finds partitions that the table does not describe, using validated filesystem
// structures. Results are `status = "candidate"` with evidence and never treated as confirmed.
std::vector<PartitionInfo> scanLostPartitions(SourcePtr src, const PartitionScan& known, const LostScanOptions& opt = {});

}  // namespace rx
