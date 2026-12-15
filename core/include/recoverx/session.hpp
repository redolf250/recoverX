#pragma once
// Investigation / session persistence (SRS 5.8, 6): SQLite-backed, append-only hash-chained audit trail.
#include "recoverx/acquisition.hpp"
#include "recoverx/exporter.hpp"
#include "recoverx/finding.hpp"
#include <memory>
#include <optional>

struct sqlite3;

namespace rx {

constexpr int kSchemaVersion = 1;

enum class SessionMode { Recovery, Forensic };
const char* toString(SessionMode m) noexcept;

// Who established a fact: chain-of-custody records distinguish these (SRS 9.1).
enum class Origin { User, System, Inferred };
const char* toString(Origin o) noexcept;

struct SessionInfo {
  std::string id;
  SessionMode mode = SessionMode::Recovery;
  std::string title, operatorName, caseId, evidenceId, notes;
  std::string createdAt, updatedAt;
  std::string status;            // open | scanning | completed | completed_with_errors | cancelled | interrupted | failed
  std::string sourceIdentity;
  std::uint64_t sourceSize = 0;
  std::string sourceSha256;      // observed hash of the source image at session start (forensic image sources)
  std::string engineVersion, signaturePack;
  int schemaVersion = kSchemaVersion;
  bool retentionLock = false;
};

struct AuditEvent {
  std::uint64_t seq = 0;         // 1-based, per session
  std::string sessionId, timestamp, actor;
  Origin origin = Origin::System;
  std::string action;            // e.g. "session.created", "scan.finished", "export.completed", "note.added"
  std::string object, result, details;
  std::string prevHash, hash;    // hash chain for tamper evidence
};

struct JobRecord {
  std::int64_t id = 0;
  std::string sessionId, type, parameters, status, startedAt, finishedAt, summary;
};

struct AcquisitionRecord {
  std::string sessionId, imagePath, mapPath, status, startedAt, finishedAt, imageSha256, sourceStreamSha256;
  std::uint64_t rangeBegin = 0, rangeEnd = 0, bytesAcquired = 0, bytesUnreadable = 0, bytesPending = 0, totalRetries = 0;
  std::uint32_t sectorSize = 0, blockSize = 0;
  std::string settings;          // human-readable settings
  std::vector<std::string> warnings;
  std::vector<AcqEvent> events;
};

struct ExportRow {
  std::int64_t id = 0;
  std::string sessionId, destination, timestamp;
  ExportRecord record;
};

class SessionStore {
 public:
  ~SessionStore();
  // Opens (creating/migrating) the database. Returns nullptr and sets *err on failure.
  static std::unique_ptr<SessionStore> open(const std::string& path, std::string* err = nullptr);

  // ---- sessions ----
  std::string createSession(SessionMode mode, const std::string& title, const std::string& operatorName, const std::string& caseId,
                            const std::string& evidenceId = {});
  std::optional<SessionInfo> session(const std::string& id) const;
  std::vector<SessionInfo> sessions() const;           // newest first
  bool setSource(const std::string& id, const std::string& identity, std::uint64_t size, const std::string& sha256 = {});
  bool setStatus(const std::string& id, const std::string& status);
  // Appends a note as an audit event (history is never rewritten) and mirrors it in the notes field.
  bool addNote(const std::string& id, const std::string& text, const std::string& actor);
  bool setRetentionLock(const std::string& id, bool locked, const std::string& actor);
  // Ordinary sessions only; retention-locked (forensic) sessions refuse (FR-SES-006, SRS 6.3).
  bool deleteSession(const std::string& id, std::string* err = nullptr);

  // ---- audit trail (append-only) ----
  std::uint64_t audit(const std::string& sessionId, const std::string& actor, Origin origin, const std::string& action,
                      const std::string& object = {}, const std::string& result = "ok", const std::string& details = {});
  std::vector<AuditEvent> auditTrail(const std::string& sessionId) const;
  // Recomputes the hash chain; returns the sequence number of the first broken event, or 0 if intact.
  std::uint64_t verifyAuditChain(const std::string& sessionId) const;

  // ---- jobs, findings, acquisitions, exports ----
  std::int64_t beginJob(const std::string& sessionId, const std::string& type, const std::string& parameters);
  bool finishJob(std::int64_t jobId, const std::string& status, const std::string& summary);
  std::vector<JobRecord> jobs(const std::string& sessionId) const;
  bool saveFindings(const std::string& sessionId, const std::vector<Finding>& findings);   // replaces previous scan results
  std::vector<Finding> loadFindings(const std::string& sessionId) const;
  bool recordAcquisition(const std::string& sessionId, const AcquireReport& r, const std::string& imagePath, const std::string& mapPath, const std::string& settings);
  std::vector<AcquisitionRecord> acquisitions(const std::string& sessionId) const;
  bool recordExport(const std::string& sessionId, const std::string& destination, const ExportRecord& r);
  std::vector<ExportRow> exports(const std::string& sessionId) const;

  std::string path() const { return path_; }
  sqlite3* handle() const { return db_; }   // tests only

 private:
  SessionStore() = default;
  bool exec(const char* sql, std::string* err = nullptr) const;
  bool migrate(std::string* err);
  std::string path_;
  sqlite3* db_ = nullptr;
};

}  // namespace rx
