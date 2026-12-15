#include "test_util.hpp"
#include "recoverx/session.hpp"
#include <gtest/gtest.h>
#include <sqlite3.h>
using namespace rx;
namespace fs = std::filesystem;

namespace {
std::string freshDb(const std::string& name) {
  auto p = rxt::tmpPath(name + ".db");
  for (auto ext : {"", "-wal", "-shm"}) fs::remove(p + ext);
  return p;
}
std::unique_ptr<SessionStore> openStore(const std::string& name) {
  std::string err;
  auto s = SessionStore::open(freshDb(name), &err);
  EXPECT_TRUE(s) << err;
  return s;
}
int countRows(sqlite3* db, const std::string& sql) {
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
  int n = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int(st, 0) : -1;
  sqlite3_finalize(st);
  return n;
}
int rawExec(sqlite3* db, const std::string& sql, std::string* msg = nullptr) {
  char* e = nullptr;
  int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &e);
  if (msg) *msg = e ? e : "";
  sqlite3_free(e);
  return rc;
}
Finding mkFinding(std::uint64_t id) {
  Finding f; f.id = id; f.method = Method::Metadata; f.state = FileState::Deleted; f.completeness = Completeness::Uncertain; f.confidence = Confidence::Medium;
  f.name = "Résumé \"final\".doc"; f.path = "Docs/Work"; f.nameIsOriginal = false; f.pathIsOriginal = true; f.fileType = "doc"; f.mimeType = "application/msword";
  f.size = 12345; f.sourceOffset = 99999; f.extents = {{99999, 8192}, {200000, 4153}}; f.modified = "2026-12-15T10:20:30"; f.scanMethod = "fat32-deleted-entry";
  f.rationale = "name verified"; f.warnings = {"first warning", "second\twarning"}; f.duplicateOf = 3; f.containedIn = 4; f.sha256 = "abc";
  return f;
}
}  // namespace

TEST(Session, CreateListAndPersistAcrossReopen) {
  auto path = freshDb("persist");
  std::string id;
  {
    auto s = SessionStore::open(path);
    ASSERT_TRUE(s);
    id = s->createSession(SessionMode::Forensic, "Laptop 12", "A. Examiner", "CASE-77", "EV-001");
    ASSERT_FALSE(id.empty());
    s->setSource(id, "C:/evidence/laptop.img", 123456789, std::string(64, 'a'));
    s->setStatus(id, "completed");
    auto id2 = s->createSession(SessionMode::Recovery, "Quick", "", "");
    EXPECT_NE(id, id2);
  }
  auto s = SessionStore::open(path);
  ASSERT_TRUE(s);
  auto list = s->sessions();
  ASSERT_EQ(list.size(), 2u);
  auto f = s->session(id);
  ASSERT_TRUE(f);
  EXPECT_EQ(f->mode, SessionMode::Forensic);
  EXPECT_EQ(f->operatorName, "A. Examiner");
  EXPECT_EQ(f->caseId, "CASE-77");
  EXPECT_EQ(f->evidenceId, "EV-001");
  EXPECT_EQ(f->sourceSize, 123456789u);
  EXPECT_EQ(f->sourceSha256, std::string(64, 'a'));
  EXPECT_EQ(f->status, "completed");
  EXPECT_TRUE(f->retentionLock);                       // forensic sessions are protected by default
  EXPECT_EQ(f->schemaVersion, kSchemaVersion);
  EXPECT_FALSE(f->engineVersion.empty());
  EXPECT_FALSE(s->session("nope"));
}
TEST(Session, RefusesDatabaseFromNewerSchema) {
  auto path = freshDb("newer");
  { auto s = SessionStore::open(path); ASSERT_TRUE(s); rawExec(s->handle(), "UPDATE meta SET value='99' WHERE key='schema_version'"); }
  std::string err;
  EXPECT_FALSE(SessionStore::open(path, &err));
  EXPECT_NE(err.find("newer"), std::string::npos);
}

