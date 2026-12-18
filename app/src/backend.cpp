#include "backend.h"
#include "recoverx/exporter.hpp"
#include "recoverx/sha256.hpp"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>

namespace {
// Honour RECOVERX_SETTINGS_FILE so automated tests never read or write the user's real settings.
QSettings makeSettings() {
  const auto f = qEnvironmentVariable("RECOVERX_SETTINGS_FILE");
  return f.isEmpty() ? QSettings("RecoverX", "RecoverX") : QSettings(f, QSettings::IniFormat);
}
QString q(const std::string& s) { return QString::fromStdString(s); }
std::string s8(const QString& s) { return s.toStdString(); }
QString localPath(const QUrl& u) { return u.isLocalFile() ? u.toLocalFile() : u.toString(); }
}  // namespace

Backend::Backend(QObject* parent) : QObject(parent), devices_(this), partitions_(this), findings_(this), proxy_(this) {
  proxy_.setSourceModel(&findings_);
  connect(&findings_, &FindingsModel::selectionChanged, this, &Backend::selectionChanged);
  loadSettings();
  dbPath_ = qEnvironmentVariable("RECOVERX_DB");
  if (dbPath_.isEmpty()) {
    auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    dbPath_ = QDir(dir).filePath("recoverx.db");
  }
  std::string err;
  store_ = rx::SessionStore::open(dbPath_.toStdString(), &err);
  if (!store_) setError(tr("Session history is unavailable: %1").arg(q(err)));
  refreshSessions();
  setStatus(tr("Open a disk image or choose a device to begin."));
}
Backend::~Backend() {
  cancel_ = true;
  job_.waitForFinished();
}

// ---------- settings (FR-SET-001: validated, persisted) ----------
void Backend::loadSettings() {
  QSettings s = makeSettings();
  theme_ = s.value("theme", "dark").toString() == "light" ? "light" : "dark";
  alignment_ = std::clamp(s.value("alignment", 512).toInt(), 1, 1 << 20);
  retries_ = std::clamp(s.value("retries", 2).toInt(), 0, 10);
  blockKiB_ = std::clamp(s.value("blockKiB", 1024).toInt(), 4, 65536);
  maxConsec_ = std::clamp(s.value("maxConsecutive", 0).toInt(), 0, 100000);
  healthyFirst_ = s.value("healthyFirst", true).toBool();
  sidebarCollapsed_ = s.value("sidebarCollapsed", false).toBool();
}
void Backend::saveSettings() const {
  QSettings s = makeSettings();
  s.setValue("theme", theme_);
  s.setValue("alignment", alignment_);
  s.setValue("retries", retries_);
  s.setValue("blockKiB", blockKiB_);
  s.setValue("maxConsecutive", maxConsec_);
  s.setValue("healthyFirst", healthyFirst_);
  s.setValue("sidebarCollapsed", sidebarCollapsed_);
}
void Backend::setTheme(const QString& t) {
  auto v = t == "light" ? QStringLiteral("light") : QStringLiteral("dark");
  if (v != theme_) { theme_ = v; saveSettings(); emit settingsChanged(); }
}
void Backend::setSidebarCollapsed(bool v) { if (v != sidebarCollapsed_) { sidebarCollapsed_ = v; saveSettings(); emit settingsChanged(); } }
void Backend::setAlignment(int v) { v = std::clamp(v, 1, 1 << 20); if (v != alignment_) { alignment_ = v; saveSettings(); emit settingsChanged(); } }
void Backend::setRetries(int v) { v = std::clamp(v, 0, 10); if (v != retries_) { retries_ = v; saveSettings(); emit settingsChanged(); } }
void Backend::setHealthyFirst(bool v) { if (v != healthyFirst_) { healthyFirst_ = v; saveSettings(); emit settingsChanged(); } }
void Backend::setBlockSizeKiB(int v) { v = std::clamp(v, 4, 65536); if (v != blockKiB_) { blockKiB_ = v; saveSettings(); emit settingsChanged(); } }
void Backend::setMaxConsecutive(int v) { v = std::clamp(v, 0, 100000); if (v != maxConsec_) { maxConsec_ = v; saveSettings(); emit settingsChanged(); } }

// ---------- small state helpers ----------
void Backend::setBusy(bool b) { if (busy_ != b) { busy_ = b; emit busyChanged(); } }
void Backend::setPhase(const QString& p, double f) {
  bool c = false;
  if (phase_ != p) { phase_ = p; emit phaseChanged(); c = true; }
  if (std::abs(progress_ - f) > 0.002 || c) { progress_ = f; emit progressChanged(); }
}
void Backend::setStatus(const QString& s) { if (status_ != s) { status_ = s; emit statusTextChanged(); } }
void Backend::setError(const QString& e) { if (error_ != e) { error_ = e; emit errorTextChanged(); } }

// ---------- sources ----------
void Backend::refreshDevices() { devices_.setDevices(rx::enumerateDevices()); }

