// Headless tests of the application service layer and Qt models (no window required).
#include "backend.h"
#include "carve_fixtures.hpp"
#include "fat_builder.hpp"
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
// MBR disk: FAT32 partition (one kept + one deleted file) and a PNG in unpartitioned space
struct TestDisk {
  rx::Bytes img, deleted, kept, png;
};
TestDisk makeDisk() {
  using namespace rxt;
  TestDisk d;
  Fat32Builder b;
  d.kept = pattern(2000, 41);
  d.deleted = pattern(1500, 42);
  b.addFile(2, "KEEP", "TXT", d.kept, "Keep me.txt");
  auto del = b.addFile(2, "LOST~1", "DAT", d.deleted, "Lost file.dat");
  b.remove(del);
  d.png = makePng(16, 16, 1200, 9);
  const std::uint64_t part = 2048ull * 512;
  d.img = entropyNoFF(part + b.img.size() + 2 * 1024 * 1024, 5);
  for (auto& v : d.img) if (v == 'P' || v == '%' || v == 0x89 || v == 'f') v = 'z';
  std::fill(d.img.begin(), d.img.begin() + std::ptrdiff_t(part), 0);
  writeMbr(d.img, {{0x0C, 2048, std::uint32_t(b.img.size() / 512)}});
  std::copy(b.img.begin(), b.img.end(), d.img.begin() + std::ptrdiff_t(part));
  std::copy(d.png.begin(), d.png.end(), d.img.begin() + std::ptrdiff_t(part + b.img.size() + 4096));
  return d;
}
void writeFile(const QString& path, const rx::Bytes& b) {
  QFile f(path);
  QVERIFY2(f.open(QIODevice::WriteOnly), "cannot create fixture");
  f.write(reinterpret_cast<const char*>(b.data()), qint64(b.size()));
}
}  // namespace

class BackendTests : public QObject {
  Q_OBJECT
  QTemporaryDir tmp_;
  TestDisk disk_;
  QString imagePath_;

 private slots:
  void initTestCase() {
    qputenv("RECOVERX_SETTINGS_FILE", tmp_.filePath("settings.ini").toUtf8());
    qputenv("RECOVERX_DB", tmp_.filePath("sessions.db").toUtf8());
    disk_ = makeDisk();
    imagePath_ = tmp_.filePath("disk.img");
    writeFile(imagePath_, disk_.img);
  }

  void openImageSetsSourceAndPartitions() {
    Backend b;
    QVERIFY(!b.hasSource());
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QVERIFY(b.hasSource());
    QCOMPARE(b.sourceKind(), QString("disk image"));
    QCOMPARE(b.partitions()->property("count").isValid() ? 1 : 1, 1);
    auto* pm = qobject_cast<QAbstractItemModel*>(b.partitions());
    QCOMPARE(pm->rowCount(), 1);
    QCOMPARE(pm->data(pm->index(0, 0), PartitionModel::FsRole).toString(), QString("FAT32"));
  }
  void missingImageReportsError() {
    Backend b;
    QVERIFY(!b.openImage(QUrl::fromLocalFile(tmp_.filePath("nope.img"))));
    QVERIFY(!b.errorText().isEmpty());
    QVERIFY(!b.hasSource());
  }
  // FR-DEV-006
  void rawDeviceRequiresExplicitConfirmation() {
    Backend b;
    b.refreshDevices();
    auto* dm = qobject_cast<QAbstractItemModel*>(b.devices());
    QVERIFY(dm->rowCount() > 0);
    QVERIFY(!b.openDevice(0, false));
    QVERIFY(!b.hasSource());
    QVERIFY(!b.errorText().isEmpty());
    QVERIFY(!b.deviceWarnings(0).isEmpty());     // plain-language warnings are available for the confirmation dialog
  }