// FR-SES-006 / SRS 9.1: append-only, tamper-evident audit trail
TEST(Audit, EventsAreSequencedHashChainedAndOriginTagged) {
  auto s = openStore("audit1");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  s->audit(id, "Alice", Origin::User, "source.confirmed", "\\\\.\\PhysicalDrive2", "ok", "confirmed raw read");
  s->audit(id, "system", Origin::System, "scan.finished", "", "ok", "12 findings");
  s->audit(id, "system", Origin::Inferred, "name.reconstructed", "file1", "ok");
  auto t = s->auditTrail(id);
  ASSERT_EQ(t.size(), 4u);                              // session.created + 3
  for (std::size_t i = 0; i < t.size(); ++i) EXPECT_EQ(t[i].seq, i + 1);
  EXPECT_EQ(t[0].action, "session.created");
  EXPECT_EQ(t[1].origin, Origin::User);
  EXPECT_EQ(t[2].origin, Origin::System);
  EXPECT_EQ(t[3].origin, Origin::Inferred);
  EXPECT_EQ(t[1].prevHash, t[0].hash);
  EXPECT_EQ(t[0].prevHash, std::string(64, '0'));
  EXPECT_EQ(s->verifyAuditChain(id), 0u);
  EXPECT_FALSE(t[1].timestamp.empty());
}
TEST(Audit, DatabaseRefusesUpdatesAndDeletes) {
  auto s = openStore("audit2");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  s->audit(id, "Alice", Origin::User, "x");
  std::string msg;
  EXPECT_NE(rawExec(s->handle(), "UPDATE audit_events SET details='rewritten' WHERE seq=1", &msg), SQLITE_OK);
  EXPECT_NE(msg.find("append-only"), std::string::npos);
  EXPECT_NE(rawExec(s->handle(), "DELETE FROM audit_events WHERE seq=1", &msg), SQLITE_OK);   // locked forensic session
  EXPECT_NE(rawExec(s->handle(), "DELETE FROM sessions WHERE id='" + id + "'", &msg), SQLITE_OK);
  EXPECT_EQ(s->auditTrail(id).size(), 2u);
  EXPECT_EQ(s->verifyAuditChain(id), 0u);
}
TEST(Audit, TamperingBehindTheApplicationIsDetected) {
  auto s = openStore("audit3");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  for (int i = 0; i < 5; ++i) s->audit(id, "Alice", Origin::User, "step" + std::to_string(i));
  ASSERT_EQ(s->verifyAuditChain(id), 0u);
  // an attacker with file access drops the trigger and edits an event
  ASSERT_EQ(rawExec(s->handle(), "DROP TRIGGER audit_no_update"), SQLITE_OK);
  ASSERT_EQ(rawExec(s->handle(), "UPDATE audit_events SET details='forged' WHERE seq=3"), SQLITE_OK);
  EXPECT_EQ(s->verifyAuditChain(id), 3u);               // the broken event is located exactly
  // deleting a middle event (after unlocking) also breaks the chain
  auto id2 = s->createSession(SessionMode::Recovery, "r", "", "");
  for (int i = 0; i < 4; ++i) s->audit(id2, "system", Origin::System, "e" + std::to_string(i));
  ASSERT_EQ(rawExec(s->handle(), "DELETE FROM audit_events WHERE session_id='" + id2 + "' AND seq=3"), SQLITE_OK);
  EXPECT_NE(s->verifyAuditChain(id2), 0u);
}
TEST(Audit, NotesAppendInsteadOfRewriting) {
  auto s = openStore("notes");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  ASSERT_TRUE(s->addNote(id, "drive arrived sealed", "Alice"));
  ASSERT_TRUE(s->addNote(id, "correction: drive arrived in a bag", "Alice"));
  auto sess = s->session(id);
  EXPECT_NE(sess->notes.find("drive arrived sealed"), std::string::npos);        // the earlier note remains
  EXPECT_NE(sess->notes.find("correction"), std::string::npos);
  int notes = 0;
  for (auto& e : s->auditTrail(id)) if (e.action == "note.added") { ++notes; EXPECT_EQ(e.origin, Origin::User); }
  EXPECT_EQ(notes, 2);
  EXPECT_EQ(s->verifyAuditChain(id), 0u);
  EXPECT_FALSE(s->addNote("missing", "x", "Alice"));
}

// SRS 6.3
TEST(Retention, ForensicSessionsAreProtectedUntilExplicitlyUnlocked) {
  auto s = openStore("retention");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  std::string err;
  EXPECT_FALSE(s->deleteSession(id, &err));
  EXPECT_NE(err.find("retention"), std::string::npos);
  ASSERT_TRUE(s->session(id));
  ASSERT_TRUE(s->setRetentionLock(id, false, "Alice"));
  bool unlockLogged = false;
  for (auto& e : s->auditTrail(id)) if (e.action == "retention.unlocked") unlockLogged = true;
  EXPECT_TRUE(unlockLogged);                            // the unlock itself is audited before anything can be deleted
  EXPECT_TRUE(s->deleteSession(id, &err)) << err;
  EXPECT_FALSE(s->session(id));
  EXPECT_EQ(countRows(s->handle(), "SELECT COUNT(*) FROM audit_events"), 0);
}
TEST(Retention, OrdinarySessionDeletionCascadesEverything) {
  auto s = openStore("cascade");
  auto id = s->createSession(SessionMode::Recovery, "r", "", "");
  s->saveFindings(id, {mkFinding(1), mkFinding(2)});
  auto job = s->beginJob(id, "scan", "{}");
  s->finishJob(job, "completed", "ok");
  AcquireReport r; r.status = AcqStatus::Complete; s->recordAcquisition(id, r, "a.img", "a.rxmap", "x");
  ExportRecord er; er.findingId = 1; er.ok = true; s->recordExport(id, "dest", er);
  ASSERT_TRUE(s->deleteSession(id));
  for (auto t : {"findings", "jobs", "acquisitions", "exports", "audit_events"}) EXPECT_EQ(countRows(s->handle(), std::string("SELECT COUNT(*) FROM ") + t), 0) << t;
}

