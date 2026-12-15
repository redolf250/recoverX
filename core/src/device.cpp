#include "recoverx/device.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#else
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fs.h>
#endif
#endif

namespace rx {

const char* toString(SourceKind k) noexcept {
  switch (k) { case SourceKind::PhysicalDevice: return "physical device"; case SourceKind::Volume: return "volume"; case SourceKind::ImageFile: return "disk image"; }
  return "?";
}

DeviceInfo describeImageFile(const std::string& path) {
  DeviceInfo d;
  d.kind = SourceKind::ImageFile; d.id = path;
  std::error_code ec;
  d.displayName = fsPath(path).filename().string();
  auto sz = std::filesystem::file_size(fsPath(path), ec);
  if (!ec) d.capacityBytes = sz;
  d.logicalSector = 512; d.transport = "File";
  d.notes.push_back("opened read-only");
  return d;
}

std::vector<std::string> sourceWarnings(const DeviceInfo& d) {
  std::vector<std::string> w;
  if (d.kind == SourceKind::ImageFile) return w;
  if (d.mounted)
    w.push_back("This " + std::string(toString(d.kind)) + " is mounted. Windows or Linux may write to it (indexing, journaling, caching) while you examine it, "
                "which can overwrite deleted data. Safer: create an image of it first, or use a hardware write blocker.");
  if (d.isSystemDisk)
    w.push_back("This is the disk the operating system is running from. Recovering to or from it risks overwriting the data you want back; "
                "stop using the computer and work from an image or another machine if the data is valuable.");
  w.push_back("RecoverX reads this source read-only, but software read-only access is not equivalent to a hardware write blocker.");
  return w;
}

#ifdef _WIN32
namespace {

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<std::size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
std::string trim(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
  std::size_t i = 0; while (i < s.size() && s[i] == ' ') ++i;
  return s.substr(i);
}
const char* busName(STORAGE_BUS_TYPE t) {
  switch (t) {
    case BusTypeUsb: return "USB"; case BusTypeSata: return "SATA"; case BusTypeAta: return "ATA"; case BusTypeNvme: return "NVMe";
    case BusTypeSd: return "SD"; case BusTypeMmc: return "MMC"; case BusTypeScsi: return "SCSI"; case BusTypeSas: return "SAS";
    case BusTypeVirtual: case BusTypeFileBackedVirtual: return "Virtual"; case BusTypeRAID: return "RAID"; case BusTypeiScsi: return "iSCSI";
    default: return "";
  }
}

ErrorCode mapWinError(DWORD e) {
  switch (e) {
    case ERROR_ACCESS_DENIED: case ERROR_PRIVILEGE_NOT_HELD: return ErrorCode::PermissionDenied;
    case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case ERROR_BUSY: return ErrorCode::Busy;
    case ERROR_SEM_TIMEOUT: case ERROR_TIMEOUT: return ErrorCode::Timeout;
    case ERROR_DEV_NOT_EXIST: case ERROR_DEVICE_NOT_CONNECTED: case ERROR_NO_SUCH_DEVICE: case ERROR_NOT_READY: case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: case ERROR_GEN_FAILURE: return ErrorCode::Disconnected;
    case ERROR_INVALID_PARAMETER: case ERROR_INVALID_NAME: return ErrorCode::Invalid;
    default: return ErrorCode::IoError;
  }
}

HANDLE openQuery(const std::wstring& path) {
  return CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

struct DiskProps { std::string vendor, model, serial, bus; bool removable = false; std::uint64_t size = 0; std::uint32_t logical = 0, physical = 0; DWORD number = ~0u; bool ok = false; };

DiskProps queryDisk(HANDLE h) {
  DiskProps p;
  STORAGE_PROPERTY_QUERY q{}; q.PropertyId = StorageDeviceProperty; q.QueryType = PropertyStandardQuery;
  alignas(8) char buf[2048]; DWORD ret = 0;
  if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &ret, nullptr)) {
    auto* d = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buf);
    auto str = [&](DWORD off) { return off && off < ret ? trim(std::string(buf + off)) : std::string(); };
    p.vendor = str(d->VendorIdOffset); p.model = str(d->ProductIdOffset); p.serial = str(d->SerialNumberOffset);
    p.bus = busName(d->BusType); p.removable = d->RemovableMedia != 0; p.ok = true;
  }
  STORAGE_PROPERTY_QUERY q2{}; q2.PropertyId = StorageAccessAlignmentProperty; q2.QueryType = PropertyStandardQuery;
  if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q2, sizeof q2, buf, sizeof buf, &ret, nullptr)) {
    auto* a = reinterpret_cast<STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR*>(buf);
    p.logical = a->BytesPerLogicalSector; p.physical = a->BytesPerPhysicalSector;
  }
  DISK_GEOMETRY_EX g{};
  if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &g, sizeof g, &ret, nullptr)) {
    p.size = static_cast<std::uint64_t>(g.DiskSize.QuadPart);
    if (!p.logical) p.logical = g.Geometry.BytesPerSector;
  }
  STORAGE_DEVICE_NUMBER n{};
  if (DeviceIoControl(h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &n, sizeof n, &ret, nullptr)) p.number = n.DeviceNumber;
  return p;
}

}  // namespace

