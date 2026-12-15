#pragma once
// High-level scan orchestration shared by the CLI and the Qt application.
#include "recoverx/carver.hpp"
#include "recoverx/fat32.hpp"
#include "recoverx/partition.hpp"
#include "recoverx/reconstruct.hpp"
#include <functional>

namespace rx {

struct ScanOptions {
  bool partitions = true;        // partition table analysis
  bool lostPartitions = false;   // structure scan for partitions missing from the table
  bool filesystems = true;       // metadata recovery on supported filesystems
  bool includeAllocated = true;
  bool carving = true;
  bool markDuplicateFiles = false;
  bool reconstruct = false;      // EXPERIMENTAL: join two-fragment PNG/ZIP files; off by default
  ReconOptions recon;
  CarveOptions carve;
  LostScanOptions lost;
  std::atomic_bool* cancel = nullptr;
  // phase name, fraction 0..1 within phase
  std::function<void(const std::string&, double)> progress;
};

struct ScanResult {
  PartitionScan partitionScan;
  std::vector<PartitionInfo> lostPartitions;
  std::vector<Finding> findings;               // ids are unique and stable within this result
  std::vector<SkippedRange> skipped;           // unscanned (unreadable/missing) ranges from carving
  std::vector<std::string> warnings;
  std::string signaturePack;
  std::vector<std::string> filesystemsAnalysed;   // e.g. "FAT32 @ 1048576"
  bool cancelled = false;
};

ScanResult scanSource(SourcePtr src, const ScanOptions& opt = {});

}  // namespace rx
