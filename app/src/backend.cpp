#include "backend.h"
#include "recoverx/exporter.hpp"
#include "recoverx/sha256.hpp"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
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
}
void Backend::saveSettings() const {
  QSettings s = makeSettings();
  s.setValue("theme", theme_);
  s.setValue("alignment", alignment_);
  s.setValue("retries", retries_);
  s.setValue("blockKiB", blockKiB_);
  s.setValue("maxConsecutive", maxConsec_);
  s.setValue("healthyFirst", healthyFirst_);
}
void Backend::setTheme(const QString& t) {
  auto v = t == "light" ? QStringLiteral("light") : QStringLiteral("dark");
  if (v != theme_) { theme_ = v; saveSettings(); emit settingsChanged(); }
}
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

void Backend::setSource(rx::SourcePtr s, const QString& name, const QString& path, const QString& kind, const QStringList& warnings) {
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
  emit sourceChanged(); emit summaryChanged(); emit selectionChanged(); emit hexRegionChanged();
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
  return true;
}

void Backend::closeSource() {
  src_.reset(); hexSrc_.reset();
  srcName_.clear(); srcPath_.clear(); srcKind_.clear(); srcWarnings_.clear(); partSummary_.clear();
  partitions_.setPartitions({});
  findings_.setFindings({});
  scanDone_ = false; summary_.clear();
  setStatus(tr("Open a disk image or choose a device to begin."));
  emit sourceChanged(); emit summaryChanged(); emit selectionChanged();
}

// ---------- scan ----------
void Backend::cancel() { cancel_ = true; setStatus(tr("Cancelling at the next safe point…")); }

void Backend::startScan(const QVariantMap& o) {
  if (!src_) { setError(tr("Choose a source first.")); return; }
  if (busy_) return;
  rx::ScanOptions opt;
  opt.partitions = o.value("partitions", true).toBool();
  opt.filesystems = o.value("filesystems", true).toBool();
  opt.carving = o.value("carving", true).toBool();
  opt.lostPartitions = o.value("lost", false).toBool();
  opt.markDuplicateFiles = o.value("dups", false).toBool();
  opt.includeAllocated = o.value("allocated", true).toBool();
  opt.carve.alignment = std::uint32_t(alignment_);
  for (auto& t : o.value("types").toStringList()) opt.carve.types.insert(s8(t));
  opt.lost.stepBytes = std::max<std::uint64_t>(src_->sectorSize(), o.value("lostStep", 1 << 20).toULongLong());
  opt.cancel = &cancel_;
  cancel_ = false;
  setBusy(true); setError({}); setPhase(tr("Starting"), 0); setStatus(tr("Scanning (read-only)…"));
  opt.progress = [this](const std::string& ph, double f) {
    auto now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastProgressMs_ < 50 && f < 1.0) return;
    lastProgressMs_ = now;
    QMetaObject::invokeMethod(this, [this, p = q(ph), f] { setPhase(p, f); }, Qt::QueuedConnection);
  };
  auto src = src_;
  job_ = QtConcurrent::run([this, src, opt]() mutable {
    auto r = rx::scanSource(src, opt);
    QMetaObject::invokeMethod(this, [this, r = std::move(r)]() mutable { finishScan(std::move(r)); }, Qt::QueuedConnection);
  });
}

void Backend::finishScan(rx::ScanResult r) {
  setBusy(false);
  if (!r.partitionScan.partitions.empty() || !r.lostPartitions.empty()) {
    auto all = r.partitionScan.partitions;
    for (auto& l : r.lostPartitions) all.push_back(l);
    partitions_.setPartitions(all);
  }
  int meta = 0, carved = 0, del = 0, alloc = 0, complete = 0, partial = 0, uncertain = 0;
  for (auto& f : r.findings) {
    (f.method == rx::Method::Metadata ? meta : carved)++;
    if (f.state == rx::FileState::Deleted) ++del;
    if (f.state == rx::FileState::Allocated) ++alloc;
    if (f.completeness == rx::Completeness::Complete) ++complete;
    if (f.completeness == rx::Completeness::Partial) ++partial;
    if (f.completeness == rx::Completeness::Uncertain) ++uncertain;
  }
  QStringList fsl, warn;
  for (auto& s : r.filesystemsAnalysed) fsl << q(s);
  for (auto& w : r.warnings) warn << q(w);
  summary_ = {{"total", int(r.findings.size())}, {"metadata", meta}, {"carved", carved}, {"deleted", del}, {"allocated", alloc}, {"complete", complete},
              {"partial", partial}, {"uncertain", uncertain}, {"skippedRanges", int(r.skipped.size())}, {"filesystems", fsl},
              {"cancelled", r.cancelled}, {"lostPartitions", int(r.lostPartitions.size())}};
  scanWarnings_ = warn;
  scanDone_ = true;
  findings_.setFindings(std::move(r.findings));
  setStatus(r.cancelled ? tr("Scan cancelled. %1 item(s) found so far.").arg(totalCount()) : tr("Scan finished: %1 item(s) found.").arg(totalCount()));
  setPhase(r.cancelled ? tr("Cancelled") : tr("Done"), 1.0);
  emit summaryChanged(); emit selectionChanged(); emit scanFinished();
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
  if (!src_ || busy_) return;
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
  job_ = QtConcurrent::run([this, src, findings, sel, eo, folder]() mutable {
    auto rep = rx::exportFindings(*src, findings, sel, eo);
    QMetaObject::invokeMethod(this, [this, rep, folder]() {
      setBusy(false);
      int ok = 0, failed = 0, notComplete = 0;
      QStringList errs;
      for (auto& r : rep.records) {
        if (r.ok) { ++ok; if (r.validation != "complete") ++notComplete; }
        else { ++failed; errs << q(r.error); }
      }
      QVariantMap res{{"ok", rep.ok}, {"error", q(rep.error)}, {"written", ok}, {"failed", failed}, {"notComplete", notComplete},
                      {"manifest", q(rep.manifestPath)}, {"folder", folder}, {"errors", errs}};
      if (!rep.ok) setError(q(rep.error));
      setStatus(rep.ok ? tr("Recovered %1 file(s). %2 not complete, %3 failed.").arg(ok).arg(notComplete).arg(failed) : tr("Recovery refused: %1").arg(q(rep.error)));
      setPhase(tr("Done"), 1.0);
      emit exportFinished(res);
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
  acqRunning_ = true; acqProgress_ = 0; acqStatus_ = tr("Running"); acqHash_.clear(); acqMessages_.clear(); acqImage_ = path;
  setError({});
  emit acqChanged();
  setBusy(true);
  setPhase(tr("Imaging"), 0);
  job_ = QtConcurrent::run([this, o]() mutable {
    auto rep = rx::acquire(o);
    QMetaObject::invokeMethod(this, [this, rep]() {
      lastAcq_ = rep;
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