void Backend::setSource(rx::SourcePtr s, const QString& name, const QString& path, const QString& kind, const QStringList& warnings, bool newSession) {
  src_ = std::move(s);
  hexSrc_ = src_;
  srcName_ = name; srcPath_ = path; srcKind_ = kind; srcWarnings_ = warnings; hexRegionName_ = tr("Whole source");
  scanDone_ = false; summary_.clear(); scanWarnings_.clear();
  findings_.setFindings({});
  partScan_ = rx::scanPartitionTable(*src_);
  rx::annotateFilesystems(src_, partScan_);
  partitions_.setPartitions(partScan_.partitions);
  if (partScan_.partitions.empty()) {
    auto id = rx::identifyFilesystem(*src_);
    partSummary_ = id.type != rx::FsType::Unknown
                       ? tr("No partition table; the whole source looks like a %1 volume.").arg(q(rx::toString(id.type)))
                       : tr("No partition table was found. Use the lost-partition search to look for volumes.");
  } else {
    partSummary_ = tr("%1 partition table with %2 partition(s).").arg(q(rx::toString(partScan_.scheme))).arg(partScan_.partitions.size());
  }
  setError({});
  setStatus(tr("Source ready: %1").arg(name));
  restored_ = false;
  if (newSession) beginSession();
  emit sourceChanged(); emit summaryChanged(); emit selectionChanged(); emit hexRegionChanged(); emit sessionChanged();
}

bool Backend::openImage(const QUrl& url) {
  auto path = localPath(url);
  std::string err;
  auto s = rx::FileSource::open(s8(path), &err);
  if (!s) { setError(q(err)); return false; }
  auto d = rx::describeImageFile(s8(path));
  setSource(s, q(d.displayName), path, q(rx::toString(d.kind)), {});
  return true;
}

QStringList Backend::deviceWarnings(int row) const {
  QStringList w;
  if (const auto* d = devices_.at(row)) for (auto& x : rx::sourceWarnings(*d)) w << q(x);
  return w;
}

bool Backend::openDevice(int row, bool confirmed) {
  const auto* d = devices_.at(row);
  if (!d) { setError(tr("No device selected.")); return false; }
  // FR-DEV-006: no raw operation without explicit confirmation
  if (!confirmed) { setError(tr("Confirm the source before reading a raw device.")); return false; }
  rx::ErrorCode code = rx::ErrorCode::Ok;
  std::string why;
  auto s = rx::openRawSource(d->id, &code, &why);
  if (!s) { setError(q(why)); return false; }
  QStringList w;
  for (auto& x : rx::sourceWarnings(*d)) w << q(x);
  setSource(s, q(d->displayName), q(d->id), q(rx::toString(d->kind)), w);
  auditEvent(rx::Origin::User, "source.confirmed", q(d->id), "ok",
             tr("User confirmed read-only access to a raw %1. %2 warning(s) were shown.").arg(q(rx::toString(d->kind))).arg(w.size()));
  return true;
}

void Backend::closeSource() {
  src_.reset(); hexSrc_.reset();
  srcName_.clear(); srcPath_.clear(); srcKind_.clear(); srcWarnings_.clear(); partSummary_.clear();
  partitions_.setPartitions({});
  findings_.setFindings({});
  scanDone_ = false; summary_.clear();
  if (!sessionId_.isEmpty()) auditEvent(rx::Origin::User, "source.closed", srcPath_);
  sessionId_.clear(); restored_ = false;
  setStatus(tr("Open a disk image or choose a device to begin."));
  emit sourceChanged(); emit summaryChanged(); emit selectionChanged(); emit sessionChanged();
}

// ---------- scan ----------
void Backend::cancel() { cancel_ = true; setStatus(tr("Cancelling at the next safe point…")); }

