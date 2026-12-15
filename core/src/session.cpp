#include "recoverx/session.hpp"
#include "recoverx/sha256.hpp"
#include "recoverx/version.hpp"
#include <algorithm>
#include <random>
#include <sqlite3.h>
#include <sstream>

namespace rx {

const char* toString(SessionMode m) noexcept { return m == SessionMode::Forensic ? "forensic" : "recovery"; }
const char* toString(Origin o) noexcept {
  switch (o) { case Origin::User: return "user"; case Origin::System: return "system"; case Origin::Inferred: return "inferred"; }
  return "system";
}

namespace {

constexpr const char* kEngineVersion = kVersion;
const char* kZeroHash = "0000000000000000000000000000000000000000000000000000000000000000";

class Stmt {
 public:
  Stmt(sqlite3* db, const char* sql) { ok_ = sqlite3_prepare_v2(db, sql, -1, &s_, nullptr) == SQLITE_OK; }
  ~Stmt() { if (s_) sqlite3_finalize(s_); }
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;
  bool ok() const { return ok_; }
  Stmt& text(int i, const std::string& v) { if (ok_) sqlite3_bind_text(s_, i, v.c_str(), static_cast<int>(v.size()), SQLITE_TRANSIENT); return *this; }
  Stmt& i64(int i, std::int64_t v) { if (ok_) sqlite3_bind_int64(s_, i, v); return *this; }
  bool row() { return ok_ && (rc_ = sqlite3_step(s_)) == SQLITE_ROW; }
  bool run() { return ok_ && (rc_ = sqlite3_step(s_)) == SQLITE_DONE; }
  std::string str(int c) const {
    auto* p = sqlite3_column_text(s_, c);
    return p ? std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(sqlite3_column_bytes(s_, c))) : std::string();
  }
  std::int64_t num(int c) const { return sqlite3_column_int64(s_, c); }
  int rc() const { return rc_; }
  void reset() { if (s_) { sqlite3_reset(s_); sqlite3_clear_bindings(s_); } }

 private:
  sqlite3_stmt* s_ = nullptr;
  bool ok_ = false;
  int rc_ = 0;
};

std::string join(const std::vector<std::string>& v, char sep) {
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i) { if (i) s += sep; s += v[i]; }
  return s;
}
std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  if (s.empty()) return out;
  std::size_t p = 0;
  for (;;) {
    auto q = s.find(sep, p);
    out.push_back(s.substr(p, q == std::string::npos ? q : q - p));
    if (q == std::string::npos) break;
    p = q + 1;
  }
  return out;
}

std::string eventHash(const AuditEvent& e) {
  std::string m = e.prevHash + "|" + std::to_string(e.seq) + "|" + e.timestamp + "|" + e.actor + "|" + toString(e.origin) + "|" + e.action + "|" +
                  e.object + "|" + e.result + "|" + e.details;
  return Sha256::hashHex(ByteSpan(reinterpret_cast<const std::uint8_t*>(m.data()), m.size()));
}

Origin originFrom(const std::string& s) { return s == "user" ? Origin::User : s == "inferred" ? Origin::Inferred : Origin::System; }

std::string extentsToText(const std::vector<Extent>& v) {
  std::string s;
  for (auto& e : v) { if (!s.empty()) s += ';'; s += std::to_string(e.sourceOffset) + ":" + std::to_string(e.length); }
  return s;
}
std::vector<Extent> extentsFromText(const std::string& s) {
  std::vector<Extent> out;
  for (auto& part : split(s, ';')) {
    auto c = part.find(':');
    if (c == std::string::npos) continue;
    out.push_back({std::strtoull(part.c_str(), nullptr, 10), std::strtoull(part.c_str() + c + 1, nullptr, 10)});
  }
  return out;
}

}  // namespace

SessionStore::~SessionStore() { if (db_) sqlite3_close(db_); }