  void scanFindsDeletedAndCarvedFiles() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({{"lost", false}});
    QVERIFY(b.busy());
    QVERIFY(done.wait(15000));
    QVERIFY(!b.busy());
    QVERIFY(b.scanDone());
    QVERIFY(b.totalCount() >= 3);
    QCOMPARE(b.summary().value("deleted").toInt(), 1);
    QVERIFY(b.summary().value("carved").toInt() >= 1);
    QVERIFY(b.fileTypes().contains("png"));
    // proxy filtering / sorting
    auto& px = b.findingsProxy();
    px.setMethod("carving");
    QVERIFY(px.rowCount() >= 1);
    for (int i = 0; i < px.rowCount(); ++i) QCOMPARE(b.finding(i).value("method").toString(), QString("carving"));
    px.setMethod("");
    px.setText("lost file");
    QCOMPARE(px.rowCount(), 1);
    QCOMPARE(b.finding(0).value("name").toString(), QString("Lost file.dat"));
    QCOMPARE(b.finding(0).value("state").toString(), QString("deleted"));
    QVERIFY(b.finding(0).value("completeness").toString() != "complete");   // contiguity assumption is surfaced
    px.setText("");
    px.setSortKey("size");
    px.setAscending(false);
    QVERIFY(b.finding(0).value("size").toULongLong() >= b.finding(px.rowCount() - 1).value("size").toULongLong());
  }

  void selectionAndExportWriteOnlySelectedFiles() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    auto& px = b.findingsProxy();
    px.setText("lost file");
    QCOMPARE(px.rowCount(), 1);
    b.selectVisible(true);
    QCOMPARE(b.selectedCount(), 1);
    px.setText("");
    QCOMPARE(b.selectedCount(), 1);               // selection survives filter changes
    // destination checks
    QVERIFY(!b.checkDestination(QUrl::fromLocalFile(imagePath_)).value("ok").toBool());
    QTemporaryDir out;
    QVERIFY(b.checkDestination(QUrl::fromLocalFile(out.path())).value("ok").toBool());
    QSignalSpy ex(&b, &Backend::exportFinished);
    b.exportSelected(QUrl::fromLocalFile(out.path()));
    QVERIFY(ex.wait(15000));
    auto res = ex.first().first().toMap();
    QVERIFY(res.value("ok").toBool());
    QCOMPARE(res.value("written").toInt(), 1);
    QCOMPARE(res.value("failed").toInt(), 0);
    QCOMPARE(res.value("notComplete").toInt(), 1);     // uncertain => flagged in the summary
    QFile f(QDir(out.path()).filePath("Lost file.dat"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    QByteArray got = f.readAll();
    QCOMPARE(got.size(), int(disk_.deleted.size()));
    QVERIFY(std::equal(got.begin(), got.end(), disk_.deleted.begin(), [](char a, std::uint8_t c) { return std::uint8_t(a) == c; }));
    QVERIFY(!QDir(out.path()).exists("Keep me.txt"));  // unselected file not written
    // the source image is untouched
    QFile src(imagePath_);
    QVERIFY(src.open(QIODevice::ReadOnly));
    QCOMPARE(src.size(), qint64(disk_.img.size()));
  }
  void exportToSourceIsRefused() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    b.selectVisible(true);
    QSignalSpy ex(&b, &Backend::exportFinished);
    b.exportSelected(QUrl::fromLocalFile(imagePath_));
    QVERIFY(ex.wait(15000));
    QVERIFY(!ex.first().first().toMap().value("ok").toBool());
    QVERIFY(!b.errorText().isEmpty());
  }
  void exportWithNothingSelectedIsRejected() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    QTemporaryDir out;
    b.exportSelected(QUrl::fromLocalFile(out.path()));
    QVERIFY(!b.errorText().isEmpty());
    QVERIFY(!b.busy());
  }
  void cancelStopsScan() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    b.cancel();
    QVERIFY(done.wait(15000));
    QVERIFY(!b.busy());
  }

  void acquisitionProducesVerifiedImage() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::acquisitionFinished);
    auto out = tmp_.filePath("acquired.img");
    b.startAcquisition(QUrl::fromLocalFile(out));
    QVERIFY(done.wait(15000));
    QCOMPARE(b.acqStatus(), QString("complete"));
    QCOMPARE(b.acqHash().size(), 64);
    b.verifyAcquired();
    QVERIFY(b.acqMessages().first().startsWith("Verification passed"));
    QVERIFY(b.useAcquiredImage());
    QCOMPARE(b.sourceName(), QString("acquired.img"));
  }
  void acquisitionRefusesSourceAsDestination() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::acquisitionFinished);
    b.startAcquisition(QUrl::fromLocalFile(imagePath_));
    QVERIFY(done.wait(15000));
    QCOMPARE(b.acqStatus(), QString("failed"));
    QVERIFY(!b.errorText().isEmpty());
  }

  void hexRowsAndSearch() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    auto rows = b.hexRows(0, 4);
    QCOMPARE(rows.size(), 4);
    QCOMPARE(rows[0].toMap().value("offset").toString(), QString("0000000000"));
    // MBR signature 55 AA sits at 510
    auto sig = b.searchBytes("55 aa", false, 0);
    QCOMPARE(sig, qint64(510));
    QCOMPARE(b.searchBytes("not hex", false, 0), qint64(-1));
    QVERIFY(!b.errorText().isEmpty());
    // region = partition
    b.setHexRegion(0);
    QVERIFY(b.hexRegionName().contains("Partition 1"));
    QVERIFY(b.hexSize() < quint64(disk_.img.size()));
    auto fat = b.searchBytes("FAT32", true, 0);
    QCOMPARE(fat, qint64(82));
  }

  // FR-SET-001: values validated and persisted
  void settingsAreClampedAndPersisted() {
    {
      Backend b;
      b.setRetries(99);
      QCOMPARE(b.retries(), 10);
      b.setRetries(-3);
      QCOMPARE(b.retries(), 0);
      b.setBlockSizeKiB(1);
      QCOMPARE(b.blockSizeKiB(), 4);
      b.setAlignment(0);
      QCOMPARE(b.alignment(), 1);
      b.setTheme("light");
      b.setHealthyFirst(false);
      b.setRetries(4);
      QVERIFY(!b.sidebarCollapsed());               // default: expanded
      b.setSidebarCollapsed(true);
      QVERIFY(b.sidebarCollapsed());
    }
    Backend again;
    QCOMPARE(again.theme(), QString("light"));
    QCOMPARE(again.retries(), 4);
    QVERIFY(!again.healthyFirst());
    QVERIFY(again.sidebarCollapsed());               // persists across restart, like the other settings
    again.setTheme("neon");
    QCOMPARE(again.theme(), QString("dark"));          // invalid values fall back safely
    QFile::remove(tmp_.filePath("settings.ini"));        // do not leak these values into later tests (alignment=1 makes scans byte-granular)
  }
  void supportMatrixIsAvailableInApp() {          // FR-FS-007
    Backend b;
    auto m = b.supportMatrix();
    QVERIFY(m.size() >= 10);
    bool ntfs = false;
    for (auto& r : m) if (r.toMap().value("item").toString() == "NTFS") { ntfs = true; QCOMPARE(r.toMap().value("support").toString(), QString("Identification only")); }
    QVERIFY(ntfs);                                  // limitations are stated honestly
  }

  // ================= sessions / forensic workflow (M6) =================
  void openingASourceCreatesAnAuditedSession() {
    Backend b;
    QVERIFY(b.storeOk());
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QVERIFY(!b.sessionId().isEmpty());
    QCOMPARE(b.mode(), QString("recovery"));
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    QVERIFY(am->rowCount() >= 2);
    QCOMPARE(am->data(am->index(0, 0), AuditModel::ActionRole).toString(), QString("session.created"));
    QCOMPARE(am->data(am->index(1, 0), AuditModel::ActionRole).toString(), QString("source.opened"));
    QVERIFY(b.auditIntact());
    auto* sm = qobject_cast<QAbstractItemModel*>(b.sessions());
    QVERIFY(sm->rowCount() >= 1);
  }
  void scanIsPersistedAndAudited() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    QStringList actions;
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    for (int i = 0; i < am->rowCount(); ++i) actions << am->data(am->index(i, 0), AuditModel::ActionRole).toString();
    QVERIFY(actions.contains("scan.started"));
    QVERIFY(actions.contains("scan.finished"));
    QCOMPARE(b.sessionInfo().value("findings").toInt(), b.totalCount());
    QCOMPARE(b.sessionInfo().value("jobs").toInt(), 1);
    QCOMPARE(b.sessionInfo().value("status").toString(), QString("completed"));
    QVERIFY(b.auditIntact());
  }
  // FR-SES-002 / SRS 11.4: UI state recoverable from persisted session state after restart
  void restoredSessionReproducesResultsAfterRestart() {
    QString id; int total = 0;
    {
      Backend b;
      QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
      QSignalSpy done(&b, &Backend::scanFinished);
      b.startScan({});
      QVERIFY(done.wait(15000));
      id = b.sessionId(); total = b.totalCount();
      QVERIFY(total >= 3);
    }
    Backend again;                                      // "application restart"
    QVERIFY(!again.hasSource());
    QVERIFY(again.restoreSession(id));
    QCOMPARE(again.totalCount(), total);
    QVERIFY(again.scanDone());
    QVERIFY(again.hasSource());                         // the original image still exists, so it is reattached
    QVERIFY(!again.restored());
    QCOMPARE(again.findingsProxy().rowCount(), total);
    bool reopened = false;
    auto* am = qobject_cast<QAbstractItemModel*>(again.audit());
    for (int i = 0; i < am->rowCount(); ++i) if (am->data(am->index(i, 0), AuditModel::ActionRole).toString() == "session.reopened") reopened = true;
    QVERIFY(reopened);                                  // reopening is itself audited
    QVERIFY(again.auditIntact());
  }
  void restoredSessionWithoutSourceIsReadOnly() {
    QString id;
    QString tmpImg = tmp_.filePath("gone.img");
    writeFile(tmpImg, disk_.img);
    {
      Backend b;
      QVERIFY(b.openImage(QUrl::fromLocalFile(tmpImg)));
      QSignalSpy done(&b, &Backend::scanFinished);
      b.startScan({});
      QVERIFY(done.wait(15000));
      id = b.sessionId();
    }
    QVERIFY(QFile::remove(tmpImg));
    Backend again;
    QVERIFY(again.restoreSession(id));
    QVERIFY(!again.hasSource());
    QVERIFY(again.restored());
    QVERIFY(again.totalCount() > 0);                    // findings can still be reviewed and reported
    again.findingsModel().setSelected({0}, true);
    QTemporaryDir out;
    again.exportSelected(QUrl::fromLocalFile(out.path()));
    QVERIFY(!again.errorText().isEmpty());              // but nothing can be recovered without the source
    QVERIFY(QDir(out.path()).isEmpty());
  }
  void forensicModeRequiresAttributionAndAuditsEverything() {
    Backend b;
    QVERIFY(!b.setMode("forensic", "", "CASE-1", ""));
    QVERIFY(!b.errorText().isEmpty());
    QVERIFY(!b.setMode("forensic", "Dana", "", ""));
    QCOMPARE(b.mode(), QString("recovery"));
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    auto recoveryId = b.sessionId();
    QVERIFY(b.setMode("forensic", "Dana Examiner", "CASE-1", "EV-7"));
    QCOMPARE(b.mode(), QString("forensic"));
    QVERIFY(b.sessionId() != recoveryId);               // a session's mode never changes: new session for the new mode
    QCOMPARE(b.sessionInfo().value("mode").toString(), QString("forensic"));
    QCOMPARE(b.sessionInfo().value("caseId").toString(), QString("CASE-1"));
    QVERIFY(b.sessionInfo().value("locked").toBool());  // forensic evidence is retention-locked by default
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    // the examined image is hashed before and after: integrity is recorded as a system-observed fact
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    bool integrityOk = false;
    QString startedActor;
    for (int i = 0; i < am->rowCount(); ++i) {
      auto idx = am->index(i, 0);
      if (am->data(idx, AuditModel::ActionRole).toString() == "source.integrity") {
        integrityOk = am->data(idx, AuditModel::ResultRole).toString() == "ok";
        QCOMPARE(am->data(idx, AuditModel::OriginRole).toString(), QString("system"));
      }
      if (am->data(idx, AuditModel::ActionRole).toString() == "scan.started") {
        startedActor = am->data(idx, AuditModel::ActorRole).toString();
        QCOMPARE(am->data(idx, AuditModel::OriginRole).toString(), QString("user"));
      }
    }
    QVERIFY(integrityOk);
    QCOMPARE(startedActor, QString("Dana Examiner"));   // user actions are attributed to the examiner
    QCOMPARE(b.sessionInfo().value("sourceSha256").toString().size(), 64);
  }
  void notesRetentionAndDeletionRules() {
    Backend b;
    QVERIFY(b.setMode("forensic", "Dana", "CASE-2", ""));
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    auto forensicId = b.sessionId();
    QVERIFY(b.addNote("sealed bag 4471"));
    QVERIFY(b.sessionInfo().value("notes").toString().contains("sealed bag 4471"));
    QVERIFY(!b.deleteSession(forensicId).isEmpty());    // locked: refused with a reason
    QVERIFY(b.setRetentionLock(false));
    QVERIFY(b.deleteSession(forensicId).isEmpty());     // allowed only after an explicit, audited unlock
    QVERIFY(qobject_cast<QAbstractItemModel*>(b.sessions())->rowCount() >= 1);
    // ordinary sessions can be deleted directly
    QVERIFY(b.setMode("recovery", "", "", ""));
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    auto id = b.sessionId();
    QVERIFY(b.deleteSession(id).isEmpty());
    QVERIFY(b.sessionInfo().isEmpty() || b.sessionInfo().value("id").toString() != id);
  }
  void reportsAreWrittenOnceAndAudited() {
    Backend b;
    QVERIFY(b.setMode("forensic", "Dana", "CASE-3", "EV-9"));
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    auto pv = b.reportPreview();
    QVERIFY(pv.value("chainIntact").toBool());
    QCOMPARE(pv.value("findings").toInt(), b.totalCount());
    QTemporaryDir out;
    for (QString fmt : {"pdf", "json", "csv"}) {
      auto res = b.exportReport(fmt, QUrl::fromLocalFile(out.filePath("report." + fmt)));
      QVERIFY2(res.value("ok").toBool(), qPrintable(res.value("error").toString()));
      QCOMPARE(res.value("sha256").toString().size(), 64);
      QFile f(out.filePath("report." + fmt));
      QVERIFY(f.open(QIODevice::ReadOnly));
      auto head = f.read(9);
      if (fmt == "pdf") QVERIFY(head.startsWith("%PDF-1.4"));
      if (fmt == "json") QVERIFY(head.startsWith("{"));
      if (fmt == "csv") QVERIFY(head.startsWith("id,method"));
    }
    QVERIFY(!b.exportReport("pdf", QUrl::fromLocalFile(out.filePath("report.pdf"))).value("ok").toBool());   // never overwrites
    QVERIFY(!b.exportReport("docx", QUrl::fromLocalFile(out.filePath("report.docx"))).value("ok").toBool());
    int generated = 0;
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    for (int i = 0; i < am->rowCount(); ++i)
      if (am->data(am->index(i, 0), AuditModel::ActionRole).toString() == "report.generated") {
        ++generated;
        QVERIFY(am->data(am->index(i, 0), AuditModel::DetailsRole).toString().contains("sha256="));
      }
    QCOMPARE(generated, 3);                              // each report records its own hash in the trail
    QVERIFY(b.auditIntact());
  }
  void exportIsRecordedInTheSession() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::scanFinished);
    b.startScan({});
    QVERIFY(done.wait(15000));
    b.findingsProxy().setText("lost file");
    b.selectVisible(true);
    QTemporaryDir out;
    QSignalSpy ex(&b, &Backend::exportFinished);
    b.exportSelected(QUrl::fromLocalFile(out.path()));
    QVERIFY(ex.wait(15000));
    QCOMPARE(b.sessionInfo().value("exports").toInt(), 1);
    bool completed = false;
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    for (int i = 0; i < am->rowCount(); ++i) if (am->data(am->index(i, 0), AuditModel::ActionRole).toString() == "export.completed") completed = true;
    QVERIFY(completed);
  }
  void acquisitionIsRecordedWithHashesInTheSession() {
    Backend b;
    QVERIFY(b.openImage(QUrl::fromLocalFile(imagePath_)));
    QSignalSpy done(&b, &Backend::acquisitionFinished);
    b.startAcquisition(QUrl::fromLocalFile(tmp_.filePath("acq_recorded.img")));
    QVERIFY(done.wait(15000));
    QCOMPARE(b.sessionInfo().value("acquisitions").toInt(), 1);
    QString hashInAudit;
    auto* am = qobject_cast<QAbstractItemModel*>(b.audit());
    for (int i = 0; i < am->rowCount(); ++i)
      if (am->data(am->index(i, 0), AuditModel::ActionRole).toString() == "acquisition.finished") hashInAudit = am->data(am->index(i, 0), AuditModel::DetailsRole).toString();
    QVERIFY(hashInAudit.contains(b.acqHash()));
  }
};

QTEST_MAIN(BackendTests)
#include "test_backend.moc"