void Backend::startScan(const QVariantMap& o) {
  if (!src_) { setError(tr("Choose a source first.")); return; }
  if (busy_) return;
  const bool imageSource = srcKind_ == QLatin1String("disk image") || srcKind_ == QLatin1String("partial disk image");
  // Forensic Mode: examine images, not live devices (acquisition first - technical safeguard, SRS 2.4)
  if (mode_ == QLatin1String("forensic") && !imageSource) {
    setError(tr("Forensic Mode examines an image, not the live device. Create an image first on the Acquisition page, then examine that image."));
    auditEvent(rx::Origin::System, "scan.refused", srcPath_, "denied", "forensic mode requires an image source");
    return;
  }
  rx::ScanOptions opt;
  opt.partitions = o.value("partitions", true).toBool();
  opt.filesystems = o.value("filesystems", true).toBool();
  opt.carving = o.value("carving", true).toBool();
  opt.lostPartitions = o.value("lost", false).toBool();
  opt.markDuplicateFiles = o.value("dups", false).toBool();
  opt.reconstruct = o.value("reconstruct", false).toBool() && opt.carving;
  opt.includeAllocated = o.value("allocated", true).toBool();
  opt.carve.alignment = std::uint32_t(alignment_);
  for (auto& t : o.value("types").toStringList()) opt.carve.types.insert(s8(t));
  opt.lost.stepBytes = std::max<std::uint64_t>(src_->sectorSize(), o.value("lostStep", 1 << 20).toULongLong());
  opt.cancel = &cancel_;
  cancel_ = false;
  setBusy(true); setError({}); setPhase(tr("Starting"), 0); setStatus(tr("Scanning (read-only)…"));
  const QString params = QStringLiteral("partitions=%1;filesystems=%2;carving=%3;lostPartitions=%4;allocated=%5;types=%6;alignment=%7;reconstructExperimental=%8")
                             .arg(opt.partitions).arg(opt.filesystems).arg(opt.carving).arg(opt.lostPartitions).arg(opt.includeAllocated)
                             .arg(o.value("types").toStringList().isEmpty() ? QStringLiteral("all") : o.value("types").toStringList().join(','))
                             .arg(alignment_).arg(opt.reconstruct);
  if (store_ && !sessionId_.isEmpty()) {
    jobId_ = store_->beginJob(s8(sessionId_), "scan", s8(params));
    store_->setStatus(s8(sessionId_), "scanning");
    auditEvent(rx::Origin::User, "scan.started", srcPath_, "ok", params);
  }
  const bool integrity = mode_ == QLatin1String("forensic") && srcKind_ == QLatin1String("disk image") && !srcPath_.isEmpty();
  const std::string path = s8(srcPath_);
  opt.progress = [this](const std::string& ph, double f) {
    auto now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastProgressMs_ < 50 && f < 1.0) return;
    lastProgressMs_ = now;
    QMetaObject::invokeMethod(this, [this, p = q(ph), f] { setPhase(p, f); }, Qt::QueuedConnection);
  };
  auto src = src_;
  job_ = QtConcurrent::run([this, src, opt, integrity, path]() mutable {
    // Forensic integrity check: the examined image must be byte-identical before and after the scan.
    std::string before, after;
    if (integrity) before = rx::hashFile(path);
    auto r = rx::scanSource(src, opt);
    if (integrity) after = rx::hashFile(path);
    QMetaObject::invokeMethod(this, [this, r = std::move(r), b = q(before), a = q(after), integrity]() mutable { finishScan(std::move(r), b, a, integrity); },
                              Qt::QueuedConnection);
  });
}

QVariantMap Backend::summarize(const std::vector<rx::Finding>& fs) const {
  int meta = 0, carved = 0, del = 0, alloc = 0, complete = 0, partial = 0, uncertain = 0;
  for (auto& f : fs) {
    (f.method == rx::Method::Metadata ? meta : carved)++;
    if (f.state == rx::FileState::Deleted) ++del;
    if (f.state == rx::FileState::Allocated) ++alloc;
    if (f.completeness == rx::Completeness::Complete) ++complete;
    if (f.completeness == rx::Completeness::Partial) ++partial;
    if (f.completeness == rx::Completeness::Uncertain) ++uncertain;
  }
  return {{"total", int(fs.size())}, {"metadata", meta}, {"carved", carved}, {"deleted", del}, {"allocated", alloc}, {"complete", complete},
          {"partial", partial}, {"uncertain", uncertain}, {"skippedRanges", 0}, {"filesystems", QStringList()}, {"cancelled", false}, {"lostPartitions", 0}};
}

void Backend::finishScan(rx::ScanResult r, const QString& hashBefore, const QString& hashAfter, bool integrityChecked) {
  setBusy(false);
  if (!r.partitionScan.partitions.empty() || !r.lostPartitions.empty()) {
    auto all = r.partitionScan.partitions;
    for (auto& l : r.lostPartitions) all.push_back(l);
    partitions_.setPartitions(all);
  }
  summary_ = summarize(r.findings);
  QStringList fsl, warn;
  for (auto& s : r.filesystemsAnalysed) fsl << q(s);
  for (auto& w : r.warnings) warn << q(w);
  summary_["filesystems"] = fsl; summary_["skippedRanges"] = int(r.skipped.size());
  summary_["cancelled"] = r.cancelled; summary_["lostPartitions"] = int(r.lostPartitions.size());
  scanWarnings_ = warn;
  scanDone_ = true;
  if (store_ && !sessionId_.isEmpty()) {
    const std::string sid = s8(sessionId_);
    store_->saveFindings(sid, r.findings);
    if (integrityChecked) {
      store_->setSource(sid, s8(srcPath_), src_ ? src_->size() : 0, s8(hashBefore));
      const bool same = hashBefore == hashAfter && !hashBefore.isEmpty();
      auditEvent(rx::Origin::System, "source.integrity", srcPath_, same ? "ok" : "CHANGED",
                 tr("SHA-256 before scan %1; after scan %2").arg(hashBefore, hashAfter));
      if (!same) setError(tr("WARNING: the source image changed while it was being examined. Do not rely on these results."));
    }
    const QString summaryText = tr("%1 finding(s): %2 from filesystem records, %3 carved; %4 not complete; %5 unreadable range(s) skipped")
                                    .arg(r.findings.size()).arg(summary_["metadata"].toInt()).arg(summary_["carved"].toInt())
                                    .arg(summary_["partial"].toInt() + summary_["uncertain"].toInt()).arg(r.skipped.size());
    if (jobId_) store_->finishJob(jobId_, r.cancelled ? "cancelled" : "completed", s8(summaryText));
    store_->setStatus(sid, r.cancelled ? "cancelled" : "completed");
    auditEvent(rx::Origin::System, r.cancelled ? "scan.cancelled" : "scan.finished", srcPath_, "ok", summaryText);
    if (!warn.isEmpty()) auditEvent(rx::Origin::System, "scan.warnings", srcPath_, "ok", warn.mid(0, 10).join(" | "));
    jobId_ = 0;
  }
  findings_.setFindings(std::move(r.findings));
  setStatus(r.cancelled ? tr("Scan cancelled. %1 item(s) found so far.").arg(totalCount()) : tr("Scan finished: %1 item(s) found.").arg(totalCount()));
  setPhase(r.cancelled ? tr("Cancelled") : tr("Done"), 1.0);
  refreshSessions();
  emit summaryChanged(); emit selectionChanged(); emit scanFinished(); emit sessionChanged();
}