bool SessionStore::exec(const char* sql, std::string* err) const {
  char* msg = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &msg) != SQLITE_OK) {
    if (err) *err = msg ? msg : "sqlite error";
    sqlite3_free(msg);
    return false;
  }
  return true;
}

std::unique_ptr<SessionStore> SessionStore::open(const std::string& path, std::string* err) {
  std::unique_ptr<SessionStore> s(new SessionStore());
  s->path_ = path;
  if (sqlite3_open(path.c_str(), &s->db_) != SQLITE_OK) {
    if (err) *err = std::string("cannot open database: ") + (s->db_ ? sqlite3_errmsg(s->db_) : "out of memory");
    return nullptr;
  }
  sqlite3_busy_timeout(s->db_, 3000);
  if (!s->exec("PRAGMA foreign_keys=ON;", err)) return nullptr;
  s->exec("PRAGMA journal_mode=WAL;");
  if (!s->migrate(err)) return nullptr;
  return s;
}

bool SessionStore::migrate(std::string* err) {
  if (!exec("CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT);", err)) return false;
  int version = 0;
  { Stmt q(db_, "SELECT value FROM meta WHERE key='schema_version'"); if (q.row()) version = std::atoi(q.str(0).c_str()); }
  if (version > kSchemaVersion) {
    if (err) *err = "database was created by a newer RecoverX (schema " + std::to_string(version) + ")";
    return false;
  }
  if (version < 1) {
    const char* schema = R"SQL(
BEGIN;
CREATE TABLE sessions(
  id TEXT PRIMARY KEY, mode TEXT NOT NULL, title TEXT, operator TEXT, case_id TEXT, evidence_id TEXT, notes TEXT DEFAULT '',
  created TEXT, updated TEXT, status TEXT, source_identity TEXT, source_size INTEGER DEFAULT 0, source_sha256 TEXT DEFAULT '',
  engine_version TEXT, signature_pack TEXT, schema_version INTEGER, retention_lock INTEGER DEFAULT 0);
CREATE TABLE audit_events(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, seq INTEGER NOT NULL, ts TEXT, actor TEXT, origin TEXT,
  action TEXT, object TEXT, result TEXT, details TEXT, prev_hash TEXT, hash TEXT, PRIMARY KEY(session_id, seq));
CREATE TRIGGER audit_no_update BEFORE UPDATE ON audit_events
  BEGIN SELECT RAISE(ABORT, 'audit events are append-only'); END;
CREATE TRIGGER audit_no_delete BEFORE DELETE ON audit_events
  WHEN (SELECT retention_lock FROM sessions WHERE id = OLD.session_id) = 1
  BEGIN SELECT RAISE(ABORT, 'audit events of a retention-locked session cannot be deleted'); END;
CREATE TRIGGER session_no_delete BEFORE DELETE ON sessions
  WHEN OLD.retention_lock = 1
  BEGIN SELECT RAISE(ABORT, 'session is retention-locked'); END;
CREATE TABLE jobs(
  id INTEGER PRIMARY KEY AUTOINCREMENT, session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  type TEXT, parameters TEXT, status TEXT, started TEXT, finished TEXT, summary TEXT);
CREATE TABLE findings(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, id INTEGER NOT NULL, method INTEGER, state INTEGER, completeness INTEGER,
  confidence INTEGER, name TEXT, path TEXT, name_original INTEGER, path_original INTEGER, file_type TEXT, mime TEXT, size INTEGER,
  source_offset INTEGER, extents TEXT, modified TEXT, scan_method TEXT, signature_pack TEXT, rationale TEXT, warnings TEXT,
  duplicate_of INTEGER, contained_in INTEGER, sha256 TEXT, PRIMARY KEY(session_id, id));
CREATE TABLE acquisitions(
  id INTEGER PRIMARY KEY AUTOINCREMENT, session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, image_path TEXT, map_path TEXT,
  status TEXT, started TEXT, finished TEXT, image_sha256 TEXT, stream_sha256 TEXT, range_begin INTEGER, range_end INTEGER,
  acquired INTEGER, unreadable INTEGER, pending INTEGER, retries INTEGER, sector INTEGER, block INTEGER, settings TEXT, warnings TEXT, events TEXT);
CREATE TABLE exports(
  id INTEGER PRIMARY KEY AUTOINCREMENT, session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE, destination TEXT, ts TEXT,
  finding_id INTEGER, ok INTEGER, error TEXT, output_path TEXT, size INTEGER, sha256 TEXT, validation TEXT, confidence TEXT, gaps TEXT, renamed INTEGER);
INSERT INTO meta(key, value) VALUES('schema_version', '1');
COMMIT;
)SQL";
    if (!exec(schema, err)) { exec("ROLLBACK;"); return false; }
  }
  return true;
}

