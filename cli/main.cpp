// rxcli - headless front end to the RecoverX engine (used for end-to-end tests).
#include "recoverx/acquisition.hpp"
#include "recoverx/sha256.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>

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
      "  verify --image <file> --sha256 <hex>\n");
  return 2;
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
  if (cmd == "verify") {
    std::string act;
    bool ok = verifyImage(str(a, "image"), str(a, "sha256"), &act);
    std::printf("%s (actual %s)\n", ok ? "MATCH" : "MISMATCH", act.c_str());
    return ok ? 0 : 1;
  }
  return usage();
}
