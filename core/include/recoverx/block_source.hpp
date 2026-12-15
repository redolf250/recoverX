#pragma once
// Storage abstraction (SRS 4.1/4.3). NOTE: there is intentionally NO write method on
// IBlockSource - a write path to a source does not exist in the API (SRS 9.1).
#include "recoverx/common.hpp"
#include <memory>
#include <vector>

namespace rx {

struct ReadResult {
  std::size_t bytes = 0;            // contiguous valid bytes delivered from `offset`
  ErrorCode code = ErrorCode::Ok;   // Ok iff bytes == requested length
  bool ok() const noexcept { return code == ErrorCode::Ok; }
};

class IBlockSource {
 public:
  virtual ~IBlockSource() = default;
  virtual std::uint64_t size() const = 0;
  virtual std::uint32_t sectorSize() const { return 512; }
  // Reads up to out.size() bytes at `offset`. Never zero-fills unavailable bytes: on failure
  // returns the valid prefix length and an error code.
  virtual ReadResult read(std::uint64_t offset, MutByteSpan out) = 0;
  // Stable identity string (canonical path / device id), used for source!=target checks.
  virtual std::string identity() const = 0;
  virtual bool readOnly() const noexcept { return true; }
};

using SourcePtr = std::shared_ptr<IBlockSource>;

// Opens a file (disk image) strictly read-only.
class FileSource final : public IBlockSource {
 public:
  static SourcePtr open(const std::string& path, std::string* err = nullptr,
                        std::uint32_t sectorSize = 512);
  ~FileSource() override;
  std::uint64_t size() const override { return size_; }
  std::uint32_t sectorSize() const override { return sector_; }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override;
  std::string identity() const override { return identity_; }

 private:
  FileSource() = default;
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::uint64_t size_ = 0;
  std::uint32_t sector_ = 512;
  std::string identity_;
};

// In-memory source (tests, small fixtures).
class MemorySource final : public IBlockSource {
 public:
  explicit MemorySource(Bytes data, std::uint32_t sector = 512, std::string id = "memory")
      : data_(std::move(data)), sector_(sector), id_(std::move(id)) {}
  std::uint64_t size() const override { return data_.size(); }
  std::uint32_t sectorSize() const override { return sector_; }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override;
  std::string identity() const override { return id_; }
  const Bytes& data() const { return data_; }

 private:
  Bytes data_;
  std::uint32_t sector_;
  std::string id_;
};

// A bounded, read-only window over another source; reads cannot escape the window (FR-PAR-004).
class BoundedRegion final : public IBlockSource {
 public:
  // Returns nullptr if [offset, offset+length) is not within the parent.
  static SourcePtr make(SourcePtr parent, std::uint64_t offset, std::uint64_t length);
  std::uint64_t size() const override { return length_; }
  std::uint32_t sectorSize() const override { return parent_->sectorSize(); }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override;
  std::string identity() const override;
  std::uint64_t parentOffset() const { return offset_; }

 private:
  BoundedRegion(SourcePtr p, std::uint64_t o, std::uint64_t l) : parent_(std::move(p)), offset_(o), length_(l) {}
  SourcePtr parent_;
  std::uint64_t offset_, length_;
};

// Test double that injects read faults at exact byte ranges (FR-ACQ fault injection).
class FaultInjectingSource final : public IBlockSource {
 public:
  struct Fault {
    std::uint64_t begin = 0, end = 0;  // [begin,end)
    ErrorCode code = ErrorCode::IoError;
    // number of times the fault triggers before the range becomes readable (transient errors);
    // 0 = permanent.
    std::uint32_t transientCount = 0;
    std::uint32_t triggered = 0;  // mutable bookkeeping
  };
  explicit FaultInjectingSource(SourcePtr inner) : inner_(std::move(inner)) {}
  void addFault(Fault f) { faults_.push_back(f); }
  // Cap every read to at most `n` bytes (simulates short reads). 0 = no cap.
  void setMaxReadBytes(std::size_t n) { maxRead_ = n; }
  std::uint64_t size() const override { return inner_->size(); }
  std::uint32_t sectorSize() const override { return inner_->sectorSize(); }
  ReadResult read(std::uint64_t offset, MutByteSpan out) override;
  std::string identity() const override { return inner_->identity(); }
  std::uint64_t readCalls() const { return calls_; }
  const std::vector<Fault>& faults() const { return faults_; }

 private:
  SourcePtr inner_;
  std::vector<Fault> faults_;
  std::size_t maxRead_ = 0;
  std::uint64_t calls_ = 0;
};

// Reads exactly out.size() bytes, looping over short reads from the source.
ReadResult readFully(IBlockSource& src, std::uint64_t offset, MutByteSpan out);

}  // namespace rx