// FR-SES-002: everything needed to reopen/reproduce is persisted
TEST(Persistence, FindingsRoundTripExactly) {
  auto s = openStore("findings");
  auto id = s->createSession(SessionMode::Recovery, "r", "", "");
  auto a = mkFinding(1), b = mkFinding(2);
  b.method = Method::Carving; b.state = FileState::Carved; b.nameIsOriginal = true; b.warnings.clear(); b.extents = {{5, 6}};
  ASSERT_TRUE(s->saveFindings(id, {a, b}));
  auto l = s->loadFindings(id);
  ASSERT_EQ(l.size(), 2u);
  EXPECT_EQ(l[0].name, a.name);                         // quotes / non-ASCII survive
  EXPECT_EQ(l[0].path, a.path);
  EXPECT_EQ(l[0].method, Method::Metadata);
  EXPECT_EQ(l[0].state, FileState::Deleted);
  EXPECT_EQ(l[0].completeness, Completeness::Uncertain);
  EXPECT_EQ(l[0].confidence, Confidence::Medium);
  EXPECT_FALSE(l[0].nameIsOriginal);
  EXPECT_TRUE(l[0].pathIsOriginal);
  EXPECT_EQ(l[0].size, 12345u);
  ASSERT_EQ(l[0].extents.size(), 2u);
  EXPECT_EQ(l[0].extents[1].sourceOffset, 200000u);
  EXPECT_EQ(l[0].extents[1].length, 4153u);
  EXPECT_EQ(l[0].warnings, a.warnings);
  EXPECT_EQ(l[0].duplicateOf, 3u);
  EXPECT_EQ(l[0].containedIn, 4u);
  EXPECT_EQ(l[1].method, Method::Carving);
  EXPECT_TRUE(l[1].warnings.empty());
  ASSERT_TRUE(s->saveFindings(id, {a}));               // re-save replaces
  EXPECT_EQ(s->loadFindings(id).size(), 1u);
}
TEST(Persistence, AcquisitionAndExportRecordsRoundTrip) {
  auto s = openStore("acqexp");
  auto id = s->createSession(SessionMode::Forensic, "t", "Alice", "C", "E");
  AcquireReport r;
  r.status = AcqStatus::CompleteWithErrors; r.startedAt = "2026-12-15T10:00:00Z"; r.finishedAt = "2026-12-15T10:05:00Z"; r.rangeBegin = 100; r.rangeEnd = 9100;
  r.bytesAcquired = 8000; r.bytesUnreadable = 1000; r.totalRetries = 6; r.sectorSize = 512; r.blockSize = 4096; r.imageSha256 = std::string(64, 'b');
  r.warnings = {"w1"};
  r.events.push_back({1024, 512, ErrorCode::IoError, 3, "2026-12-15T10:01:00Z", "unreadable after bounded retries"});
  ASSERT_TRUE(s->recordAcquisition(id, r, "C:/out/e.img", "C:/out/e.img.rxmap", "retries=3"));
  auto a = s->acquisitions(id);
  ASSERT_EQ(a.size(), 1u);
  EXPECT_EQ(a[0].status, "completed_with_errors");
  EXPECT_EQ(a[0].bytesUnreadable, 1000u);
  EXPECT_EQ(a[0].imageSha256, std::string(64, 'b'));
  ASSERT_EQ(a[0].events.size(), 1u);
  EXPECT_EQ(a[0].events[0].offset, 1024u);
  EXPECT_EQ(a[0].events[0].code, ErrorCode::IoError);
  EXPECT_EQ(a[0].events[0].retries, 3u);
  EXPECT_EQ(a[0].warnings, r.warnings);
  ExportRecord er; er.findingId = 7; er.ok = true; er.outputPath = "D:/rec/x.jpg"; er.size = 100; er.sha256 = "ff"; er.validation = "partial"; er.confidence = "low";
  er.gaps = {{10, 20, ErrorCode::IoError}};
  ASSERT_TRUE(s->recordExport(id, "D:/rec", er));
  auto x = s->exports(id);
  ASSERT_EQ(x.size(), 1u);
  EXPECT_EQ(x[0].record.validation, "partial");
  ASSERT_EQ(x[0].record.gaps.size(), 1u);
  EXPECT_EQ(x[0].record.gaps[0].length, 20u);
  EXPECT_EQ(x[0].destination, "D:/rec");
}
TEST(Persistence, JobsRecordParametersAndOutcome) {
  auto s = openStore("jobs");
  auto id = s->createSession(SessionMode::Recovery, "r", "", "");
  auto j = s->beginJob(id, "scan", "carving=on;types=jpeg");
  ASSERT_GT(j, 0);
  s->finishJob(j, "completed", "16 findings");
  auto v = s->jobs(id);
  ASSERT_EQ(v.size(), 1u);
  EXPECT_EQ(v[0].parameters, "carving=on;types=jpeg");
  EXPECT_EQ(v[0].status, "completed");
  EXPECT_EQ(v[0].summary, "16 findings");
  EXPECT_FALSE(v[0].finishedAt.empty());
}