std::string SessionStore::createSession(SessionMode mode, const std::string& title, const std::string& op, const std::string& caseId, const std::string& evidenceId) {
  std::random_device rd;
  char rnd[8];
  std::snprintf(rnd, sizeof rnd, "%04x", static_cast<unsigned>(rd() & 0xFFFF));
  auto now = utcNowIso();
  std::string compact;
  for (char c : now) if (c != '-' && c != ':') compact += (c == 'T' ? '-' : c);
  if (!compact.empty() && compact.back() == 'Z') compact.pop_back();
  std::string id = "S-" + compact + "-" + rnd;
  Stmt q(db_, "INSERT INTO sessions(id, mode, title, operator, case_id, evidence_id, created, updated, status, engine_version, signature_pack, schema_version, retention_lock) "
              "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)");
  q.text(1, id).text(2, toString(mode)).text(3, title).text(4, op).text(5, caseId).text(6, evidenceId).text(7, now).text(8, now).text(9, "open")
      .text(10, kEngineVersion).text(11, "rx-builtin-1.0").i64(12, kSchemaVersion).i64(13, mode == SessionMode::Forensic ? 1 : 0);
  if (!q.run()) return {};
  audit(id, op.empty() ? "system" : op, mode == SessionMode::Forensic ? Origin::User : Origin::System, "session.created", id, "ok",
        std::string("mode=") + toString(mode) + "; case=" + caseId + "; evidence=" + evidenceId + "; engine=" + kEngineVersion);
  return id;
}

static SessionInfo readSession(Stmt& q) {
  SessionInfo s;
  s.id = q.str(0); s.mode = q.str(1) == "forensic" ? SessionMode::Forensic : SessionMode::Recovery;
  s.title = q.str(2); s.operatorName = q.str(3); s.caseId = q.str(4); s.evidenceId = q.str(5); s.notes = q.str(6);
  s.createdAt = q.str(7); s.updatedAt = q.str(8); s.status = q.str(9); s.sourceIdentity = q.str(10);
  s.sourceSize = static_cast<std::uint64_t>(q.num(11)); s.sourceSha256 = q.str(12); s.engineVersion = q.str(13); s.signaturePack = q.str(14);
  s.schemaVersion = static_cast<int>(q.num(15)); s.retentionLock = q.num(16) != 0;
  return s;
}
static const char* kSessionCols = "id, mode, title, operator, case_id, evidence_id, notes, created, updated, status, source_identity, source_size, source_sha256, engine_version, signature_pack, schema_version, retention_lock";

std::optional<SessionInfo> SessionStore::session(const std::string& id) const {
  Stmt q(db_, (std::string("SELECT ") + kSessionCols + " FROM sessions WHERE id=?").c_str());
  q.text(1, id);
  if (q.row()) return readSession(q);
  return std::nullopt;
}
std::vector<SessionInfo> SessionStore::sessions() const {
  std::vector<SessionInfo> v;
  Stmt q(db_, (std::string("SELECT ") + kSessionCols + " FROM sessions ORDER BY created DESC, id DESC").c_str());
  while (q.row()) v.push_back(readSession(q));
  return v;
}