std::vector<DeviceInfo> enumerateDevices() {
  std::vector<DeviceInfo> out;
  wchar_t sysDir[MAX_PATH] = {0};
  GetSystemDirectoryW(sysDir, MAX_PATH);
  wchar_t sysLetter = sysDir[0] ? static_cast<wchar_t>(towupper(sysDir[0])) : L'C';

  std::vector<std::pair<DWORD, std::vector<std::string>>> diskVolumes;     // disk number -> mount points
  std::vector<DeviceInfo> volumes;
  DWORD mask = GetLogicalDrives();
  for (int i = 0; i < 26; ++i) {
    if (!(mask & (1u << i))) continue;
    wchar_t letter = static_cast<wchar_t>(L'A' + i);
    std::wstring root = std::wstring(1, letter) + L":\\";
    UINT type = GetDriveTypeW(root.c_str());
    if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN || type == DRIVE_CDROM) continue;
    DeviceInfo v; v.kind = SourceKind::Volume; v.id = "\\\\.\\" + narrow(std::wstring(1, letter)) + ":";
    v.mountPoints.push_back(narrow(root)); v.mounted = true;
    v.removable = type == DRIVE_REMOVABLE; v.isSystemDisk = letter == sysLetter;
    if (type == DRIVE_REMOTE) { v.transport = "Network"; v.notes.push_back("network drive: raw access not supported"); }
    wchar_t label[MAX_PATH] = {0}, fsn[MAX_PATH] = {0}; DWORD sn = 0, maxc = 0, flags = 0;
    if (GetVolumeInformationW(root.c_str(), label, MAX_PATH, &sn, &maxc, &flags, fsn, MAX_PATH)) { v.displayName = narrow(label); v.filesystem = narrow(fsn); }
    if (v.displayName.empty()) v.displayName = "Local Disk";
    v.displayName += " (" + narrow(std::wstring(1, letter)) + ":)";
    ULARGE_INTEGER total{}, freeb{}, tfree{};
    if (GetDiskFreeSpaceExW(root.c_str(), &freeb, &total, &tfree)) v.capacityBytes = total.QuadPart;
    if (HANDLE h = openQuery(widen(v.id)); h != INVALID_HANDLE_VALUE) {
      auto p = queryDisk(h);
      if (p.logical) v.logicalSector = p.logical;
      if (p.physical) v.physicalSector = p.physical;
      if (v.transport.empty()) v.transport = p.bus;
      if (p.number != ~0u) {
        bool found = false;
        for (auto& dv : diskVolumes) if (dv.first == p.number) { dv.second.push_back(v.mountPoints[0]); found = true; }
        if (!found) diskVolumes.push_back({p.number, {v.mountPoints[0]}});
        if (v.isSystemDisk) v.notes.push_back("disk " + std::to_string(p.number));
      }
      CloseHandle(h);
    }
    volumes.push_back(std::move(v));
  }

  DWORD sysDisk = ~0u;
  for (auto& v : volumes) if (v.isSystemDisk) { if (HANDLE h = openQuery(widen(v.id)); h != INVALID_HANDLE_VALUE) { sysDisk = queryDisk(h).number; CloseHandle(h); } }

  for (int n = 0; n < 32; ++n) {
    std::string id = "\\\\.\\PhysicalDrive" + std::to_string(n);
    HANDLE h = openQuery(widen(id));
    if (h == INVALID_HANDLE_VALUE) continue;
    auto p = queryDisk(h);
    CloseHandle(h);
    DeviceInfo d; d.kind = SourceKind::PhysicalDevice; d.id = id;
    d.vendor = p.vendor; d.model = p.model; d.serial = p.serial; d.transport = p.bus; d.removable = p.removable;
    d.displayName = trim((p.vendor.empty() ? "" : p.vendor + " ") + p.model);
    if (d.displayName.empty()) d.displayName = "Disk " + std::to_string(n);
    d.capacityBytes = p.size; d.logicalSector = p.logical; d.physicalSector = p.physical;
    for (auto& dv : diskVolumes) if (dv.first == static_cast<DWORD>(n)) { d.mountPoints = dv.second; d.mounted = true; }
    d.isSystemDisk = static_cast<DWORD>(n) == sysDisk;
    out.push_back(std::move(d));
  }
  for (auto& v : volumes) out.push_back(std::move(v));
  return out;
}

