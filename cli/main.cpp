// rxcli - headless front end to the RecoverX engine (used for end-to-end tests).
#include "recoverx/acquisition.hpp"
#include "recoverx/crypto_volume.hpp"
#include "recoverx/device.hpp"
#include "recoverx/exporter.hpp"
#include "recoverx/scan.hpp"
#include "recoverx/sha256.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <set>

using namespace rx;

namespace {
using Args = std::map<std::string, std::string>;

Args parse(int argc, char** argv, int from) {
  Args a;
  for (int i = from; i < argc; ++i) {
    std::string k = argv[i];
    if (k.rfind("--", 0) != 0) { a["_"] = k; continue; }
    k = k.substr(2);
    if (i + 1 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) a[k] = argv[++i];
    else a[k] = "1";
  }
  return a;
}
std::uint64_t num(const Args& a, const char* k, std::uint64_t d) {
  auto it = a.find(k);
  return it == a.end() ? d : std::strtoull(it->second.c_str(), nullptr, 0);
}
std::string str(const Args& a, const char* k, const std::string& d = {}) {
  auto it = a.find(k);
  return it == a.end() ? d : it->second;
}

int usage() {
  std::puts(
      "rxcli <command> [options]\n"
      "  hash <file>\n"
      "  info --source <file>\n"
      "  acquire --source <file> --out <image> [--map <file>] [--begin N] [--end N] [--block N]\n"
      "          [--retries N] [--no-healthy-first] [--max-consecutive N] [--fresh]\n"
      "  verify --image <file> --sha256 <hex>\n"
      "  parts --image <file> [--lost]\n"
      "  scan --image <file> [--no-carve] [--no-fs] [--lost] [--types jpeg,png] [--dups]\n"
      "  recover --image <file> --dest <dir> [--ids 1,2,3 | --all] [same scan options]\n"
      "  signatures\n"
      "  devices\n"
      "  encryption --source <file>                     (detect LUKS1/LUKS2/BitLocker/possible container; no password needed)\n"
      "  unlock --source <file> --password <pw|-> --out <image>   (LUKS1 aes-xts-plain64 only; '-' reads the password from stdin)\n");
  return 2;
}

std::string human(std::uint64_t n) {
  char b[32];
  if (n >= (1ull << 30)) std::snprintf(b, sizeof b, "%.1f GiB", double(n) / (1ull << 30));
  else if (n >= (1ull << 20)) std::snprintf(b, sizeof b, "%.1f MiB", double(n) / (1ull << 20));
  else if (n >= 1024) std::snprintf(b, sizeof b, "%.1f KiB", double(n) / 1024);
  else std::snprintf(b, sizeof b, "%llu B", (unsigned long long)n);
  return b;
}

SourcePtr openImage(const Args& a) {
  std::string err;
  auto s = FileSource::open(str(a, "image"), &err);
  if (!s) std::fprintf(stderr, "error: %s\n", err.c_str());
  return s;
}

int cmdParts(const Args& a) {
  auto src = openImage(a);
  if (!src) return 1;
  auto scan = scanPartitionTable(*src);
  annotateFilesystems(src, scan);
  std::printf("scheme: %s%s\n", toString(scan.scheme), scan.protectiveMbr ? " (protective MBR)" : "");
  for (auto& p : scan.partitions) {
    std::printf("#%d %-9s start=%llu len=%s type=%s fs=%s status=%s conf=%s\n", p.index, p.status.c_str(), (unsigned long long)p.startByte,
                human(p.lengthByte).c_str(), p.typeName.empty() ? p.typeId.c_str() : p.typeName.c_str(), toString(p.fs), p.status.c_str(), toString(p.confidence));
    for (auto& w : p.warnings) std::printf("  note: %s\n", w.c_str());
  }
  for (auto& w : scan.warnings) std::printf("warning: %s\n", w.c_str());
  if (a.count("lost")) {
    LostScanOptions o; o.stepBytes = 512;
    for (auto& p : scanLostPartitions(src, scan, o))
      std::printf("candidate: start=%llu len=%s fs=%s conf=%s (%zu evidence items)\n", (unsigned long long)p.startByte, human(p.lengthByte).c_str(), toString(p.fs), toString(p.confidence), p.evidence.size());
  }
  return 0;
}

ScanResult runScan(SourcePtr src, const Args& a) {
  ScanOptions o;
  o.carving = !a.count("no-carve"); o.filesystems = !a.count("no-fs"); o.lostPartitions = a.count("lost") > 0; o.markDuplicateFiles = a.count("dups") > 0;
  if (o.lostPartitions) o.lost.stepBytes = 512;
  std::string t = str(a, "types");
  for (std::size_t i = 0; i < t.size();) { auto c = t.find(',', i); o.carve.types.insert(t.substr(i, c == std::string::npos ? c : c - i)); if (c == std::string::npos) break; i = c + 1; }
  return scanSource(src, o);
}

void printFindings(const ScanResult& r) {
  for (auto& f : r.findings)
    std::printf("[%llu] %-8s %-8s %-11s conf=%-7s %10s @%llu  %s%s%s\n", (unsigned long long)f.id, toString(f.method), toString(f.state), toString(f.completeness),
                toString(f.confidence), human(f.size).c_str(), (unsigned long long)f.sourceOffset, fullPath(f).c_str(), f.nameIsOriginal ? "" : "  (name inferred)",
                f.containedIn ? "  (nested)" : (f.duplicateOf ? "  (duplicate)" : ""));
  std::printf("%zu finding(s)\n", r.findings.size());
  for (auto& w : r.warnings) std::printf("warning: %s\n", w.c_str());
  if (!r.skipped.empty()) std::printf("note: %zu unreadable/missing range(s) were not scanned\n", r.skipped.size());
}

int cmdScan(const Args& a) {
  auto src = openImage(a);
  if (!src) return 1;
  printFindings(runScan(src, a));
  return 0;
}

int cmdRecover(const Args& a) {
  auto src = openImage(a);
  if (!src) return 1;
  auto r = runScan(src, a);
  std::set<std::uint64_t> sel;
  if (a.count("all")) for (auto& f : r.findings) sel.insert(f.id);
  else { std::string ids = str(a, "ids"); for (std::size_t i = 0; i < ids.size();) { auto c = ids.find(',', i); sel.insert(std::strtoull(ids.substr(i, c == std::string::npos ? c : c - i).c_str(), nullptr, 10)); if (c == std::string::npos) break; i = c + 1; } }
  if (sel.empty()) { std::fprintf(stderr, "nothing selected: use --all or --ids\n"); return 2; }
  ExportOptions eo; eo.destDir = str(a, "dest"); eo.sourceIdentity = src->identity();
  auto er = exportFindings(*src, r.findings, sel, eo);
  if (!er.ok) { std::fprintf(stderr, "export refused: %s\n", er.error.c_str()); return 1; }
  for (auto& w : er.warnings) std::printf("warning: %s\n", w.c_str());
  for (auto& rec : er.records) std::printf("%s [%llu] %s (%s, %s)%s\n", rec.ok ? "ok  " : "FAIL", (unsigned long long)rec.findingId, rec.ok ? rec.outputPath.c_str() : rec.error.c_str(), rec.validation.c_str(), rec.sha256.substr(0, 12).c_str(), rec.gaps.empty() ? "" : "  !unreadable ranges");
  std::printf("manifest: %s\n", er.manifestPath.c_str());
  return 0;
}

int cmdAcquire(const Args& a) {
  std::string err;
  auto src = FileSource::open(str(a, "source"), &err);
  if (!src) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 1; }
  AcquireOptions o;
  o.source = src;
  o.imagePath = str(a, "out");
  o.mapPath = str(a, "map");
  o.rangeBegin = num(a, "begin", 0);
  o.rangeEnd = num(a, "end", 0);
  o.blockSize = static_cast<std::uint32_t>(num(a, "block", 1u << 20));
  o.retry.maxRetries = static_cast<std::uint32_t>(num(a, "retries", 2));
  o.healthyFirst = !a.count("no-healthy-first");
  o.maxConsecutiveFailures = static_cast<std::uint32_t>(num(a, "max-consecutive", 0));
  o.resume = !a.count("fresh");
  auto r = acquire(o);
  std::printf("status: %s\n", toString(r.status));
  if (!r.error.empty()) std::printf("error: %s\n", r.error.c_str());
  std::printf("acquired: %llu  unreadable: %llu  pending: %llu  coverage: %.4f\n",
              (unsigned long long)r.bytesAcquired, (unsigned long long)r.bytesUnreadable,
              (unsigned long long)r.bytesPending, r.coverage());
  if (!r.imageSha256.empty()) std::printf("image sha256: %s\n", r.imageSha256.c_str());
  for (auto& w : r.warnings) std::printf("warning: %s\n", w.c_str());
  return r.status == AcqStatus::Complete ? 0 : (r.status == AcqStatus::Failed ? 1 : 3);
}

