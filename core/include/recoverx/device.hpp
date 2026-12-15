#pragma once
// Device discovery (FR-DEV-001..007) and a strictly read-only raw device adapter.
#include "recoverx/block_source.hpp"

namespace rx {

enum class SourceKind : std::uint8_t { PhysicalDevice, Volume, ImageFile };
const char* toString(SourceKind k) noexcept;

struct DeviceInfo {
  SourceKind kind = SourceKind::PhysicalDevice;
  std::string id;               // OS path to open: \\.\PhysicalDrive1, \\.\E:, /dev/sdb, or a file path
  std::string displayName;      // model / label
  std::string vendor, model, serial;
  std::uint64_t capacityBytes = 0;     // 0 = unavailable
  std::uint32_t logicalSector = 0;     // 0 = unavailable
  std::uint32_t physicalSector = 0;
  std::string transport;               // "USB", "SATA", "NVMe", "SD", "Virtual", "" (unavailable)
  std::string filesystem;              // for volumes, as reported by the OS
  std::vector<std::string> mountPoints;
  bool removable = false;
  bool mounted = false;                // OS may write to it while we read (FR-DEV-005)
  bool isSystemDisk = false;           // contains the running OS volume
  std::vector<std::string> notes;
};

// Enumerates accessible physical devices and logical volumes. Never reads sector data.
std::vector<DeviceInfo> enumerateDevices();

// Describes an image file as a source (FR-DEV-003/004).
DeviceInfo describeImageFile(const std::string& path);

// Plain-language warnings for a source about to be examined (FR-DEV-005, NFR-USE-002).
std::vector<std::string> sourceWarnings(const DeviceInfo& d);

// Opens a device/volume/file read-only with correct sector-aligned I/O. On failure returns nullptr
// and sets *code (PermissionDenied, Busy, Disconnected, Invalid ...) and a human explanation.
SourcePtr openRawSource(const std::string& path, ErrorCode* code = nullptr, std::string* explanation = nullptr);

}  // namespace rx