// ---------- selection / results ----------
void Backend::selectVisible(bool on) { findings_.setSelected(proxy_.visibleSourceRows(), on); }
void Backend::toggle(int proxyRow) {
  int r = proxy_.sourceRow(proxyRow);
  if (r < 0) return;
  const auto* f = findings_.at(r);
  findings_.setSelected({r}, f && !findings_.selectedIds().contains(f->id));
}
void Backend::clearSelection() { findings_.clearSelection(); }
QStringList Backend::fileTypes() const {
  QSet<QString> t;
  for (auto& f : findings_.all()) if (!f.fileType.empty()) t.insert(q(f.fileType));
  auto l = QStringList(t.begin(), t.end());
  l.sort();
  return l;
}
QVariantMap Backend::finding(int proxyRow) const {
  int r = proxy_.sourceRow(proxyRow);
  QVariantMap m;
  if (r < 0) return m;
  auto idx = findings_.index(r);
  const auto names = findings_.roleNames();
  for (auto it = names.begin(); it != names.end(); ++it) m[QString::fromUtf8(it.value())] = findings_.data(idx, it.key());
  return m;
}
QVariantMap Backend::preview(int proxyRow) {
  QVariantMap m;
  int r = proxy_.sourceRow(proxyRow);
  const auto* f = findings_.at(r);
  if (!f || !src_) return m;
  auto p = rx::previewFinding(*src_, *f);  // inert: reads bytes only, never executes or renders active content
  m = {{"kind", q(p.kind)}, {"summary", q(p.summary)}, {"width", p.width}, {"height", p.height}, {"hex", q(p.hexHead)}, {"text", q(p.textHead)}, {"partial", p.partial}};
  return m;
}

QVariantMap Backend::checkDestination(const QUrl& dir) const {
  auto d = rx::checkDestination(s8(localPath(dir)), src_ ? src_->identity() : std::string(), findings_.selectedBytes());
  QStringList w;
  for (auto& x : d.warnings) w << q(x);
  return {{"ok", d.ok}, {"error", q(d.error)}, {"warnings", w}};
}

void Backend::exportSelected(const QUrl& dir) {
  if (busy_) return;
  if (!src_) { setError(tr("Open the original source again to recover files from this saved session.")); return; }
  auto ids = findings_.selectedIds();
  if (ids.isEmpty()) { setError(tr("Select at least one item to recover.")); return; }
  std::set<std::uint64_t> sel;
  for (auto id : ids) sel.insert(id);
  rx::ExportOptions eo;
  eo.destDir = s8(localPath(dir));
  eo.sourceIdentity = src_->identity();
  eo.cancel = &cancel_;
  auto findings = findings_.all();
  auto src = src_;
  QString folder = localPath(dir);
  cancel_ = false;
  setBusy(true); setError({}); setPhase(tr("Recovering"), 0); setStatus(tr("Writing recovered files to the destination…"));
  auditEvent(rx::Origin::User, "export.started", folder, "ok", tr("%1 item(s), %2").arg(sel.size()).arg(humanSize(findings_.selectedBytes())));
  job_ = QtConcurrent::run([this, src, findings, sel, eo, folder]() mutable {
    auto rep = rx::exportFindings(*src, findings, sel, eo);
    QMetaObject::invokeMethod(this, [this, rep, folder]() {
      setBusy(false);
      int ok = 0, failed = 0, notComplete = 0;
      QStringList errs;
      for (auto& r : rep.records) {
        if (r.ok) { ++ok; if (r.validation != "complete") ++notComplete; }
        else { ++failed; errs << q(r.error); }
        if (store_ && !sessionId_.isEmpty()) store_->recordExport(s8(sessionId_), s8(folder), r);
      }
      QVariantMap res{{"ok", rep.ok}, {"error", q(rep.error)}, {"written", ok}, {"failed", failed}, {"notComplete", notComplete},
                      {"manifest", q(rep.manifestPath)}, {"folder", folder}, {"errors", errs}};
      if (!rep.ok) setError(q(rep.error));
      auditEvent(rx::Origin::System, rep.ok ? "export.completed" : "export.refused", folder, rep.ok ? "ok" : "denied",
                 rep.ok ? tr("%1 written, %2 not complete, %3 failed; manifest %4").arg(ok).arg(notComplete).arg(failed).arg(q(rep.manifestPath)) : q(rep.error));
      setStatus(rep.ok ? tr("Recovered %1 file(s). %2 not complete, %3 failed.").arg(ok).arg(notComplete).arg(failed) : tr("Recovery refused: %1").arg(q(rep.error)));
      setPhase(tr("Done"), 1.0);
      emit exportFinished(res);
      emit sessionChanged();
    }, Qt::QueuedConnection);
  });
}