bool SessionStore::setSource(const std::string& id, const std::string& identity, std::uint64_t size, const std::string& sha) {
  Stmt q(db_, "UPDATE sessions SET source_identity=?, source_size=?, source_sha256=?, updated=? WHERE id=?");
  q.text(1, identity).i64(2, static_cast<std::int64_t>(size)).text(3, sha).text(4, utcNowIso()).text(5, id);
  return q.run();
}
bool SessionStore::setStatus(const std::string& id, const std::string& status) {
  Stmt q(db_, "UPDATE sessions SET status=?, updated=? WHERE id=?");
  q.text(1, status).text(2, utcNowIso()).text(3, id);
  return q.run();
}
bool SessionStore::addNote(const std::string& id, const std::string& text, const std::string& actor) {
  if (!session(id)) return false;
  audit(id, actor, Origin::User, "note.added", id, "ok", text);
  Stmt q(db_, "UPDATE sessions SET notes = CASE WHEN notes = '' THEN ? ELSE notes || char(10) || ? END, updated=? WHERE id=?");
  std::string line = utcNowIso() + " " + actor + ": " + text;
  q.text(1, line).text(2, line).text(3, utcNowIso()).text(4, id);
  return q.run();
}
bool SessionStore::setRetentionLock(const std::string& id, bool locked, const std::string& actor) {
  if (!session(id)) return false;
  audit(id, actor, Origin::User, locked ? "retention.locked" : "retention.unlocked", id);
  Stmt q(db_, "UPDATE sessions SET retention_lock=?, updated=? WHERE id=?");
  q.i64(1, locked ? 1 : 0).text(2, utcNowIso()).text(3, id);
  return q.run();
}
bool SessionStore::deleteSession(const std::string& id, std::string* err) {
  auto s = session(id);
  if (!s) { if (err) *err = "no such session"; return false; }
  if (s->retentionLock) { if (err) *err = "this session is retention-locked (forensic evidence); unlock it explicitly before deleting"; return false; }
  Stmt q(db_, "DELETE FROM sessions WHERE id=?");
  q.text(1, id);
  if (!q.run()) { if (err) *err = sqlite3_errmsg(db_); return false; }
  return true;
}

// ---------------- audit ----------------
std::uint64_t SessionStore::audit(const std::string& sid, const std::string& actor, Origin origin, const std::string& action,
                                  const std::string& object, const std::string& result, const std::string& details) {
  exec("BEGIN IMMEDIATE;");
  AuditEvent e;
  e.sessionId = sid; e.timestamp = utcNowIso(); e.actor = actor; e.origin = origin; e.action = action; e.object = object; e.result = result; e.details = details;
  {
    Stmt last(db_, "SELECT seq, hash FROM audit_events WHERE session_id=? ORDER BY seq DESC LIMIT 1");
    last.text(1, sid);
    if (last.row()) { e.seq = static_cast<std::uint64_t>(last.num(0)) + 1; e.prevHash = last.str(1); }
    else { e.seq = 1; e.prevHash = kZeroHash; }
  }
  e.hash = eventHash(e);
  Stmt ins(db_, "INSERT INTO audit_events(session_id, seq, ts, actor, origin, action, object, result, details, prev_hash, hash) VALUES(?,?,?,?,?,?,?,?,?,?,?)");
  ins.text(1, sid).i64(2, static_cast<std::int64_t>(e.seq)).text(3, e.timestamp).text(4, actor).text(5, toString(origin)).text(6, action).text(7, object)
      .text(8, result).text(9, details).text(10, e.prevHash).text(11, e.hash);
  bool ok = ins.run();
  exec(ok ? "COMMIT;" : "ROLLBACK;");
  { Stmt u(db_, "UPDATE sessions SET updated=? WHERE id=?"); u.text(1, e.timestamp).text(2, sid); u.run(); }
  return ok ? e.seq : 0;
}

