#include "recoverx/range_map.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rx {

const char* toString(RangeState s) noexcept {
  switch (s) {
    case RangeState::Pending: return "pending";
    case RangeState::Acquired: return "acquired";
    case RangeState::Unreadable: return "unreadable";
    case RangeState::Skipped: return "skipped";
  }
  return "?";
}

RangeMap::RangeMap(std::uint64_t total) : total_(total) {
  if (total) r_.push_back({0, total, RangeState::Pending, ErrorCode::Ok});
}

bool RangeMap::set(std::uint64_t b, std::uint64_t e, RangeState st, ErrorCode err) {
  if (b >= e || e > total_) return false;
  std::vector<Range> out;
  out.reserve(r_.size() + 2);
  for (const auto& x : r_) {
    if (x.end <= b || x.begin >= e) { out.push_back(x); continue; }
    if (x.begin < b) out.push_back({x.begin, b, x.state, x.lastError});
    if (x.end > e) out.push_back({e, x.end, x.state, x.lastError});
  }
  out.push_back({b, e, st, st == RangeState::Unreadable ? err : ErrorCode::Ok});
  std::sort(out.begin(), out.end(), [](const Range& a, const Range& c) { return a.begin < c.begin; });
  r_ = std::move(out);
  normalize();
  return true;
}

void RangeMap::normalize() {
  std::vector<Range> m;
  for (const auto& x : r_) {
    if (!m.empty() && m.back().state == x.state && m.back().lastError == x.lastError && m.back().end == x.begin)
      m.back().end = x.end;
    else
      m.push_back(x);
  }
  r_ = std::move(m);
}

std::uint64_t RangeMap::bytesIn(RangeState s) const {
  std::uint64_t n = 0;
  for (const auto& x : r_) if (x.state == s) n += x.length();
  return n;
}

std::uint64_t RangeMap::firstMissing(std::uint64_t b, std::uint64_t e) const {
  if (e > total_) e = total_;
  std::uint64_t pos = b;
  for (const auto& x : r_) {
    if (x.end <= pos) continue;
    if (x.begin >= e) break;
    if (x.state != RangeState::Acquired) return std::max(pos, x.begin);
    pos = x.end;
    if (pos >= e) return e;
  }
  return pos >= e ? e : pos;
}

bool RangeMap::fullyAcquired(std::uint64_t b, std::uint64_t e) const {
  if (b >= e) return true;
  if (e > total_) return false;
  return firstMissing(b, e) == e;
}

bool RangeMap::save(const std::string& path, std::string* err) const {
  std::string tmp = path + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) { if (err) *err = "cannot write " + tmp; return false; }
    f << "RXMAP1\ntotal " << total_ << "\n";
    for (const auto& x : r_) f << x.begin << ' ' << x.end << ' ' << toString(x.state) << ' ' << toString(x.lastError) << "\n";
    f.flush();
    if (!f) { if (err) *err = "write failed " + tmp; return false; }
  }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);  // atomic replace on same volume
  if (ec) {
    std::filesystem::remove(path, ec);
    std::filesystem::rename(tmp, path, ec);
    if (ec) { if (err) *err = "rename failed: " + ec.message(); return false; }
  }
  return true;
}

bool RangeMap::load(const std::string& path, RangeMap& out, std::string* err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { if (err) *err = "cannot open map " + path; return false; }
  std::string magic, key;
  std::uint64_t total = 0;
  if (!(f >> magic) || magic != "RXMAP1" || !(f >> key >> total) || key != "total") {
    if (err) *err = "bad map header";
    return false;
  }
  RangeMap m(total);
  std::uint64_t b, e, expect = 0;
  std::string st, er;
  while (f >> b >> e >> st >> er) {
    if (b != expect || e <= b || e > total) { if (err) *err = "map ranges inconsistent"; return false; }
    expect = e;
    RangeState rs = RangeState::Pending;
    if (st == "acquired") rs = RangeState::Acquired;
    else if (st == "unreadable") rs = RangeState::Unreadable;
    else if (st == "skipped") rs = RangeState::Skipped;
    else if (st != "pending") { if (err) *err = "bad state"; return false; }
    if (rs != RangeState::Pending || er != "ok") m.set(b, e, rs, errorFromString(er));
  }
  if (expect != total) { if (err) *err = "map does not cover total"; return false; }
  out = std::move(m);
  return true;
}

}  // namespace rx
