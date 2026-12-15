#include "recoverx/reconstruct.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace rx {
namespace {

bool isPngType(const std::string& t) { return t == "png"; }
bool isZipFamily(const std::string& t) { return t == "zip" || t == "docx" || t == "xlsx" || t == "pptx" || t == "jar" || t == "apk"; }

// Validates an assembled buffer with the same format validators the carver uses.
// Returns the validated length when the buffer holds a *complete* file starting at offset 0.
std::optional<std::uint64_t> validatedLength(const Bytes& buf, const std::string& family, std::uint32_t cs) {
  MemorySource m(buf, cs);
  CarveOptions o;
  o.types = {family};
  o.alignment = 1u << 30;               // only position 0 is treated as a header; the validator may read the whole buffer
  o.window = static_cast<std::uint32_t>(std::max<std::size_t>(4096, buf.size() + 1));   // one window: no per-attempt 1 MiB buffer
  auto r = carve(m, o);
  for (auto& f : r.findings)
    if (f.sourceOffset == 0 && f.completeness == Completeness::Complete && f.size > 0) return f.size;
  return std::nullopt;
}

// A ZIP join is only trusted when every entry's data matches the CRC32 recorded in the central directory.
// Without an inflater, only stored (method 0) entries can be checked; archives with compressed entries are refused.
enum class ZipCheck { Verified, Mismatch, Unverifiable };
ZipCheck verifyZipEntries(const Bytes& b, std::uint64_t len) {
  if (len < 22 || len > b.size()) return ZipCheck::Mismatch;
  std::uint64_t eocd = 0;
  bool found = false;
  for (std::uint64_t p = len - 22; ; --p) {
    if (std::memcmp(&b[p], "PK\x05\x06", 4) == 0) { eocd = p; found = true; break; }
    if (p == 0 || len - p > 22 + 65535) break;
  }
  if (!found) return ZipCheck::Mismatch;
  std::uint32_t entries = le16(&b[eocd + 10]), cdOff = le32(&b[eocd + 16]);
  std::uint64_t p = cdOff;
  if (entries == 0) return ZipCheck::Mismatch;
  bool allStored = true;
  for (std::uint32_t i = 0; i < entries; ++i) {
    if (p + 46 > eocd || std::memcmp(&b[p], "PK\x01\x02", 4) != 0) return ZipCheck::Mismatch;
    std::uint16_t method = le16(&b[p + 10]);
    std::uint32_t crc = le32(&b[p + 16]), csize = le32(&b[p + 20]), lho = le32(&b[p + 42]);
    std::uint16_t nl = le16(&b[p + 28]), el = le16(&b[p + 30]), cl = le16(&b[p + 32]);
    if (method != 0) { allStored = false; p += 46u + nl + el + cl; continue; }
    if (std::uint64_t(lho) + 30 > b.size() || std::memcmp(&b[lho], "PK\x03\x04", 4) != 0) return ZipCheck::Mismatch;
    std::uint64_t data = std::uint64_t(lho) + 30 + le16(&b[lho + 26]) + le16(&b[lho + 28]);
    if (data + csize > len) return ZipCheck::Mismatch;
    if (crc32(&b[data], csize) != crc) return ZipCheck::Mismatch;
    p += 46u + nl + el + cl;
  }
  return allStored ? ZipCheck::Verified : ZipCheck::Unverifiable;
}

}  // namespace

bool reconstructionSupported(const std::string& t) { return isPngType(t) || isZipFamily(t); }