std::vector<AuditEvent> SessionStore::auditTrail(const std::string& sid) const {
  std::vector<AuditEvent> v;
  Stmt q(db_, "SELECT seq, ts, actor, origin, action, object, result, details, prev_hash, hash FROM audit_events WHERE session_id=? ORDER BY seq");
  q.text(1, sid);
  while (q.row()) {
    AuditEvent e;
    e.sessionId = sid; e.seq = static_cast<std::uint64_t>(q.num(0)); e.timestamp = q.str(1); e.actor = q.str(2); e.origin = originFrom(q.str(3));
    e.action = q.str(4); e.object = q.str(5); e.result = q.str(6); e.details = q.str(7); e.prevHash = q.str(8); e.hash = q.str(9);
    v.push_back(std::move(e));
  }
  return v;
}

std::uint64_t SessionStore::verifyAuditChain(const std::string& sid) const {
  std::string prev = kZeroHash;
  std::uint64_t expectSeq = 1;
  for (auto& e : auditTrail(sid)) {
    if (e.seq != expectSeq || e.prevHash != prev || eventHash(e) != e.hash) return e.seq ? e.seq : expectSeq;
    prev = e.hash;
    ++expectSeq;
  }
  return 0;
}

// ---------------- jobs ----------------
std::int64_t SessionStore::beginJob(const std::string& sid, const std::string& type, const std::string& params) {
  Stmt q(db_, "INSERT INTO jobs(session_id, type, parameters, status, started) VALUES(?,?,?,?,?)");
  q.text(1, sid).text(2, type).text(3, params).text(4, "running").text(5, utcNowIso());
  return q.run() ? sqlite3_last_insert_rowid(db_) : 0;
}
bool SessionStore::finishJob(std::int64_t id, const std::string& status, const std::string& summary) {
  Stmt q(db_, "UPDATE jobs SET status=?, finished=?, summary=? WHERE id=?");
  q.text(1, status).text(2, utcNowIso()).text(3, summary).i64(4, id);
  return q.run();
}
std::vector<JobRecord> SessionStore::jobs(const std::string& sid) const {
  std::vector<JobRecord> v;
  Stmt q(db_, "SELECT id, type, parameters, status, started, finished, summary FROM jobs WHERE session_id=? ORDER BY id");
  q.text(1, sid);
  while (q.row()) {
    JobRecord j; j.id = q.num(0); j.sessionId = sid; j.type = q.str(1); j.parameters = q.str(2); j.status = q.str(3); j.startedAt = q.str(4); j.finishedAt = q.str(5); j.summary = q.str(6);
    v.push_back(std::move(j));
  }
  return v;
}