// ---------- acquisition ----------
void Backend::startAcquisition(const QUrl& imageFile) {
  if (!src_ || busy_ || acqRunning_) return;
  auto path = localPath(imageFile);
  rx::AcquireOptions o;
  o.source = src_;
  o.imagePath = s8(path);
  o.blockSize = std::uint32_t(blockKiB_) * 1024u;
  o.retry.maxRetries = std::uint32_t(retries_);
  o.healthyFirst = healthyFirst_;
  o.maxConsecutiveFailures = std::uint32_t(maxConsec_);
  o.resume = true;
  o.cancel = &cancel_;
  auto t0 = std::make_shared<QElapsedTimer>();
  t0->start();
  auto last = std::make_shared<std::atomic<qint64>>(0);
  o.progress = [this, t0, last](std::uint64_t done, std::uint64_t total) {
    auto ms = t0->elapsed();
    if (ms - last->load() < 80 && done < total) return;
    last->store(ms);
    double sp = ms > 0 ? double(done) / (1024.0 * 1024.0) / (double(ms) / 1000.0) : 0;
    QMetaObject::invokeMethod(this, [this, done, total, sp] {
      acqProgress_ = total ? double(done) / double(total) : 0;
      acqAcquired_ = humanSize(done);
      acqSpeed_ = QStringLiteral("%1 MiB/s").arg(sp, 0, 'f', 1);
      emit acqChanged();
    }, Qt::QueuedConnection);
  };
  cancel_ = false;
  auditEvent(rx::Origin::User, "acquisition.started", srcPath_, "ok",
             tr("image=%1; block=%2 KiB; retries=%3; healthyFirst=%4; stopAfter=%5").arg(path).arg(blockKiB_).arg(retries_).arg(healthyFirst_).arg(maxConsec_));
  acqRunning_ = true; acqProgress_ = 0; acqStatus_ = tr("Running"); acqHash_.clear(); acqMessages_.clear(); acqImage_ = path;
  setError({});
  emit acqChanged();
  setBusy(true);
  setPhase(tr("Imaging"), 0);
  job_ = QtConcurrent::run([this, o]() mutable {
    auto rep = rx::acquire(o);
    QMetaObject::invokeMethod(this, [this, rep]() {
      lastAcq_ = rep;
      if (store_ && !sessionId_.isEmpty()) {
        const QString settings = tr("block %1 KiB, retries %2, healthy-first %3, stop-after %4").arg(blockKiB_).arg(retries_).arg(healthyFirst_).arg(maxConsec_);
        store_->recordAcquisition(s8(sessionId_), rep, s8(acqImage_), s8(acqImage_ + ".rxmap"), s8(settings));
        store_->setStatus(s8(sessionId_), rep.status == rx::AcqStatus::Complete ? "completed" : rep.status == rx::AcqStatus::CompleteWithErrors ? "completed_with_errors"
                                                                                 : rep.status == rx::AcqStatus::Cancelled ? "cancelled" : rep.status == rx::AcqStatus::Interrupted ? "interrupted" : "failed");
        auditEvent(rx::Origin::System, "acquisition.finished", acqImage_, rep.status == rx::AcqStatus::Failed ? "error" : "ok",
                   tr("status=%1; acquired=%2 B; unreadable=%3 B; retries=%4; sha256=%5").arg(q(rx::toString(rep.status))).arg(rep.bytesAcquired).arg(rep.bytesUnreadable)
                       .arg(rep.totalRetries).arg(q(rep.imageSha256)));
        refreshSessions();
      }
      acqRunning_ = false;
      setBusy(false);
      acqStatus_ = q(rx::toString(rep.status));
      acqAcquired_ = humanSize(rep.bytesAcquired);
      acqUnreadable_ = humanSize(rep.bytesUnreadable);
      acqRetriesUsed_ = int(rep.totalRetries);
      acqHash_ = q(rep.imageSha256);
      if (rep.status == rx::AcqStatus::Complete) acqProgress_ = 1.0;
      acqMessages_.clear();
      if (!rep.error.empty()) { acqMessages_ << q(rep.error); setError(q(rep.error)); }
      for (auto& w : rep.warnings) acqMessages_ << q(w);
      for (size_t i = 0; i < rep.events.size() && i < 50; ++i) {
        auto& e = rep.events[i];
        acqMessages_ << tr("offset %1 length %2: %3 (%4 retries)").arg(rep.rangeBegin + e.offset).arg(e.length).arg(q(rx::toString(e.code))).arg(e.retries);
      }
      setStatus(tr("Acquisition %1.").arg(acqStatus_));
      setPhase(tr("Done"), 1.0);
      emit acqChanged();
      emit acquisitionFinished();
    }, Qt::QueuedConnection);
  });
}

void Backend::verifyAcquired() {
  if (acqImage_.isEmpty() || acqHash_.isEmpty()) return;
  std::string actual;
  bool ok = rx::verifyImage(s8(acqImage_), s8(acqHash_), &actual);
  acqMessages_.prepend(ok ? tr("Verification passed: re-reading the image matches SHA-256 %1.").arg(acqHash_.left(16) + QStringLiteral("…"))
                          : tr("VERIFICATION FAILED: the image hash is now %1.").arg(q(actual)));
  emit acqChanged();
}