namespace {

class RawSource final : public IBlockSource {
 public:
  RawSource(HANDLE h, std::uint64_t size, std::uint32_t sector, std::string id) : h_(h), size_(size), sector_(sector ? sector : 512), id_(std::move(id)) {}
  ~RawSource() override { if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_); }
  std::uint64_t size() const override { return size_; }
  std::uint32_t sectorSize() const override { return sector_; }
  std::string identity() const override { return id_; }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override {
    if (!rangeWithin(offset, out.size(), size_)) return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
    if (out.empty()) return {0, ErrorCode::Ok};
    // raw devices require sector-aligned offset and length
    std::uint64_t aEnd = ((offset + out.size() + sector_ - 1) / sector_) * sector_;
    if (aEnd > size_ + sector_ - 1) aEnd = size_;
    std::size_t chunkMax = 1u << 20;
    std::size_t done = 0;
    Bytes tmp;
    while (done < out.size()) {
      std::uint64_t cur = offset + done;
      std::uint64_t s = cur - cur % sector_;
      std::uint64_t e = std::min<std::uint64_t>(aEnd, s + chunkMax);
      if (e <= s) break;
      tmp.resize(static_cast<std::size_t>(e - s));
      LARGE_INTEGER li; li.QuadPart = static_cast<LONGLONG>(s);
      if (!SetFilePointerEx(h_, li, nullptr, FILE_BEGIN)) return {done, mapWinError(GetLastError())};
      DWORD got = 0;
      BOOL ok = ReadFile(h_, tmp.data(), static_cast<DWORD>(tmp.size()), &got, nullptr);
      DWORD err = ok ? 0 : GetLastError();
      // deliver whatever valid bytes we got, even on error (short read semantics)
      std::uint64_t validEnd = s + got;
      if (validEnd > cur) {
        std::size_t take = static_cast<std::size_t>(std::min<std::uint64_t>(validEnd - cur, out.size() - done));
        std::memcpy(out.data() + done, tmp.data() + (cur - s), take);
        done += take;
      }
      if (!ok) return {done, mapWinError(err)};
      if (got < tmp.size() && validEnd <= cur) return {done, ErrorCode::ShortRead};
      if (got < tmp.size()) { if (done < out.size()) return {done, ErrorCode::ShortRead}; }
    }
    return {done, done == out.size() ? ErrorCode::Ok : ErrorCode::ShortRead};
  }

 private:
  HANDLE h_;
  std::uint64_t size_;
  std::uint32_t sector_;
  std::string id_;
};

}  // namespace

SourcePtr openRawSource(const std::string& path, ErrorCode* code, std::string* why) {
  auto fail = [&](ErrorCode c, std::string m) -> SourcePtr { if (code) *code = c; if (why) *why = std::move(m); return nullptr; };
  bool isDevice = path.rfind("\\\\.\\", 0) == 0;
  // GENERIC_READ only: no write access is ever requested.
  HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD e = GetLastError();
    auto c = mapWinError(e);
    std::string m = c == ErrorCode::PermissionDenied ? "Access denied. Reading a raw disk needs administrator rights: restart RecoverX as administrator, or open a disk image instead."
                  : c == ErrorCode::Busy ? "The device is in use by another program."
                  : c == ErrorCode::Disconnected ? "The device was not found or has been disconnected."
                  : "Cannot open the source (Windows error " + std::to_string(e) + ").";
    return fail(c, m);
  }
  std::uint64_t size = 0; std::uint32_t sector = 512;
  if (isDevice) {
    GET_LENGTH_INFORMATION li{}; DWORD ret = 0;
    if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &li, sizeof li, &ret, nullptr)) size = static_cast<std::uint64_t>(li.Length.QuadPart);
    auto p = queryDisk(h);
    if (p.logical) sector = p.logical;
    if (!size) size = p.size;
    if (!size) { CloseHandle(h); return fail(ErrorCode::IoError, "Cannot determine the size of the device."); }
  } else {
    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(h, &fsz)) { auto e = GetLastError(); CloseHandle(h); return fail(mapWinError(e), "Cannot determine the file size."); }
    size = static_cast<std::uint64_t>(fsz.QuadPart);
  }
  if (code) *code = ErrorCode::Ok;
  return std::make_shared<RawSource>(h, size, sector, path);
}

#else   // ---------------- Linux/POSIX (written to spec; NOT tested in the Windows build environment) ----------------

