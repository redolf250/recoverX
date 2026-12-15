#pragma once
// Finding model shared by metadata recovery, carving, export and reporting (SRS 6.1).
#include "recoverx/block_source.hpp"
#include <set>

namespace rx {

enum class Method : std::uint8_t { Metadata, Carving, Reconstruction };
const char* toString(Method m) noexcept;

// Filesystem allocation status (FR-FS-005) or Carved for signature results.
enum class FileState : std::uint8_t { Allocated, Deleted, Orphaned, Carved };
const char* toString(FileState s) noexcept;

// Whether the recovered object is believed complete (FR-CAR-004, FR-EXP-007).
enum class Completeness : std::uint8_t { Complete, Partial, Uncertain, Unvalidated };
const char* toString(Completeness c) noexcept;

// A contiguous piece of output backed by source bytes (provenance map, FR-FRG-006).
struct Extent {
  std::uint64_t sourceOffset = 0;  // absolute offset within the analysed source
  std::uint64_t length = 0;
};

struct Finding {
  std::uint64_t id = 0;
  Method method = Method::Metadata;
  FileState state = FileState::Carved;
  Completeness completeness = Completeness::Unvalidated;
  Confidence confidence = Confidence::Unverified;
  std::string name;                 // file name (may be inferred)
  std::string path;                 // directory path without file name, '/'-separated
  bool nameIsOriginal = false;      // FR-FS-004: original vs reconstructed/inferred
  bool pathIsOriginal = false;
  std::string fileType;             // "jpeg", "png", "pdf", "docx", "zip", "mp4", "" ...
  std::string mimeType;
  std::uint64_t size = 0;           // logical size (sum of extents unless noted)
  std::uint64_t sourceOffset = 0;   // first byte on source (FR-CAR-007)
  std::vector<Extent> extents;      // output-to-source provenance
  std::string modified;             // observed timestamp (as stored), may be empty
  std::string scanMethod;           // e.g. "fat32-deleted-entry", "carve:jpeg"
  std::string signaturePack;        // version string for carved findings
  std::string rationale;            // confidence rationale (SRS 10.6)
  std::vector<std::string> warnings;
  std::uint64_t duplicateOf = 0;    // id of an identical earlier finding, 0 = none
  std::uint64_t containedIn = 0;    // id of an enclosing candidate, 0 = none
  std::string sha256;               // filled on demand (duplicates / export)
};

std::string fullPath(const Finding& f);

// ---- selection (FR-EXP-002) ----
struct FindingFilter {
  std::set<std::string> fileTypes;        // empty = all
  std::optional<std::uint64_t> minSize, maxSize;
  std::optional<std::uint64_t> srcBegin, srcEnd;   // by source offset
  std::optional<Method> method;
  std::optional<FileState> state;
  std::optional<Completeness> completeness;
  std::string nameContains;               // case-insensitive
};
std::vector<Finding> filterFindings(const std::vector<Finding>& in, const FindingFilter& f);

enum class SortKey { Name, Type, Size, SourceOffset, Method, State, Confidence };
void sortFindings(std::vector<Finding>& v, SortKey key, bool ascending = true);

// Reads the bytes of `f` through its extents. Bytes that cannot be read are zero-filled in
// `out` AND reported in `gaps` (offset,length in output coordinates) so callers never treat
// them as valid. Returns false only on hard failure (e.g. size overflow).
struct Gap { std::uint64_t offset = 0, length = 0; ErrorCode code = ErrorCode::Ok; };
bool readFinding(IBlockSource& src, const Finding& f, Bytes& out, std::vector<Gap>* gaps = nullptr,
                 std::uint64_t maxBytes = (1ull << 32));

}  // namespace rx