// ---------------- findings ----------------
bool SessionStore::saveFindings(const std::string& sid, const std::vector<Finding>& fs) {
  exec("BEGIN IMMEDIATE;");
  { Stmt d(db_, "DELETE FROM findings WHERE session_id=?"); d.text(1, sid); if (!d.run()) { exec("ROLLBACK;"); return false; } }
  Stmt ins(db_, "INSERT INTO findings(session_id,id,method,state,completeness,confidence,name,path,name_original,path_original,file_type,mime,size,source_offset,extents,modified,"
                "scan_method,signature_pack,rationale,warnings,duplicate_of,contained_in,sha256) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
  for (auto& f : fs) {
    ins.reset();
    auto& row = ins;
    row.text(1, sid).i64(2, static_cast<std::int64_t>(f.id)).i64(3, static_cast<int>(f.method)).i64(4, static_cast<int>(f.state))
        .i64(5, static_cast<int>(f.completeness)).i64(6, static_cast<int>(f.confidence)).text(7, f.name).text(8, f.path)
        .i64(9, f.nameIsOriginal).i64(10, f.pathIsOriginal).text(11, f.fileType).text(12, f.mimeType).i64(13, static_cast<std::int64_t>(f.size))
        .i64(14, static_cast<std::int64_t>(f.sourceOffset)).text(15, extentsToText(f.extents)).text(16, f.modified).text(17, f.scanMethod)
        .text(18, f.signaturePack).text(19, f.rationale).text(20, join(f.warnings, '\n')).i64(21, static_cast<std::int64_t>(f.duplicateOf))
        .i64(22, static_cast<std::int64_t>(f.containedIn)).text(23, f.sha256);
    if (!row.run()) { exec("ROLLBACK;"); return false; }
  }
  return exec("COMMIT;");
}

std::vector<Finding> SessionStore::loadFindings(const std::string& sid) const {
  std::vector<Finding> v;
  Stmt q(db_, "SELECT id,method,state,completeness,confidence,name,path,name_original,path_original,file_type,mime,size,source_offset,extents,modified,scan_method,"
              "signature_pack,rationale,warnings,duplicate_of,contained_in,sha256 FROM findings WHERE session_id=? ORDER BY id");
  q.text(1, sid);
  while (q.row()) {
    Finding f;
    f.id = static_cast<std::uint64_t>(q.num(0)); f.method = static_cast<Method>(q.num(1)); f.state = static_cast<FileState>(q.num(2));
    f.completeness = static_cast<Completeness>(q.num(3)); f.confidence = static_cast<Confidence>(q.num(4)); f.name = q.str(5); f.path = q.str(6);
    f.nameIsOriginal = q.num(7) != 0; f.pathIsOriginal = q.num(8) != 0; f.fileType = q.str(9); f.mimeType = q.str(10);
    f.size = static_cast<std::uint64_t>(q.num(11)); f.sourceOffset = static_cast<std::uint64_t>(q.num(12)); f.extents = extentsFromText(q.str(13));
    f.modified = q.str(14); f.scanMethod = q.str(15); f.signaturePack = q.str(16); f.rationale = q.str(17); f.warnings = split(q.str(18), '\n');
    f.duplicateOf = static_cast<std::uint64_t>(q.num(19)); f.containedIn = static_cast<std::uint64_t>(q.num(20)); f.sha256 = q.str(21);
    v.push_back(std::move(f));
  }
  return v;
}

// ---------------- acquisitions ----------------
bool SessionStore::recordAcquisition(const std::string& sid, const AcquireReport& r, const std::string& image, const std::string& map, const std::string& settings) {
  std::string events;
  for (auto& e : r.events) {
    if (!events.empty()) events += '\n';
    events += std::to_string(e.offset) + "|" + std::to_string(e.length) + "|" + toString(e.code) + "|" + std::to_string(e.retries) + "|" + e.timestamp + "|" + e.note;
  }
  Stmt q(db_, "INSERT INTO acquisitions(session_id,image_path,map_path,status,started,finished,image_sha256,stream_sha256,range_begin,range_end,acquired,unreadable,pending,retries,sector,block,settings,warnings,events) "
              "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
  q.text(1, sid).text(2, image).text(3, map).text(4, toString(r.status)).text(5, r.startedAt).text(6, r.finishedAt).text(7, r.imageSha256).text(8, r.sourceStreamSha256)
      .i64(9, static_cast<std::int64_t>(r.rangeBegin)).i64(10, static_cast<std::int64_t>(r.rangeEnd)).i64(11, static_cast<std::int64_t>(r.bytesAcquired))
      .i64(12, static_cast<std::int64_t>(r.bytesUnreadable)).i64(13, static_cast<std::int64_t>(r.bytesPending)).i64(14, static_cast<std::int64_t>(r.totalRetries))
      .i64(15, r.sectorSize).i64(16, r.blockSize).text(17, settings).text(18, join(r.warnings, '\n')).text(19, events);
  return q.run();
}
std::vector<AcquisitionRecord> SessionStore::acquisitions(const std::string& sid) const {
  std::vector<AcquisitionRecord> v;
  Stmt q(db_, "SELECT image_path,map_path,status,started,finished,image_sha256,stream_sha256,range_begin,range_end,acquired,unreadable,pending,retries,sector,block,settings,warnings,events "
              "FROM acquisitions WHERE session_id=? ORDER BY id");
  q.text(1, sid);
  while (q.row()) {
    AcquisitionRecord a;
    a.sessionId = sid; a.imagePath = q.str(0); a.mapPath = q.str(1); a.status = q.str(2); a.startedAt = q.str(3); a.finishedAt = q.str(4); a.imageSha256 = q.str(5);
    a.sourceStreamSha256 = q.str(6); a.rangeBegin = static_cast<std::uint64_t>(q.num(7)); a.rangeEnd = static_cast<std::uint64_t>(q.num(8));
    a.bytesAcquired = static_cast<std::uint64_t>(q.num(9)); a.bytesUnreadable = static_cast<std::uint64_t>(q.num(10)); a.bytesPending = static_cast<std::uint64_t>(q.num(11));
    a.totalRetries = static_cast<std::uint64_t>(q.num(12)); a.sectorSize = static_cast<std::uint32_t>(q.num(13)); a.blockSize = static_cast<std::uint32_t>(q.num(14));
    a.settings = q.str(15); a.warnings = split(q.str(16), '\n');
    for (auto& line : split(q.str(17), '\n')) {
      auto p = split(line, '|');
      if (p.size() < 6) continue;
      AcqEvent e;
      e.offset = std::strtoull(p[0].c_str(), nullptr, 10); e.length = std::strtoull(p[1].c_str(), nullptr, 10); e.code = errorFromString(p[2]);
      e.retries = static_cast<std::uint32_t>(std::strtoul(p[3].c_str(), nullptr, 10)); e.timestamp = p[4]; e.note = p[5];
      a.events.push_back(std::move(e));
    }
    v.push_back(std::move(a));
  }
  return v;
}

// ---------------- exports ----------------
bool SessionStore::recordExport(const std::string& sid, const std::string& dest, const ExportRecord& r) {
  std::string gaps;
  for (auto& g : r.gaps) { if (!gaps.empty()) gaps += ';'; gaps += std::to_string(g.offset) + ":" + std::to_string(g.length) + ":" + toString(g.code); }
  Stmt q(db_, "INSERT INTO exports(session_id,destination,ts,finding_id,ok,error,output_path,size,sha256,validation,confidence,gaps,renamed) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)");
  q.text(1, sid).text(2, dest).text(3, r.timestamp.empty() ? utcNowIso() : r.timestamp).i64(4, static_cast<std::int64_t>(r.findingId)).i64(5, r.ok).text(6, r.error)
      .text(7, r.outputPath).i64(8, static_cast<std::int64_t>(r.size)).text(9, r.sha256).text(10, r.validation).text(11, r.confidence).text(12, gaps).i64(13, r.renamedForCollision);
  return q.run();
}
std::vector<ExportRow> SessionStore::exports(const std::string& sid) const {
  std::vector<ExportRow> v;
  Stmt q(db_, "SELECT id,destination,ts,finding_id,ok,error,output_path,size,sha256,validation,confidence,gaps,renamed FROM exports WHERE session_id=? ORDER BY id");
  q.text(1, sid);
  while (q.row()) {
    ExportRow x;
    x.id = q.num(0); x.sessionId = sid; x.destination = q.str(1); x.timestamp = q.str(2);
    auto& r = x.record;
    r.findingId = static_cast<std::uint64_t>(q.num(3)); r.ok = q.num(4) != 0; r.error = q.str(5); r.outputPath = q.str(6); r.size = static_cast<std::uint64_t>(q.num(7));
    r.sha256 = q.str(8); r.validation = q.str(9); r.confidence = q.str(10); r.timestamp = x.timestamp; r.renamedForCollision = q.num(12) != 0;
    for (auto& g : split(q.str(11), ';')) {
      auto p = split(g, ':');
      if (p.size() == 3) r.gaps.push_back({std::strtoull(p[0].c_str(), nullptr, 10), std::strtoull(p[1].c_str(), nullptr, 10), errorFromString(p[2])});
    }
    v.push_back(std::move(x));
  }
  return v;
}

}  // namespace rx