bool Backend::useAcquiredImage() {
  if (acqImage_.isEmpty()) return false;
  auto mapPath = acqImage_ + ".rxmap";
  if (lastAcq_.bytesUnreadable || lastAcq_.bytesPending) {  // partial image: missing ranges must stay missing
    std::string err;
    auto p = rx::PartialImageSource::open(s8(acqImage_), s8(mapPath), &err);
    if (!p) { setError(q(err)); return false; }
    setSource(p, QFileInfo(acqImage_).fileName(), acqImage_, tr("partial disk image"),
              {tr("This image has unreadable ranges. They are reported as missing, never as zeros.")});
    return true;
  }
  return openImage(QUrl::fromLocalFile(acqImage_));
}

// ---------- hex viewer ----------
void Backend::setHexRegion(int row) {
  if (!src_) return;
  const auto* p = partitions_.at(row);
  if (row < 0 || !p || !p->lengthByte) {
    hexSrc_ = src_;
    hexRegionName_ = tr("Whole source");
  } else {
    auto r = rx::BoundedRegion::make(src_, p->startByte, p->lengthByte);
    if (r) { hexSrc_ = r; hexRegionName_ = tr("Partition %1 (%2)").arg(p->index).arg(q(rx::toString(p->fs))); }
  }
  emit hexRegionChanged();
}

QVariantList Backend::hexRows(quint64 offset, int rows) {
  QVariantList out;
  if (!hexSrc_) return out;
  const int per = 16;
  quint64 size = hexSrc_->size();
  offset -= offset % per;
  for (int r = 0; r < rows; ++r) {
    quint64 off = offset + quint64(r) * per;
    if (off >= size) break;
    std::size_t n = std::size_t(std::min<quint64>(per, size - off));
    rx::Bytes b(n);
    auto rr = hexSrc_->read(off, rx::MutByteSpan(b.data(), n));
    QString hex, asc;
    for (std::size_t i = 0; i < std::size_t(per); ++i) {
      if (i >= n) { hex += QStringLiteral("   "); asc += ' '; continue; }
      if (i < rr.bytes) {
        hex += QStringLiteral("%1 ").arg(b[i], 2, 16, QLatin1Char('0'));
        asc += (b[i] >= 32 && b[i] < 127) ? QChar(b[i]) : QChar('.');
      } else {
        hex += QStringLiteral("?? ");  // unreadable/missing bytes are shown as such, never as zeros
        asc += '?';
      }
      if (i == 7) hex += ' ';
    }
    out.push_back(QVariantMap{{"offset", QStringLiteral("%1").arg(off, 10, 16, QLatin1Char('0'))}, {"hex", hex}, {"ascii", asc}, {"ok", rr.ok()}});
  }
  return out;
}

qint64 Backend::searchBytes(const QString& pattern, bool ascii, quint64 from) {
  if (!hexSrc_ || pattern.isEmpty()) return -1;
  rx::Bytes pat;
  if (ascii) {
    auto u = pattern.toUtf8();
    pat.assign(u.begin(), u.end());
  } else {
    auto h = pattern;
    h.remove(' ');
    auto b = rx::fromHex(s8(h));
    if (!b || b->empty()) { setError(tr("Enter hexadecimal bytes such as 4D 5A 90.")); return -1; }
    pat = *b;
  }
  setError({});
  const quint64 size = hexSrc_->size(), limit = std::min<quint64>(size, from + (64ull << 20));
  rx::Bytes buf(1 << 20);
  for (quint64 pos = from; pos < limit;) {
    std::size_t n = std::size_t(std::min<quint64>(buf.size(), size - pos));
    auto r = hexSrc_->read(pos, rx::MutByteSpan(buf.data(), n));
    if (r.bytes >= pat.size()) {
      auto end = buf.begin() + std::ptrdiff_t(r.bytes);
      auto it = std::search(buf.begin(), end, pat.begin(), pat.end());
      if (it != end) return qint64(pos + quint64(it - buf.begin()));
    }
    std::size_t adv = r.bytes ? r.bytes : std::max<std::size_t>(hexSrc_->sectorSize(), 512);
    if (pos + adv >= size) break;
    pos += adv > pat.size() ? adv - (pat.size() - 1) : adv;
  }
  setStatus(tr("Pattern not found in the next 64 MiB."));
  return -1;
}

