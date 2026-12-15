#include "recoverx/scan.hpp"

namespace rx {

ScanResult scanSource(SourcePtr src, const ScanOptions& opt) {
  ScanResult res;
  res.signaturePack = signaturePackVersion();
  auto prog = [&](const char* ph, double f) { if (opt.progress) opt.progress(ph, f); };
  auto cancelled = [&] { return opt.cancel && opt.cancel->load(); };

  if (opt.partitions) {
    prog("partitions", 0);
    res.partitionScan = scanPartitionTable(*src);
    annotateFilesystems(src, res.partitionScan);
    for (auto& w : res.partitionScan.warnings) res.warnings.push_back(w);
    prog("partitions", 1);
  }
  if (opt.lostPartitions && !cancelled()) {
    prog("lost-partitions", 0);
    LostScanOptions lo = opt.lost;
    lo.cancel = opt.cancel;
    res.lostPartitions = scanLostPartitions(src, res.partitionScan, lo);
    prog("lost-partitions", 1);
  }

  if (opt.filesystems && !cancelled()) {
    prog("filesystems", 0);
    struct Vol { std::uint64_t off, len; FsType fs; };
    std::vector<Vol> vols;
    for (auto& p : res.partitionScan.partitions) if (p.lengthByte && p.fs != FsType::Unknown) vols.push_back({p.startByte, p.lengthByte, p.fs});
    for (auto& p : res.lostPartitions) if (p.lengthByte) vols.push_back({p.startByte, p.lengthByte, p.fs});
    if (vols.empty()) {                            // superfloppy / bare volume image
      auto id = identifyFilesystem(*src);
      if (id.type != FsType::Unknown) vols.push_back({0, src->size(), id.type});
    }
    std::size_t n = 0;
    for (auto& v : vols) {
      if (cancelled()) break;
      if (v.fs == FsType::Fat32) {
        auto region = BoundedRegion::make(src, v.off, v.len);
        if (!region) continue;
        Fat32Options fo; fo.baseOffset = v.off; fo.includeAllocated = opt.includeAllocated; fo.cancel = opt.cancel;
        auto r = analyzeFat32(*region, fo);
        res.filesystemsAnalysed.push_back("FAT32 @ " + std::to_string(v.off));
        for (auto& w : r.warnings) res.warnings.push_back("FAT32 @" + std::to_string(v.off) + ": " + w);
        if (!r.ok) res.warnings.push_back("FAT32 @" + std::to_string(v.off) + ": " + r.error);
        for (auto& f : r.findings) res.findings.push_back(std::move(f));
      } else {
        res.warnings.push_back(std::string(toString(v.fs)) + " @" + std::to_string(v.off) +
                               ": identified; metadata recovery not implemented for this filesystem (carving only)");
      }
      prog("filesystems", double(++n) / double(vols.size()));
    }
  }

  if (opt.carving && !cancelled()) {
    CarveOptions co = opt.carve;
    co.cancel = opt.cancel;
    co.progress = [&](std::uint64_t d, std::uint64_t t) { prog("carving", t ? double(d) / double(t) : 1.0); };
    auto c = carve(*src, co);
    res.skipped = std::move(c.skipped);
    for (auto& w : c.warnings) res.warnings.push_back(w);
    std::vector<Finding> carvedCopy = c.findings;
    for (auto& f : c.findings) res.findings.push_back(std::move(f));
    if (opt.reconstruct && !cancelled()) {
      prog("reconstruction (experimental)", 0);
      ReconOptions ro = opt.recon;
      ro.clusterSize = std::max<std::uint32_t>(ro.clusterSize, src->sectorSize());
      for (auto& f : reconstructionFindings(*src, carvedCopy, ro, 0)) res.findings.push_back(std::move(f));
      prog("reconstruction (experimental)", 1);
    }
  }
  res.cancelled = cancelled();

  std::uint64_t id = 1;
  for (auto& f : res.findings) f.id = id++;
  markOverlaps(res.findings);
  if (opt.markDuplicateFiles) markDuplicates(*src, res.findings);
  return res;
}

}  // namespace rx
