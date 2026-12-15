// Generates a synthetic LUKS1 container with a plaintext FAT32 volume inside, for CLI/manual testing.
// Not part of the fixture corpus for any automated test; used for exercising `rxcli encryption`/`unlock`.
// usage: rx_make_luks <out.img> <password>
#include "carve_fixtures.hpp"
#include "fat_builder.hpp"
#include "luks_builder.hpp"
#include <cstdio>
#include <fstream>

using namespace rxt;

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: rx_make_luks <out.img> <password>\n"); return 2; }
  Fat32Builder b;
  b.addFile(2, "SECRET", "TXT", rxt::pattern(2000, 42), "Secret plans.txt");
  auto img = buildLuks1(argv[2], b.img);
  std::ofstream f(argv[1], std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(img.data()), std::streamsize(img.size()));
  std::printf("wrote %s (%zu bytes)\n", argv[1], img.size());
  return f ? 0 : 1;
}