QVariantList Backend::supportMatrix() const {
  auto row = [](const QString& a, const QString& b, const QString& c, const QString& d) {
    return QVariantMap{{"area", a}, {"item", b}, {"support", c}, {"notes", d}};
  };
  return {
      row("Partitioning", "MBR (incl. extended/logical)", "Full", "Overlap and out-of-bounds entries are flagged"),
      row("Partitioning", "GPT", "Full", "CRC32 validated; falls back to the backup table"),
      row("Filesystem", "FAT32", "Metadata recovery", "Allocated and deleted files, long names, deleted folders. Deleted data assumes contiguous layout"),
      row("Filesystem", "exFAT", "Identification only", "Carving works; metadata recovery not implemented"),
      row("Filesystem", "NTFS", "Identification only", "Carving works; metadata recovery not implemented"),
      row("Filesystem", "ext2/3/4", "Identification only", "Carving works; metadata recovery not implemented"),
      row("Carving", "JPEG, PNG, PDF", "Validated", "Structure checks; truncated files are marked partial"),
      row("Carving", "ZIP, DOCX, XLSX, PPTX", "Validated", "End-of-central-directory consistency check"),
      row("Carving", "MP4", "Validated", "Box structure walk; needs moov and mdat to be complete"),
      row("Images", "Raw / dd", "Read and write", "Resumable, with an acquisition map of unreadable ranges"),
      row("Images", "E01 / EWF", "Not supported", "Planned as an optional adapter"),
      row("Limits", "SSD TRIM, overwritten data", "Not recoverable", "Deleted data may no longer exist"),
      row("Limits", "Encrypted volumes", "Not supported", "RecoverX never bypasses encryption"),
  };
}

void Backend::openFolder(const QString& path) const {
  QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath()));
}


// =====================================================================================
// Sessions, forensic mode, audit trail and reports
// =====================================================================================
QString Backend::actor(rx::Origin o) const {
  if (o == rx::Origin::User) return operator_.isEmpty() ? QStringLiteral("user") : operator_;
  return QStringLiteral("system");
}

void Backend::auditEvent(rx::Origin origin, const QString& action, const QString& object, const QString& result, const QString& details) {
  if (!store_ || sessionId_.isEmpty()) return;
  store_->audit(s8(sessionId_), s8(actor(origin)), origin, s8(action), s8(object), s8(result), s8(details));
  if (viewId_ == sessionId_) loadView(sessionId_);
}

void Backend::beginSession() {
  if (!store_ || !src_) return;
  const auto m = mode_ == QLatin1String("forensic") ? rx::SessionMode::Forensic : rx::SessionMode::Recovery;
  sessionId_ = q(store_->createSession(m, s8(srcName_), s8(operator_), s8(caseId_), s8(evidenceId_)));
  if (sessionId_.isEmpty()) return;
  store_->setSource(s8(sessionId_), src_->identity(), src_->size());
  auditEvent(rx::Origin::System, "source.opened", srcPath_, "ok",
             tr("%1; %2; %3 sector(s) of %4 B").arg(srcKind_, humanSize(src_->size())).arg(src_->size() / std::max<std::uint32_t>(1, src_->sectorSize())).arg(src_->sectorSize()));
  viewId_ = sessionId_;
  refreshSessions();
  loadView(sessionId_);
}

bool Backend::setMode(const QString& m, const QString& op, const QString& caseId, const QString& evidenceId) {
  const bool forensic = m == QLatin1String("forensic");
  if (forensic && (op.trimmed().isEmpty() || caseId.trimmed().isEmpty())) {
    setError(tr("Forensic Mode needs the examiner name and a case identifier so every action can be attributed."));
    return false;
  }
  const QString before = mode_;
  mode_ = forensic ? QStringLiteral("forensic") : QStringLiteral("recovery");
  operator_ = op.trimmed(); caseId_ = caseId.trimmed(); evidenceId_ = evidenceId.trimmed();
  if (!forensic) { operator_.clear(); caseId_.clear(); evidenceId_.clear(); }
  setError({});
  if (store_ && !sessionId_.isEmpty() && before != mode_) auditEvent(rx::Origin::User, "mode.changed", before + " -> " + mode_);
  // a session's mode never changes after creation: continue the work in a new session of the new mode
  if (src_ && before != mode_) beginSession();
  emit modeChanged(); emit sessionChanged();
  return true;
}

void Backend::refreshSessions() { if (store_) sessions_.setSessions(store_->sessions()); }

void Backend::loadView(const QString& id) {
  viewId_ = id;
  if (!store_) return;
  auto info = store_->session(s8(id));
  QVariantMap m;
  if (info) {
    m = {{"id", q(info->id)}, {"title", q(info->title)}, {"mode", q(rx::toString(info->mode))}, {"status", q(info->status)}, {"created", q(info->createdAt)},
         {"updated", q(info->updatedAt)}, {"operatorName", q(info->operatorName)}, {"caseId", q(info->caseId)}, {"evidenceId", q(info->evidenceId)},
         {"notes", q(info->notes)}, {"source", q(info->sourceIdentity)}, {"sourceSize", humanSize(info->sourceSize)}, {"sourceSha256", q(info->sourceSha256)},
         {"locked", info->retentionLock}, {"engine", q(info->engineVersion)},
         {"findings", int(store_->loadFindings(s8(id)).size())}, {"exports", int(store_->exports(s8(id)).size())},
         {"acquisitions", int(store_->acquisitions(s8(id)).size())}, {"jobs", int(store_->jobs(s8(id)).size())}};
  }
  viewInfo_ = m;
  audit_.setEvents(store_->auditTrail(s8(id)));
  auditBrokenAt_ = store_->verifyAuditChain(s8(id));
  emit sessionChanged();
}

void Backend::selectSession(const QString& id) { loadView(id); }

