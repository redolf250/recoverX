#include "recoverx/exporter.hpp"
#include "recoverx/json.hpp"
#include "recoverx/sha256.hpp"
#include "recoverx/acquisition.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace rx {
namespace fs = std::filesystem;

std::string sanitizeFileName(const std::string& in) {
  std::string s;
  for (unsigned char c : in) {
    if (c < 32 || c == 127 || std::strchr("<>:\"/\\|?*", c)) s += '_';
    else s += static_cast<char>(c);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
  std::size_t lead = 0;
  while (lead < s.size() && s[lead] == ' ') ++lead;
  s.erase(0, lead);
  if (s.empty() || s == "." || s == "..") s = "unnamed";
  // reserved Windows device names (with or without extension)
  std::string stem = s.substr(0, s.find('.'));
  for (auto& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  static const char* reserved[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                   "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
  for (auto r : reserved) if (stem == r) { s = "_" + s; break; }
  // cap length (bytes) while keeping the extension
  if (s.size() > 200) {
    auto dot = s.rfind('.');
    std::string ext = (dot != std::string::npos && s.size() - dot <= 16) ? s.substr(dot) : "";
    s = s.substr(0, 200 - ext.size()) + ext;
  }
  return s;
}

DestinationCheck checkDestination(const std::string& destDir, const std::string& sourceIdentity, std::uint64_t bytesNeeded) {
  DestinationCheck r;
  if (destDir.empty()) { r.error = "no destination selected"; return r; }
  std::error_code ec;
  auto dest = fs::weakly_canonical(fsPath(destDir), ec);
  if (ec) { r.error = "invalid destination: " + ec.message(); return r; }
  if (!sourceIdentity.empty()) {
    auto src = fsPath(sourceIdentity);
    // source identity may carry a "@offset+len" suffix for bounded regions
    auto at = sourceIdentity.find('@');
    if (at != std::string::npos) src = fsPath(sourceIdentity.substr(0, at));
    std::error_code e2;
    auto srcC = fs::weakly_canonical(src, e2);
    if (!e2) {
      if (srcC == dest) { r.error = "destination is the source"; return r; }
      // a destination located inside a source *file* path is impossible; inside a source directory is unsafe
      if (fs::is_directory(srcC, e2)) {
        auto rel = fs::relative(dest, srcC, e2);
        if (!e2 && !rel.empty() && *rel.begin() != "..") { r.error = "destination is inside the source"; return r; }
      }
    }
    // raw volume device, e.g. \\.\E:  -> destination on the same drive letter is refused
    if (sourceIdentity.size() >= 6 && sourceIdentity.rfind("\\\\.\\", 0) == 0 && std::isalpha(static_cast<unsigned char>(sourceIdentity[4])) && sourceIdentity[5] == ':') {
      auto d = dest.string();
      if (d.size() >= 2 && d[1] == ':' && std::tolower(static_cast<unsigned char>(d[0])) == std::tolower(static_cast<unsigned char>(sourceIdentity[4]))) {
        r.error = "destination is on the source volume"; return r;
      }
    } else if (sourceIdentity.rfind("\\\\.\\PHYSICALDRIVE", 0) == 0 || sourceIdentity.rfind("\\\\.\\PhysicalDrive", 0) == 0 || sourceIdentity.rfind("/dev/", 0) == 0) {
      r.warnings.push_back("cannot verify that the destination is on a different physical device than the source; choose a different disk");
    } else if (fs::is_regular_file(srcC, e2)) {
      auto parent = srcC.parent_path();
      if (!parent.empty() && parent == dest) r.warnings.push_back("destination is the same folder as the source image");
    }
  }
  fs::create_directories(dest, ec);
  if (ec) { r.error = "cannot create destination: " + ec.message(); return r; }
  if (bytesNeeded) {
    auto sp = fs::space(dest, ec);
    if (!ec && sp.available < bytesNeeded) { r.error = "insufficient free space on destination"; return r; }
  }
  r.ok = true;
  return r;
}

namespace {

std::string isoNow() { return utcNowIso(); }

bool uniquePath(const fs::path& dir, const std::string& name, fs::path& out, bool& renamed) {
  std::error_code ec;
  auto stem = fs::path(name).stem().string();
  auto ext = fs::path(name).extension().string();
  out = dir / name;
  renamed = false;
  for (int n = 1; fs::exists(out, ec) && n < 100000; ++n) {
    out = dir / (stem + " (" + std::to_string(n) + ")" + ext);
    renamed = true;
  }
  return !fs::exists(out, ec);
}

}  // namespace

ExportReport exportFindings(IBlockSource& src, const std::vector<Finding>& findings, const std::set<std::uint64_t>& selected, const ExportOptions& opt) {
  ExportReport rep;
  std::uint64_t need = 0;
  for (auto& f : findings) if (selected.count(f.id)) need += f.size;
  auto chk = checkDestination(opt.destDir, opt.sourceIdentity.empty() ? src.identity() : opt.sourceIdentity, need);
  rep.warnings = chk.warnings;
  if (!chk.ok) { rep.error = chk.error; return rep; }
  std::error_code ec;
  fs::path root = fs::weakly_canonical(fsPath(opt.destDir), ec);
  for (const auto& f : findings) {
    if (!selected.count(f.id)) continue;
    if (opt.cancel && opt.cancel->load()) { rep.warnings.push_back("export cancelled"); break; }
    ExportRecord rec;
    rec.findingId = f.id; rec.validation = toString(f.completeness); rec.confidence = toString(f.confidence);
    // build a safe relative directory
    fs::path dir = root;
    if (f.method == Method::Carving) dir /= "carved" / fs::path(sanitizeFileName(f.fileType.empty() ? "unknown" : f.fileType));
    else {
      std::string p = f.path;
      std::size_t start = 0;
      while (start <= p.size() && !p.empty()) {
        auto slash = p.find('/', start);
        std::string comp = p.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!comp.empty()) dir /= sanitizeFileName(comp);
        if (slash == std::string::npos) break;
        start = slash + 1;
      }
    }
    fs::path out;
    bool renamed = false;
    fs::create_directories(dir, ec);
    // containment guard: the final directory must remain inside the destination root
    auto canonDir = fs::weakly_canonical(dir, ec);
    auto rel = fs::relative(canonDir, root, ec);
    if (ec || (!rel.empty() && *rel.begin() == "..")) { rec.error = "path escapes destination"; rep.records.push_back(rec); continue; }
    if (!uniquePath(dir, sanitizeFileName(f.name), out, renamed)) { rec.error = "cannot find a free file name"; rep.records.push_back(rec); continue; }
    rec.renamedForCollision = renamed;
    Bytes data;
    if (!readFinding(src, f, data, &rec.gaps, opt.maxBytesPerFile)) { rec.error = "file too large or extent arithmetic overflow"; rep.records.push_back(rec); continue; }
    std::FILE* fp = std::fopen(out.string().c_str(), "wbx");      // exclusive create: never overwrite
    if (!fp) { rec.error = "cannot create output file"; rep.records.push_back(rec); continue; }
    bool wrote = data.empty() || std::fwrite(data.data(), 1, data.size(), fp) == data.size();
    wrote = (std::fclose(fp) == 0) && wrote;
    if (!wrote) { std::filesystem::remove(out, ec); rec.error = "write failed (destination full?)"; rep.records.push_back(rec); continue; }
    rec.ok = true; rec.outputPath = out.generic_string(); rec.size = data.size();
    rec.sha256 = Sha256::hashHex(data); rec.timestamp = isoNow();
    if (!rec.gaps.empty()) rec.validation = "partial";
    rep.records.push_back(std::move(rec));
  }
  // manifest
  JsonWriter j;
  j.beginObject().kv("tool", "RecoverX").kv("created", isoNow()).kv("source", opt.sourceIdentity.empty() ? src.identity() : opt.sourceIdentity);
  j.key("files").beginArray();
  for (auto& r : rep.records) {
    j.beginObject().kv("findingId", r.findingId).kv("ok", r.ok).kv("path", r.outputPath).kv("size", r.size).kv("sha256", r.sha256)
        .kv("timestamp", r.timestamp).kv("validation", r.validation).kv("confidence", r.confidence).kv("renamedForCollision", r.renamedForCollision);
    if (!r.error.empty()) j.kv("error", r.error);
    j.key("unreadableRanges").beginArray();
    for (auto& g : r.gaps) j.beginObject().kv("offset", g.offset).kv("length", g.length).kv("error", toString(g.code)).endObject();
    j.endArray().endObject();
  }
  j.endArray().endObject();
  fs::path mp;
  bool rn;
  if (uniquePath(root, opt.manifestName, mp, rn)) {
    if (std::FILE* fp = std::fopen(mp.string().c_str(), "wbx")) {
      std::fwrite(j.str().data(), 1, j.str().size(), fp);
      std::fclose(fp);
      rep.manifestPath = mp.generic_string();
    }
  }
  rep.ok = true;
  return rep;
}

Preview previewFinding(IBlockSource& src, const Finding& f, std::size_t maxBytes) {
  Preview p;
  Finding head = f;                       // read only the first maxBytes through the extents
  std::uint64_t left = maxBytes;
  head.extents.clear();
  for (auto e : f.extents) {
    if (!left) break;
    e.length = std::min<std::uint64_t>(e.length, left);
    left -= e.length;
    head.extents.push_back(e);
  }
  Bytes d;
  std::vector<Gap> gaps;
  if (!readFinding(src, head, d, &gaps) || d.empty()) { p.kind = "binary"; p.summary = "no readable content"; return p; }
  p.partial = !gaps.empty() || f.completeness != Completeness::Complete;
  char line[128];
  std::size_t n = std::min<std::size_t>(d.size(), 256);
  for (std::size_t i = 0; i < n; i += 16) {
    std::snprintf(line, sizeof line, "%08zx  ", i);
    p.hexHead += line;
    for (std::size_t k = 0; k < 16 && i + k < n; ++k) { std::snprintf(line, sizeof line, "%02x ", d[i + k]); p.hexHead += line; }
    p.hexHead += '\n';
  }
  auto starts = [&](const char* s) { return d.size() >= std::strlen(s) && std::memcmp(d.data(), s, std::strlen(s)) == 0; };
  if (d.size() >= 3 && d[0] == 0xFF && d[1] == 0xD8) {
    p.kind = "image"; p.summary = "JPEG image";
    for (std::size_t i = 2; i + 9 < d.size();) {
      if (d[i] != 0xFF) break;
      std::uint8_t m = d[i + 1];
      if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { p.height = std::uint32_t(d[i + 5]) << 8 | d[i + 6]; p.width = std::uint32_t(d[i + 7]) << 8 | d[i + 8]; break; }
      if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
      i += 2 + (std::size_t(d[i + 2]) << 8 | d[i + 3]);
    }
    if (p.width) p.summary += " " + std::to_string(p.width) + "x" + std::to_string(p.height);
  } else if (d.size() >= 24 && starts("\x89PNG\r\n\x1a\n")) {
    p.kind = "image"; p.width = std::uint32_t(d[16]) << 24 | std::uint32_t(d[17]) << 16 | std::uint32_t(d[18]) << 8 | d[19];
    p.height = std::uint32_t(d[20]) << 24 | std::uint32_t(d[21]) << 16 | std::uint32_t(d[22]) << 8 | d[23];
    p.summary = "PNG image " + std::to_string(p.width) + "x" + std::to_string(p.height);
  } else if (starts("%PDF-")) { p.kind = "document"; p.summary = "PDF document (not rendered; preview is static)"; }
  else if (starts("PK\x03\x04")) { p.kind = "archive"; p.summary = f.fileType.empty() ? "ZIP archive" : f.fileType + " (ZIP container)"; }
  else if (d.size() >= 12 && std::memcmp(&d[4], "ftyp", 4) == 0) { p.kind = "video"; p.summary = "MP4 / ISO base media"; }
  else {
    std::size_t printable = 0;
    for (auto c : d) if (c == '\n' || c == '\r' || c == '\t' || (c >= 32 && c < 127) || c >= 128) ++printable;
    if (printable * 100 >= d.size() * 95) {
      p.kind = "text"; p.summary = "text-like content";
      for (std::size_t i = 0; i < std::min<std::size_t>(d.size(), 1024); ++i) {
        unsigned char c = d[i];
        if (c == '\n' || c == '\t' || (c >= 32 && c < 127) || c >= 128) p.textHead += static_cast<char>(c);   // control chars dropped
      }
    } else { p.kind = "binary"; p.summary = "binary data"; }
  }
  if (p.partial) p.summary += " [partial or unvalidated]";
  return p;     // content is only ever read and displayed as inert text - never executed or rendered by an engine
}

}  // namespace rx