namespace {
std::string readSys(const std::string& p) { std::ifstream f(p); std::string s; std::getline(f, s); while (!s.empty() && (s.back() == ' ' || s.back() == '\n')) s.pop_back(); return s; }
std::uint64_t readSysNum(const std::string& p) { auto s = readSys(p); return s.empty() ? 0 : std::strtoull(s.c_str(), nullptr, 10); }
ErrorCode mapErrno(int e) {
  switch (e) { case EACCES: case EPERM: return ErrorCode::PermissionDenied; case EBUSY: return ErrorCode::Busy; case ENODEV: case ENXIO: case ENOENT: return ErrorCode::Disconnected;
    case ETIMEDOUT: return ErrorCode::Timeout; case EINVAL: return ErrorCode::Invalid; default: return ErrorCode::IoError; }
}
class PosixSource final : public IBlockSource {
 public:
  PosixSource(int fd, std::uint64_t size, std::uint32_t sector, std::string id) : fd_(fd), size_(size), sector_(sector ? sector : 512), id_(std::move(id)) {}
  ~PosixSource() override { if (fd_ >= 0) ::close(fd_); }
  std::uint64_t size() const override { return size_; }
  std::uint32_t sectorSize() const override { return sector_; }
  std::string identity() const override { return id_; }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override {
    if (!rangeWithin(offset, out.size(), size_)) return {0, checkedAdd(offset, out.size()) ? ErrorCode::OutOfBounds : ErrorCode::Overflow};
    std::size_t done = 0;
    while (done < out.size()) {
      ssize_t n = ::pread(fd_, out.data() + done, out.size() - done, static_cast<off_t>(offset + done));
      if (n < 0) return {done, mapErrno(errno)};
      if (n == 0) return {done, ErrorCode::ShortRead};
      done += static_cast<std::size_t>(n);
    }
    return {done, ErrorCode::Ok};
  }
 private:
  int fd_; std::uint64_t size_; std::uint32_t sector_; std::string id_;
};
}  // namespace

std::vector<DeviceInfo> enumerateDevices() {
  std::vector<DeviceInfo> out;
  std::error_code ec;
  std::vector<std::string> mounts;
  { std::ifstream m("/proc/mounts"); std::string dev, mp; while (m >> dev >> mp) { std::string rest; std::getline(m, rest); mounts.push_back(dev + " " + mp); } }
  for (auto& e : std::filesystem::directory_iterator("/sys/block", ec)) {
    std::string name = e.path().filename().string();
    if (name.rfind("loop", 0) == 0 || name.rfind("ram", 0) == 0) continue;
    DeviceInfo d; d.kind = SourceKind::PhysicalDevice; d.id = "/dev/" + name;
    std::string sys = e.path().string();
    d.capacityBytes = readSysNum(sys + "/size") * 512;
    d.logicalSector = static_cast<std::uint32_t>(readSysNum(sys + "/queue/logical_block_size"));
    d.physicalSector = static_cast<std::uint32_t>(readSysNum(sys + "/queue/physical_block_size"));
    d.removable = readSysNum(sys + "/removable") != 0;
    d.model = readSys(sys + "/device/model"); d.vendor = readSys(sys + "/device/vendor");
    d.displayName = (d.vendor.empty() ? "" : d.vendor + " ") + (d.model.empty() ? name : d.model);
    d.transport = name.rfind("nvme", 0) == 0 ? "NVMe" : (name.rfind("mmcblk", 0) == 0 ? "SD" : "");
    for (auto& m : mounts) if (m.rfind(d.id, 0) == 0) { d.mounted = true; d.mountPoints.push_back(m.substr(m.find(' ') + 1)); }
    out.push_back(std::move(d));
  }
  return out;
}

SourcePtr openRawSource(const std::string& path, ErrorCode* code, std::string* why) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);   // O_RDONLY only: no write access requested
  if (fd < 0) {
    auto c = mapErrno(errno);
    if (code) *code = c;
    if (why) *why = c == ErrorCode::PermissionDenied ? "Permission denied. Raw disk access needs root (or membership of the 'disk' group); run with sudo or open a disk image instead." : "Cannot open the source.";
    return nullptr;
  }
  std::uint64_t size = 0; int ss = 512;
#ifdef BLKGETSIZE64
  ::ioctl(fd, BLKGETSIZE64, &size);
  ::ioctl(fd, BLKSSZGET, &ss);
#endif
  if (!size) { off_t e = ::lseek(fd, 0, SEEK_END); if (e > 0) size = static_cast<std::uint64_t>(e); }
  if (code) *code = ErrorCode::Ok;
  return std::make_shared<PosixSource>(fd, size, static_cast<std::uint32_t>(ss), path);
}

#endif

}  // namespace rx
