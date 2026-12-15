#include "recoverx/acquisition.hpp"
#include "recoverx/sha256.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

namespace rx {
namespace fs = std::filesystem;

const char* toString(AcqStatus s) noexcept {
  switch (s) {
    case AcqStatus::Complete: return "complete";
    case AcqStatus::CompleteWithErrors: return "completed_with_errors";
    case AcqStatus::Cancelled: return "cancelled";
    case AcqStatus::Interrupted: return "interrupted";
    case AcqStatus::Failed: return "failed";
  }
  return "?";
}

bool sameFile(const std::string& a, const std::string& b) {
  std::error_code ec;
  auto ca = fs::weakly_canonical(fsPath(a), ec);
  auto cb = fs::weakly_canonical(fsPath(b), ec);
  if (ca == cb) return true;
  if (fs::exists(fsPath(a), ec) && fs::exists(fsPath(b), ec)) return fs::equivalent(fsPath(a), fsPath(b), ec);
  return false;
}

std::string hashFile(const std::string& path, std::string* err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { if (err) *err = "cannot open " + path; return {}; }
  Sha256 h;
  Bytes buf(1 << 20);
  while (f) {
    f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    auto n = f.gcount();
    if (n > 0) h.update(buf.data(), static_cast<std::size_t>(n));
  }
  return h.finishHex();
}

bool verifyImage(const std::string& imagePath, const std::string& expected, std::string* actual) {
  std::string e;
  auto h = hashFile(imagePath, &e);
  if (actual) *actual = h;
  return !h.empty() && h == expected;
}

namespace {

struct Ctx {
  AcquireOptions& o;
  AcquireReport& rep;
  RangeMap& map;
  std::fstream img;
  std::uint64_t base;       // rangeBegin
  std::uint64_t len;        // range length
  std::uint32_t sector;
  Bytes buf;
  std::uint32_t consecutiveFail = 0;
  Sha256 streamHash;
  bool streamValid = true;  // becomes false if anything deviates from a clean in-order pass
  std::uint64_t nextStream = 0;
  std::uint64_t doneBytes = 0;

  bool cancelled() const { return o.cancel && o.cancel->load(); }

  bool writeAt(std::uint64_t imgOff, const std::uint8_t* p, std::size_t n) {
    img.seekp(static_cast<std::streamoff>(imgOff));
    img.write(reinterpret_cast<const char*>(p), static_cast<std::streamsize>(n));
    img.flush();
    return static_cast<bool>(img);
  }