bool Backend::restoreSession(const QString& id) {
  if (!store_) return false;
  auto info = store_->session(s8(id));
  if (!info) { setError(tr("That session no longer exists.")); return false; }
  if (busy_) return false;
  sessionId_ = id; viewId_ = id;
  auto fs = store_->loadFindings(s8(id));
  summary_ = summarize(fs);
  scanDone_ = !fs.empty() || info->status != "open";
  scanWarnings_.clear();
  findings_.setFindings(std::move(fs));
  // Reattach the original source when it is a file that still exists. Raw devices are never reopened automatically.
  restored_ = true;
  QFileInfo fi(q(info->sourceIdentity));
  if (!info->sourceIdentity.empty() && fi.isFile()) {
    std::string err;
    if (auto s = rx::FileSource::open(info->sourceIdentity, &err)) {
      setSource(s, fi.fileName(), q(info->sourceIdentity), tr("disk image"), {}, /*newSession=*/false);
      scanDone_ = true;
      findings_.setFindings(store_->loadFindings(s8(id)));
      summary_ = summarize(findings_.all());
      restored_ = false;
    }
  }
  auditEvent(rx::Origin::User, "session.reopened", id, "ok", restored_ ? tr("opened for review without the original source") : tr("source reattached"));
  setStatus(tr("Session %1 restored: %2 item(s).").arg(id).arg(totalCount()));
  loadView(id);
  emit sourceChanged(); emit summaryChanged(); emit selectionChanged(); emit sessionChanged();
  return true;
}

bool Backend::addNote(const QString& text) {
  const QString id = viewId_.isEmpty() ? sessionId_ : viewId_;
  if (!store_ || id.isEmpty() || text.trimmed().isEmpty()) return false;
  bool ok = store_->addNote(s8(id), s8(text.trimmed()), s8(operator_.isEmpty() ? QStringLiteral("user") : operator_));
  loadView(id);
  return ok;
}

bool Backend::setRetentionLock(bool locked) {
  const QString id = viewId_.isEmpty() ? sessionId_ : viewId_;
  if (!store_ || id.isEmpty()) return false;
  bool ok = store_->setRetentionLock(s8(id), locked, s8(operator_.isEmpty() ? QStringLiteral("user") : operator_));
  refreshSessions(); loadView(id);
  return ok;
}

QString Backend::deleteSession(const QString& id) {
  if (!store_) return tr("Session history is unavailable.");
  std::string err;
  if (!store_->deleteSession(s8(id), &err)) return q(err);
  if (sessionId_ == id) sessionId_.clear();
  if (viewId_ == id) { viewId_.clear(); viewInfo_.clear(); audit_.setEvents({}); auditBrokenAt_ = 0; }
  refreshSessions();
  emit sessionChanged();
  return {};
}

QVariantMap Backend::reportPreview() {
  const QString id = viewId_.isEmpty() ? sessionId_ : viewId_;
  QVariantMap m;
  if (!store_ || id.isEmpty()) return m;
  auto d = rx::collectReport(*store_, s8(id));
  if (!d) return m;
  return {{"id", id}, {"mode", q(rx::toString(d->session.mode))}, {"status", q(d->session.status)}, {"findings", int(d->findings.size())},
          {"exports", int(d->exports.size())}, {"acquisitions", int(d->acquisitions.size())}, {"jobs", int(d->jobs.size())},
          {"auditEvents", int(d->audit.size())}, {"chainIntact", d->auditBrokenAt == 0}, {"operatorName", q(d->session.operatorName)}, {"caseId", q(d->session.caseId)}};
}

QVariantMap Backend::exportReport(const QString& format, const QUrl& file) {
  const QString id = viewId_.isEmpty() ? sessionId_ : viewId_;
  QVariantMap res{{"ok", false}};
  if (!store_ || id.isEmpty()) { res["error"] = tr("There is no session to report on yet."); return res; }
  auto d = rx::collectReport(*store_, s8(id));
  if (!d) { res["error"] = tr("That session no longer exists."); return res; }
  std::string bytes;
  const QString f = format.toLower();
  if (f == QLatin1String("pdf")) bytes = rx::reportToPdf(*d);
  else if (f == QLatin1String("json")) bytes = rx::reportToJson(*d);
  else if (f == QLatin1String("csv")) bytes = rx::findingsToCsv(d->findings);
  else { res["error"] = tr("Unknown report format."); return res; }
  const QString path = localPath(file);
  std::string err;
  if (!rx::writeFileExclusive(s8(path), bytes, &err)) { res["error"] = q(err); setError(q(err)); return res; }
  const auto hash = rx::Sha256::hashHex(rx::ByteSpan(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
  const QString prev = sessionId_;
  sessionId_ = id;            // the event belongs to the session being reported on
  auditEvent(rx::Origin::System, "report.generated", path, "ok", tr("format=%1; %2 bytes; sha256=%3").arg(f).arg(bytes.size()).arg(q(hash)));
  sessionId_ = prev;
  res = {{"ok", true}, {"path", path}, {"bytes", qulonglong(bytes.size())}, {"sha256", q(hash)}, {"format", f}};
  setStatus(tr("Report saved: %1").arg(path));
  loadView(id);
  return res;
}
