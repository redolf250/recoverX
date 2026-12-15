#pragma once
#include "recoverx/acquisition.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

namespace rxt {

inline std::filesystem::path tmpDir() {
  static auto p = [] {
    auto d = std::filesystem::temp_directory_path() / ("rxtests-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(d);
    return d;
  }();
  return p;
}
inline std::string tmpPath(const std::string& name) { return (tmpDir() / name).generic_string(); }

inline rx::Bytes pattern(std::size_t n, std::uint32_t seed = 1) {
  rx::Bytes b(n);
  std::uint32_t x = seed * 2654435761u + 1;
  for (auto& v : b) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = static_cast<std::uint8_t>(x); }
  return b;
}
inline void writeFile(const std::string& path, const rx::Bytes& d) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
}
inline rx::Bytes readFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return rx::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

}  // namespace rxt