  // Attempts to read [imgOff, imgOff+n); marks the valid prefix Acquired. Returns result.
  ReadResult tryRead(std::uint64_t imgOff, std::size_t n, bool& writeOk) {
    writeOk = true;
    auto r = o.source->read(base + imgOff, MutByteSpan(buf.data(), n));
    if (r.bytes > 0) {
      if (!writeAt(imgOff, buf.data(), r.bytes)) { writeOk = false; return r; }
      map.set(imgOff, imgOff + r.bytes, RangeState::Acquired);
      if (streamValid && imgOff == nextStream && r.ok()) {
        streamHash.update(buf.data(), r.bytes);
        nextStream += r.bytes;
      } else {
        streamValid = false;
      }
      doneBytes += r.bytes;
    }
    if (!r.ok()) streamValid = false;
    return r;
  }
};

void sleepMs(std::uint32_t ms) { if (ms) std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void finalizeCounts(AcquireReport& rep) {
  rep.bytesAcquired = rep.map.bytesIn(RangeState::Acquired);
  rep.bytesUnreadable = rep.map.bytesIn(RangeState::Unreadable);
  rep.bytesPending = rep.map.bytesIn(RangeState::Pending);
  rep.bytesSkipped = rep.map.bytesIn(RangeState::Skipped);
}

}  // namespace

AcquireReport acquire(AcquireOptions& opt) {
  AcquireReport rep;
  rep.startedAt = utcNowIso();
  auto fail = [&](std::string m) { rep.status = AcqStatus::Failed; rep.error = std::move(m); rep.finishedAt = utcNowIso(); return rep; };

  if (!opt.source) return fail("no source");
  if (opt.imagePath.empty()) return fail("no destination image path");
  if (sameFile(opt.source->identity(), opt.imagePath)) return fail("destination is the source: refusing (FR-ACQ-002)");
  if (opt.mapPath.empty()) opt.mapPath = opt.imagePath + ".rxmap";
  if (sameFile(opt.source->identity(), opt.mapPath)) return fail("map path is the source: refusing");

  std::uint64_t ssz = opt.source->size();
  std::uint64_t rb = opt.rangeBegin, re = opt.rangeEnd ? opt.rangeEnd : ssz;
  if (rb >= re || re > ssz) return fail("invalid acquisition range");
  if (opt.blockSize == 0) return fail("blockSize must be > 0");
  std::uint32_t sector = opt.source->sectorSize() ? opt.source->sectorSize() : 512;
  std::uint64_t len = re - rb;
  rep.sourceIdentity = opt.source->identity();
  rep.sourceSize = ssz; rep.rangeBegin = rb; rep.rangeEnd = re;
  rep.sectorSize = sector; rep.blockSize = opt.blockSize;

  // --- map / image set-up, including resume validation (FR-ACQ-012) ---
  RangeMap map(len);
  std::error_code ec;
  bool imgExists = fs::exists(fsPath(opt.imagePath), ec);
  bool mapExists = fs::exists(fsPath(opt.mapPath), ec);
  if (opt.resume && imgExists && mapExists) {
    RangeMap loaded;
    std::string e;
    if (!RangeMap::load(opt.mapPath, loaded, &e)) return fail("cannot resume: " + e);
    if (loaded.total() != len) return fail("cannot resume: map size differs from selected range");
    if (fs::file_size(fsPath(opt.imagePath), ec) != len) return fail("cannot resume: image size differs from selected range");
    map = std::move(loaded);
    rep.resumed = true;
  } else {
    if (imgExists && !mapExists && opt.resume) rep.warnings.push_back("image existed without a map; starting a fresh acquisition (existing image overwritten)");
    std::ofstream create(opt.imagePath, std::ios::binary | std::ios::trunc);
    if (!create) return fail("cannot create image file");
    create.close();
    fs::resize_file(fsPath(opt.imagePath), len, ec);
    if (ec) return fail("cannot size image: " + ec.message());
  }
  // previously-Unreadable ranges are retried on resume
  for (auto r : std::vector<Range>(map.ranges()))
    if (r.state == RangeState::Unreadable) map.set(r.begin, r.end, RangeState::Pending);

  Ctx c{opt, rep, map, {}, rb, len, sector, Bytes(opt.blockSize), 0, {}, true, 0, 0};
  c.img.open(opt.imagePath, std::ios::in | std::ios::out | std::ios::binary);
  if (!c.img) return fail("cannot open image for writing");
  c.doneBytes = map.bytesIn(RangeState::Acquired);
  if (rep.resumed) c.streamValid = false;  // a resumed run is not a single in-order pass

  struct Deferred { std::uint64_t b, e; ErrorCode code; };
  std::vector<Deferred> deferred;
  bool stopped = false, cancelled = false;
  std::string saveErr;
  auto persist = [&] { return map.save(opt.mapPath, &saveErr); };

  auto reportProgress = [&] { if (opt.progress) opt.progress(c.doneBytes, len); };

  // Revisits one deferred region sector-by-sector with bounded retries (FR-ACQ-013).
  // returns 0 ok, 1 cancelled, 2 fatal write error
  auto retryRegion = [&](const Deferred& d) -> int {
    for (std::uint64_t cur = d.b; cur < d.e; ) {
      if (c.cancelled()) return 1;
      std::uint64_t next = std::min<std::uint64_t>(d.e, (cur / sector + 1) * sector);
      auto n = static_cast<std::size_t>(next - cur);
      std::uint32_t tries = 0;
      ReadResult r{};
      bool wok = true;
      for (;;) {
        r = c.tryRead(cur, n, wok);
        if (!wok) return 2;
        if (r.ok() || tries >= opt.retry.maxRetries) break;
        ++tries; ++rep.totalRetries;
        sleepMs(opt.retry.delayMs);
      }
      if (!r.ok()) {
        std::uint64_t failAt = cur + r.bytes;
        map.set(failAt, next, RangeState::Unreadable, r.code);
        rep.events.push_back({failAt, next - failAt, r.code, tries, utcNowIso(), "unreadable after bounded retries"});
      } else if (tries) {
        rep.events.push_back({cur, n, ErrorCode::Ok, tries, utcNowIso(), "recovered after retry"});
      }
      cur = next;
    }
    return 0;
  };

  // --- pass 1: iterate blocks over everything not yet acquired ---
  for (std::uint64_t pos = 0; pos < len && !stopped; ) {
    if (c.cancelled()) { cancelled = true; break; }
    std::uint64_t end = std::min<std::uint64_t>(pos + opt.blockSize, len);
    if (map.fullyAcquired(pos, end)) { pos = end; continue; }      // never rewrite verified ranges
    // narrow to first non-acquired part of the block
    std::uint64_t b = map.firstMissing(pos, end);
    std::uint64_t cur = b;
    while (cur < end) {
      // skip already-acquired islands inside the block
      if (map.fullyAcquired(cur, std::min<std::uint64_t>(cur + sector, end))) { cur += sector; continue; }
      std::uint64_t chunkEnd = end;
      // do not cross into acquired data (avoid rewriting): stop at next acquired range start
      for (const auto& r : map.ranges())
        if (r.state == RangeState::Acquired && r.begin > cur && r.begin < chunkEnd) { chunkEnd = r.begin; break; }
      bool wok;
      auto n = static_cast<std::size_t>(chunkEnd - cur);
      auto r = c.tryRead(cur, n, wok);
      if (!wok) { persist(); return fail("write to image failed (destination full or unavailable)"); }
      if (r.ok()) { c.consecutiveFail = 0; cur = chunkEnd; continue; }
      // failure after r.bytes valid bytes
      std::uint64_t failAt = cur + r.bytes;
      ++c.consecutiveFail;
      rep.events.push_back({failAt, chunkEnd - failAt, r.code, 0, utcNowIso(), "first-pass read failure"});
      if (opt.healthyFirst) {
        deferred.push_back({failAt, chunkEnd, r.code});
      } else {
        int rc = retryRegion({failAt, chunkEnd, r.code});   // retry inline, in order
        if (rc == 1) { cancelled = true; break; }
        if (rc == 2) { persist(); return fail("write to image failed (destination full or unavailable)"); }
      }
      cur = chunkEnd;
      if (opt.maxConsecutiveFailures && c.consecutiveFail >= opt.maxConsecutiveFailures) {
        stopped = true;
        rep.stoppedEarly = true;
        rep.warnings.push_back("Stopped after " + std::to_string(c.consecutiveFail) +
                               " consecutive read failures: the device may be deteriorating. Continued reading may increase risk; consider professional laboratory handling.");
        break;
      }
    }
    pos = end;
    reportProgress();
    if (!persist()) return fail("cannot persist acquisition map: " + saveErr);
  }

  // --- pass 2: revisit deferred regions (healthy-region-first strategy) ---
  if (!cancelled) {
    for (const auto& d : deferred) {
      int rc = retryRegion(d);
      if (rc == 1) { cancelled = true; break; }
      if (rc == 2) { persist(); return fail("write to image failed (destination full or unavailable)"); }
    }
  }
  reportProgress();
  c.img.flush();
  c.img.close();
  if (!persist()) return fail("cannot persist acquisition map: " + saveErr);

  rep.map = map;
  finalizeCounts(rep);
  if (cancelled) rep.status = AcqStatus::Cancelled;
  else if (stopped) rep.status = AcqStatus::Interrupted;
  else if (rep.bytesPending == 0 && rep.bytesUnreadable == 0) rep.status = AcqStatus::Complete;
  else rep.status = AcqStatus::CompleteWithErrors;

  if (rep.status == AcqStatus::Complete || rep.status == AcqStatus::CompleteWithErrors) {
    std::string e;
    rep.imageSha256 = hashFile(opt.imagePath, &e);
    if (c.streamValid && rep.status == AcqStatus::Complete && c.nextStream == len) rep.sourceStreamSha256 = c.streamHash.finishHex();
  }
  if (rep.bytesUnreadable)
    rep.warnings.push_back("Image contains " + std::to_string(rep.bytesUnreadable) +
                           " unreadable bytes stored as zero in the image file; the acquisition map is authoritative. The image hash covers the image file, not the unreadable source bytes.");
  rep.finishedAt = utcNowIso();
  return rep;
}

SourcePtr PartialImageSource::open(const std::string& imagePath, const std::string& mapPath, std::string* err) {
  auto in = FileSource::open(imagePath, err);
  if (!in) return nullptr;
  RangeMap m;
  if (!RangeMap::load(mapPath, m, err)) return nullptr;
  if (m.total() != in->size()) { if (err) *err = "map size does not match image size"; return nullptr; }
  return SourcePtr(new PartialImageSource(std::move(in), std::move(m)));
}

ReadResult PartialImageSource::read(std::uint64_t offset, MutByteSpan out) {
  if (!rangeWithin(offset, out.size(), size()))
    return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
  if (out.empty()) return {0, ErrorCode::Ok};
  std::uint64_t end = offset + out.size();
  std::uint64_t miss = map_.firstMissing(offset, end);
  std::size_t good = static_cast<std::size_t>(miss - offset);
  if (good) {
    auto r = inner_->read(offset, out.subspan(0, good));
    if (!r.ok()) return r;
  }
  if (miss < end) return {good, ErrorCode::MissingRange};
  return {good, ErrorCode::Ok};
}

}  // namespace rx
