#include "recoverx/block_source.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#ifdef _WIN32
#define RX_FSEEK _fseeki64
#else
#define RX_FSEEK fseeko
#endif

namespace rx {

struct FileSource::Impl {
  std::FILE* f = nullptr;
  ~Impl() { if (f) std::fclose(f); }
};

FileSource::~FileSource() = default;

SourcePtr FileSource::open(const std::string& path, std::string* err, std::uint32_t sector) {
  namespace fs = std::filesystem;
  std::error_code ec;
  auto canon = fs::weakly_canonical(fsPath(path), ec);
  auto sz = fs::file_size(fsPath(path), ec);
  if (ec) { if (err) *err = "cannot stat '" + path + "': " + ec.message(); return nullptr; }
  std::FILE* f = std::fopen(path.c_str(), "rb");  // read-only; no write mode is ever used
  if (!f) { if (err) *err = "cannot open '" + path + "' for reading"; return nullptr; }
  std::shared_ptr<FileSource> s(new FileSource());
  s->impl_ = std::make_unique<Impl>();
  s->impl_->f = f;
  s->size_ = sz;
  s->sector_ = sector ? sector : 512;
  s->identity_ = canon.generic_string();
  return s;
}

ReadResult FileSource::read(std::uint64_t offset, MutByteSpan out) {
  if (!rangeWithin(offset, out.size(), size_)) {
    return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
  }
  if (out.empty()) return {0, ErrorCode::Ok};
  if (RX_FSEEK(impl_->f, static_cast<long long>(offset), SEEK_SET) != 0) return {0, ErrorCode::IoError};
  std::size_t n = std::fread(out.data(), 1, out.size(), impl_->f);
  if (n == out.size()) return {n, ErrorCode::Ok};
  return {n, std::ferror(impl_->f) ? ErrorCode::IoError : ErrorCode::ShortRead};
}

ReadResult MemorySource::read(std::uint64_t offset, MutByteSpan out) {
  if (!rangeWithin(offset, out.size(), data_.size()))
    return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
  if (!out.empty()) std::memcpy(out.data(), data_.data() + offset, out.size());
  return {out.size(), ErrorCode::Ok};
}

SourcePtr BoundedRegion::make(SourcePtr parent, std::uint64_t offset, std::uint64_t length) {
  if (!parent || !rangeWithin(offset, length, parent->size())) return nullptr;
  return SourcePtr(new BoundedRegion(std::move(parent), offset, length));
}

ReadResult BoundedRegion::read(std::uint64_t offset, MutByteSpan out) {
  if (!rangeWithin(offset, out.size(), length_))
    return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
  return parent_->read(offset_ + offset, out);  // cannot overflow: validated at make()
}

std::string BoundedRegion::identity() const {
  return parent_->identity() + "@" + std::to_string(offset_) + "+" + std::to_string(length_);
}

ReadResult FaultInjectingSource::read(std::uint64_t offset, MutByteSpan out) {
  ++calls_;
  if (!rangeWithin(offset, out.size(), size()))
    return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
  std::size_t want = out.size();
  if (maxRead_ && want > maxRead_) want = maxRead_;
  std::uint64_t end = offset + want;
  // find the earliest active fault overlapping [offset, end)
  Fault* hit = nullptr;
  std::uint64_t hitPos = 0;
  for (auto& f : faults_) {
    if (f.transientCount && f.triggered >= f.transientCount) continue;  // healed
    if (f.end <= offset || f.begin >= end) continue;
    std::uint64_t pos = std::max(f.begin, offset);
    if (!hit || pos < hitPos) { hit = &f; hitPos = pos; }
  }
  std::size_t good = hit ? static_cast<std::size_t>(hitPos - offset) : want;
  if (good) {
    auto r = inner_->read(offset, out.subspan(0, good));
    if (!r.ok()) return r;
  }
  if (hit) { ++hit->triggered; return {good, hit->code}; }
  if (want < out.size()) return {want, ErrorCode::ShortRead};
  return {want, ErrorCode::Ok};
}

ReadResult readFully(IBlockSource& src, std::uint64_t offset, MutByteSpan out) {
  std::size_t done = 0;
  while (done < out.size()) {
    auto r = src.read(offset + done, out.subspan(done));
    done += r.bytes;
    if (r.code == ErrorCode::Ok) { if (done == out.size()) break; continue; }
    if (r.code == ErrorCode::ShortRead && r.bytes > 0) continue;  // progress made; keep going
    return {done, r.code};
  }
  return {done, ErrorCode::Ok};
}

}  // namespace rx