int cmdEncryption(const Args& a) {
  std::string e;
  auto s = FileSource::open(str(a, "source"), &e);
  if (!s) { std::fprintf(stderr, "error: %s\n", e.c_str()); return 1; }
  auto info = identifyEncryption(*s);
  std::printf("type: %s\nconfidence: %s\n", toString(info.type), toString(info.confidence));
  if (!info.cipher.empty()) std::printf("cipher: %s\n", info.cipher.c_str());
  if (!info.uuid.empty()) std::printf("uuid: %s\n", info.uuid.c_str());
  for (auto& x : info.evidence) std::printf("evidence: %s\n", x.c_str());
  for (auto& x : info.notes) std::printf("note: %s\n", x.c_str());
  return info.type == EncryptionType::None ? 1 : 0;
}

// Unlocks a LUKS1 container with a user-supplied passphrase and writes the decrypted payload to a
// new file (FR-ENC-001/002: never bypasses encryption; the password is never logged or echoed back).
int cmdUnlock(const Args& a) {
  std::string e;
  auto s = FileSource::open(str(a, "source"), &e);
  if (!s) { std::fprintf(stderr, "error: %s\n", e.c_str()); return 1; }
  std::string pw = str(a, "password");
  if (pw == "-") {
    if (!std::getline(std::cin, pw) || pw.empty()) { std::fprintf(stderr, "error: no password read from stdin\n"); return 1; }
  }
  if (pw.empty()) { std::fprintf(stderr, "error: --password is required\n"); return 2; }
  auto r = unlockLuks1(s, pw);
  if (!r.ok) { std::fprintf(stderr, "error: %s\n", r.error.c_str()); return 1; }
  std::printf("unlocked with key slot %u, cipher %s\n", r.keyslotUsed, r.cipher.c_str());
  auto out = str(a, "out");
  if (out.empty()) { std::printf("plaintext size: %llu bytes (no --out given; nothing written)\n", (unsigned long long)r.plaintext->size()); return 0; }
  std::FILE* f = std::fopen(out.c_str(), "wbx");   // never overwrite an existing file
  if (!f) { std::fprintf(stderr, "error: cannot create '%s' (it may already exist)\n", out.c_str()); return 1; }
  Bytes buf(1u << 20);
  std::uint64_t pos = 0, total = r.plaintext->size();
  bool ok = true;
  while (pos < total && ok) {
    std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), total - pos));
    auto rr = readFully(*r.plaintext, pos, MutByteSpan(buf.data(), n));
    if (!rr.ok() && rr.bytes < n) { std::fprintf(stderr, "error: read failed at offset %llu\n", (unsigned long long)pos); ok = false; break; }
    if (std::fwrite(buf.data(), 1, n, f) != n) { std::fprintf(stderr, "error: write failed (destination full?)\n"); ok = false; break; }
    pos += n;
  }
  std::fclose(f);
  if (!ok) { std::remove(out.c_str()); return 1; }
  std::printf("wrote %llu bytes to %s\n", (unsigned long long)total, out.c_str());
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  std::string cmd = argv[1];
  auto a = parse(argc, argv, 2);
  if (cmd == "hash") {
    std::string e;
    auto h = hashFile(str(a, "_"), &e);
    if (h.empty()) { std::fprintf(stderr, "error: %s\n", e.c_str()); return 1; }
    std::printf("%s  %s\n", h.c_str(), str(a, "_").c_str());
    return 0;
  }
  if (cmd == "info") {
    std::string e;
    auto s = FileSource::open(str(a, "source"), &e);
    if (!s) { std::fprintf(stderr, "error: %s\n", e.c_str()); return 1; }
    std::printf("identity: %s\nsize: %llu\nsector: %u\nread-only: %s\n", s->identity().c_str(),
                (unsigned long long)s->size(), s->sectorSize(), s->readOnly() ? "yes" : "no");
    return 0;
  }
  if (cmd == "acquire") return cmdAcquire(a);
  if (cmd == "parts") return cmdParts(a);
  if (cmd == "scan") return cmdScan(a);
  if (cmd == "recover") return cmdRecover(a);
  if (cmd == "devices") {
    for (auto& d : enumerateDevices()) {
      std::printf("%-26s %-15s %-34s %10s  sector=%u  %s%s%s\n", d.id.c_str(), toString(d.kind), d.displayName.c_str(), human(d.capacityBytes).c_str(),
                  d.logicalSector, d.transport.empty() ? "-" : d.transport.c_str(), d.mounted ? "  [mounted]" : "", d.isSystemDisk ? "  [system]" : "");
    }
    return 0;
  }
  if (cmd == "signatures") { for (auto& s : builtinSignatures()) std::printf("%-6s %-5s %s\n", s.type.c_str(), s.extension.c_str(), s.description.c_str()); return 0; }
  if (cmd == "encryption") return cmdEncryption(a);
  if (cmd == "unlock") return cmdUnlock(a);
  if (cmd == "verify") {
    std::string act;
    bool ok = verifyImage(str(a, "image"), str(a, "sha256"), &act);
    std::printf("%s (actual %s)\n", ok ? "MATCH" : "MISMATCH", act.c_str());
    return ok ? 0 : 1;
  }
  return usage();
}