ReconResult reconstructBifragment(IBlockSource& src, std::uint64_t hdr, const std::string& fileType, const ReconOptions& o) {
  ReconResult res;
  if (!reconstructionSupported(fileType)) {
    res.supported = false;
    res.note = "no integrity check exists for this format, so a reconstruction could not be verified";
    return res;
  }
  const std::string family = isPngType(fileType) ? "png" : "zip";
  const std::uint32_t cs = std::max<std::uint32_t>(o.clusterSize, 1);
  if (hdr % cs) { res.note = "header is not on the cluster grid"; return res; }
  const std::uint64_t srcSize = src.size();

  // 1. baseline: where does contiguous parsing stop?
  std::uint64_t baselineLen = 0;
  {
    std::uint64_t winLen = std::min<std::uint64_t>(srcSize - hdr, std::uint64_t(o.maxFileClusters) * cs);
    auto region = BoundedRegion::make(std::shared_ptr<IBlockSource>(&src, [](IBlockSource*) {}), hdr, winLen);
    if (!region) return res;
    CarveOptions co; co.types = {family}; co.alignment = 1u << 30;
    auto base = carve(*region, co);
    bool found = false;
    for (auto& f : base.findings) if (f.sourceOffset == 0) {
      found = true;
      if (f.completeness == Completeness::Complete) { res.note = "already complete as a contiguous file"; return res; }
      baselineLen = f.size;
    }
    if (!found) { res.note = "no valid header at this offset"; return res; }
  }

  // 2. one read of everything that could belong to the file or the gap
  const std::uint64_t window = std::min<std::uint64_t>(srcSize - hdr, (std::uint64_t(o.maxFileClusters) + o.maxGapClusters + 1) * cs);
  Bytes region(static_cast<std::size_t>(window));
  auto rr = readFully(src, hdr, region);
  if (!rr.ok()) region.resize(rr.bytes);
  const std::uint64_t haveClusters = region.size() / cs;

  // PNG: every chunk before the first CRC failure is verified, so the split cannot lie earlier than that point.
  // ZIP: the local-header walk trusts recorded sizes and can run past the real fragment boundary, so it is no lower bound.
  const std::uint64_t kBase = family == "png" ? std::max<std::uint64_t>(1, baselineLen / cs) : 1;
  const std::uint64_t kEnd = std::min<std::uint64_t>(o.maxFileClusters - 1, std::max<std::uint64_t>(kBase, baselineLen / cs) + o.searchSlackClusters);
  std::vector<ReconCandidate> found;
  for (std::uint64_t k = kBase; k <= kEnd && res.attempts < o.maxAttempts; ++k) {
    if (k >= haveClusters) break;
    for (std::uint32_t g = 1; g <= o.maxGapClusters && res.attempts < o.maxAttempts; ++g) {
      std::uint64_t tailStart = k + g;
      if (tailStart >= haveClusters) break;
      std::uint64_t tailLen = std::min<std::uint64_t>((haveClusters - tailStart) * cs, (std::uint64_t(o.maxFileClusters) - k) * cs);
      Bytes assembled;
      assembled.reserve(static_cast<std::size_t>(k * cs + tailLen));
      assembled.insert(assembled.end(), region.begin(), region.begin() + static_cast<std::ptrdiff_t>(k * cs));
      assembled.insert(assembled.end(), region.begin() + static_cast<std::ptrdiff_t>(tailStart * cs), region.begin() + static_cast<std::ptrdiff_t>(tailStart * cs + tailLen));
      ++res.attempts;
      auto len = validatedLength(assembled, family, cs);
      if (!len || *len <= k * cs) continue;            // must genuinely use the second fragment
      if (family == "zip") {
        auto z = verifyZipEntries(assembled, *len);
        if (z == ZipCheck::Mismatch) continue;
        if (z == ZipCheck::Unverifiable) { res.note = "the archive has compressed entries whose contents cannot be checked without decompression, so no join can be verified"; res.attempts = std::max<std::uint64_t>(res.attempts, 1); return res; }
      }
      ReconCandidate c;
      c.type = fileType;
      c.gapClusters = g;
      c.extents = {{hdr, k * cs}, {hdr + tailStart * cs, *len - k * cs}};
      c.completeness = Completeness::Complete;
      c.score = (family == "png" ? 1.0 : 0.95) - 0.0005 * g;      // prefer small gaps; ordering only
      char buf[200];
      std::snprintf(buf, sizeof buf, "%s verified after joining two fragments: first %llu cluster(s), then skipping %u cluster(s)",
                    family == "png" ? "every PNG chunk CRC" : "the ZIP directory and every entry CRC32", (unsigned long long)k, g);
      c.rationale = buf;
      found.push_back(std::move(c));
    }
  }
  std::sort(found.begin(), found.end(), [](const ReconCandidate& a, const ReconCandidate& b) { return a.score > b.score; });
  // Several distinct verified answers means the data itself is ambiguous: keep them all and say so.
  const bool ambiguous = found.size() > 1;
  for (auto& c : found) {
    c.confidence = ambiguous ? Confidence::Low : Confidence::Medium;   // never High: bifragment is an assumption
    if (ambiguous) c.rationale += "; " + std::to_string(found.size()) + " different joins also verify";
  }
  if (found.size() > o.maxAlternatives) found.resize(o.maxAlternatives);
  res.candidates = std::move(found);
  if (res.candidates.empty()) res.note = "no two-fragment join produced a verified file (it may have more fragments, or its data was overwritten)";
  return res;
}

std::vector<Finding> reconstructionFindings(IBlockSource& src, const std::vector<Finding>& carved, const ReconOptions& opt, std::uint64_t firstId) {
  std::vector<Finding> out;
  std::uint64_t id = firstId;
  for (auto& f : carved) {
    if (f.method != Method::Carving || f.completeness == Completeness::Complete || !reconstructionSupported(f.fileType)) continue;
    auto r = reconstructBifragment(src, f.sourceOffset, f.fileType, opt);
    int alt = 0;
    for (auto& c : r.candidates) {
      Finding n;
      n.id = id++;
      n.method = Method::Reconstruction; n.state = FileState::Carved;
      n.completeness = c.completeness; n.confidence = c.confidence;
      char nm[64]; std::snprintf(nm, sizeof nm, "reconstructed_%012llx%s.%s", (unsigned long long)f.sourceOffset, alt ? ("_alt" + std::to_string(alt)).c_str() : "", f.fileType == "png" ? "png" : f.fileType.c_str());
      n.name = nm; n.nameIsOriginal = false; n.pathIsOriginal = false;
      n.fileType = f.fileType; n.mimeType = f.mimeType;
      n.extents = c.extents; n.sourceOffset = f.sourceOffset;
      for (auto& e : c.extents) n.size += e.length;
      n.scanMethod = "reconstruct:bifragment"; n.signaturePack = f.signaturePack;
      n.rationale = c.rationale + "; replaces the partial candidate at offset " + std::to_string(f.sourceOffset);
      n.warnings.push_back("EXPERIMENTAL: assembled from two fragments; the join is an assumption verified only by the format's own checksums.");
      out.push_back(std::move(n));
      ++alt;
    }
  }
  return out;
}

}  // namespace rx
