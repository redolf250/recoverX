// Generates a synthetic demo disk image (MBR + FAT32 with deleted files + carvable files in free space).
// Used for UI verification and demos; contains no real data.   usage: rx_make_demo <out.img>
#include "carve_fixtures.hpp"
#include "fat_builder.hpp"
#include <cstdio>
#include <fstream>

using namespace rxt;

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: rx_make_demo <out.img>\n"); return 2; }
  Fat32Builder b;
  FileRef d1, d2;
  auto docs = b.mkdir(2, "DOCS", &d1, "Documents");
  auto pics = b.mkdir(2, "PICS", &d2, "Holiday Pictures");
  b.addFile(docs, "BUDGET~1", "XLS", pattern(9000, 1), "Budget 2026.xls");
  auto r1 = b.addFile(docs, "REPORT~1", "DOC", pattern(14000, 2), "Quarterly Report.doc");
  auto r2 = b.addFile(docs, "NOTES", "TXT", pattern(1200, 3));
  auto r3 = b.addFile(pics, "BEACH~1", "JPG", makeJpeg(11000, 800, 600, 4), "Beach day.jpg");
  b.addFile(pics, "SUNSET", "JPG", makeJpeg(7000, 640, 480, 5));
  auto r4 = b.addFile(pics, "FAMILY~1", "PNG", makePng(300, 200, 6000, 6), "Family photo.png");
  b.remove(r1); b.remove(r2); b.remove(r3); b.remove(r4);
  b.overwriteCluster(r2.chain[0], 0xAB);                         // one deleted file partly overwritten

  const std::uint64_t part = 2048ull * 512;
  std::vector<Placed> carved = {
      {0, makeJpeg(30000, 1024, 768, 11)}, {0, makePng(120, 90, 20000, 12)}, {0, makePdf(40000, 13)},
      {0, makeDocx(14)}, {0, makeMp4(90000, 15)}, {0, makeJpeg(5000, 320, 240, 16)}};
  Bytes img = entropyNoFF(part + b.img.size() + 4 * 1024 * 1024, 77);
  for (auto& v : img) if (v == 'P' || v == '%' || v == 0x89 || v == 'f') v = 'z';
  std::fill(img.begin(), img.begin() + std::ptrdiff_t(part), 0);
  writeMbr(img, {{0x0C, 2048, std::uint32_t(b.img.size() / 512), true}});
  std::copy(b.img.begin(), b.img.end(), img.begin() + std::ptrdiff_t(part));
  std::size_t off = part + b.img.size() + 4096;
  for (auto& c : carved) {
    std::copy(c.data.begin(), c.data.end(), img.begin() + std::ptrdiff_t(off));
    off += (c.data.size() / 512 + 3) * 512;
  }
  // one file cut short by overwrite
  auto trunc = makeJpeg(25000, 800, 600, 21);
  std::copy(trunc.begin(), trunc.begin() + 15000, img.begin() + std::ptrdiff_t(off));

  std::ofstream f(argv[1], std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(img.data()), std::streamsize(img.size()));
  std::printf("wrote %s (%zu bytes)\n", argv[1], img.size());
  return f ? 0 : 1;
}
