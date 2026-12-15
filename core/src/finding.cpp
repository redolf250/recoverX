#include "recoverx/finding.hpp"
#include <algorithm>
#include <cctype>

namespace rx {

const char* toString(Method m) noexcept {
  switch (m) { case Method::Metadata: return "metadata"; case Method::Carving: return "carving"; case Method::Reconstruction: return "reconstruction"; }
  return "?";
}
const char* toString(FileState s) noexcept {
  switch (s) { case FileState::Allocated: return "allocated"; case FileState::Deleted: return "deleted";
    case FileState::Orphaned: return "orphaned"; case FileState::Carved: return "carved"; }
  return "?";
}
const char* toString(Completeness c) noexcept {
  switch (c) { case Completeness::Complete: return "complete"; case Completeness::Partial: return "partial";
    case Completeness::Uncertain: return "uncertain"; case Completeness::Unvalidated: return "unvalidated"; }
  return "?";
}

std::string fullPath(const Finding& f) {
  if (f.path.empty()) return f.name;
  return f.path + (f.path.back() == '/' ? "" : "/") + f.name;
}

static std::string lower(std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

std::vector<Finding> filterFindings(const std::vector<Finding>& in, const FindingFilter& f) {
  std::vector<Finding> out;
  std::string needle = lower(f.nameContains);
  for (const auto& x : in) {
    if (!f.fileTypes.empty() && !f.fileTypes.count(x.fileType)) continue;
    if (f.minSize && x.size < *f.minSize) continue;
    if (f.maxSize && x.size > *f.maxSize) continue;
    if (f.srcBegin && x.sourceOffset < *f.srcBegin) continue;
    if (f.srcEnd && x.sourceOffset >= *f.srcEnd) continue;
    if (f.method && x.method != *f.method) continue;
    if (f.state && x.state != *f.state) continue;
    if (f.completeness && x.completeness != *f.completeness) continue;
    if (!needle.empty() && lower(x.name).find(needle) == std::string::npos) continue;
    out.push_back(x);
  }
  return out;
}

void sortFindings(std::vector<Finding>& v, SortKey key, bool asc) {
  auto cmp = [&](const Finding& a, const Finding& b) {
    switch (key) {
      case SortKey::Name: return fullPath(a) < fullPath(b);
      case SortKey::Type: return a.fileType < b.fileType;
      case SortKey::Size: return a.size < b.size;
      case SortKey::SourceOffset: return a.sourceOffset < b.sourceOffset;
      case SortKey::Method: return a.method < b.method;
      case SortKey::State: return a.state < b.state;
      case SortKey::Confidence: return a.confidence < b.confidence;
    }
    return false;
  };
  std::stable_sort(v.begin(), v.end(), [&](const Finding& a, const Finding& b) { return asc ? cmp(a, b) : cmp(b, a); });
}

bool readFinding(IBlockSource& src, const Finding& f, Bytes& out, std::vector<Gap>* gaps, std::uint64_t maxBytes) {
  std::uint64_t total = 0;
  for (const auto& e : f.extents) {
    auto t = checkedAdd(total, e.length);
    if (!t) return false;
    total = *t;
  }
  if (total > maxBytes) return false;
  out.assign(static_cast<std::size_t>(total), 0);
  std::uint64_t pos = 0;
  for (const auto& e : f.extents) {
    std::uint64_t done = 0;
    while (done < e.length) {
      std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(e.length - done, 1u << 20));
      auto r = src.read(e.sourceOffset + done, MutByteSpan(out.data() + pos + done, chunk));
      done += r.bytes;
      if (!r.ok()) {
        // advance over the unreadable sector so a gap is recorded and we never loop forever
        std::uint64_t ss = std::max<std::uint32_t>(1, src.sectorSize());
        std::uint64_t bad = std::min<std::uint64_t>(e.length - done, ss - (e.sourceOffset + done) % ss);
        if (gaps) {
          if (!gaps->empty() && gaps->back().offset + gaps->back().length == pos + done && gaps->back().code == r.code)
            gaps->back().length += bad;
          else gaps->push_back({pos + done, bad, r.code});
        }
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(pos + done), bad, 0);
        done += bad;
      }
    }
    pos += e.length;
  }
  return true;
}

}  // namespace rx
