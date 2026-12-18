#pragma once
#include "models.h"
#include "recoverx/acquisition.hpp"
#include "recoverx/report.hpp"
#include "recoverx/scan.hpp"
#include "recoverx/session.hpp"
#include "recoverx/version.hpp"
#include <QFuture>
#include <QObject>
#include <QSettings>
#include <QUrl>
#include <QVariantMap>
#include <atomic>

// Application service layer between QML and the Qt-free engine (SRS 4.1, 7.4). QML never touches device APIs.
class Backend : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
  Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
  Q_PROPERTY(bool hasSource READ hasSource NOTIFY sourceChanged)
  Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)
  Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY sourceChanged)
  Q_PROPERTY(QString sourceKind READ sourceKind NOTIFY sourceChanged)
  Q_PROPERTY(QString sourceSizeText READ sourceSizeText NOTIFY sourceChanged)
  Q_PROPERTY(QStringList sourceWarnings READ sourceWarnings NOTIFY sourceChanged)
  Q_PROPERTY(QString partitionSummary READ partitionSummary NOTIFY sourceChanged)
  Q_PROPERTY(bool scanDone READ scanDone NOTIFY summaryChanged)
  Q_PROPERTY(QVariantMap summary READ summary NOTIFY summaryChanged)
  Q_PROPERTY(QStringList scanWarnings READ scanWarnings NOTIFY summaryChanged)
  Q_PROPERTY(int totalCount READ totalCount NOTIFY summaryChanged)
  Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
  Q_PROPERTY(QString selectedBytesText READ selectedBytesText NOTIFY selectionChanged)
  Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY settingsChanged)
  Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY settingsChanged)
  Q_PROPERTY(int alignment READ alignment WRITE setAlignment NOTIFY settingsChanged)
  Q_PROPERTY(int retries READ retries WRITE setRetries NOTIFY settingsChanged)
  Q_PROPERTY(bool healthyFirst READ healthyFirst WRITE setHealthyFirst NOTIFY settingsChanged)
  Q_PROPERTY(int blockSizeKiB READ blockSizeKiB WRITE setBlockSizeKiB NOTIFY settingsChanged)
  Q_PROPERTY(int maxConsecutive READ maxConsecutive WRITE setMaxConsecutive NOTIFY settingsChanged)
  Q_PROPERTY(QString engineVersion READ engineVersion CONSTANT)
  Q_PROPERTY(QString signaturePack READ signaturePack CONSTANT)
  Q_PROPERTY(QObject* devices READ devices CONSTANT)
  Q_PROPERTY(QObject* partitions READ partitions CONSTANT)
  Q_PROPERTY(QObject* findings READ findings CONSTANT)
  // acquisition
  Q_PROPERTY(bool acqRunning READ acqRunning NOTIFY acqChanged)
  Q_PROPERTY(double acqProgress READ acqProgress NOTIFY acqChanged)
  Q_PROPERTY(QString acqAcquired READ acqAcquired NOTIFY acqChanged)
  Q_PROPERTY(QString acqUnreadable READ acqUnreadable NOTIFY acqChanged)
  Q_PROPERTY(QString acqSpeed READ acqSpeed NOTIFY acqChanged)
  Q_PROPERTY(QString acqStatus READ acqStatus NOTIFY acqChanged)
  Q_PROPERTY(QString acqHash READ acqHash NOTIFY acqChanged)
  Q_PROPERTY(QString acqImagePath READ acqImagePath NOTIFY acqChanged)
  Q_PROPERTY(QStringList acqMessages READ acqMessages NOTIFY acqChanged)
  Q_PROPERTY(int acqRetriesUsed READ acqRetriesUsed NOTIFY acqChanged)
  Q_PROPERTY(QString hexRegionName READ hexRegionName NOTIFY hexRegionChanged)
  // sessions / forensic workflow
  Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
  Q_PROPERTY(QString operatorName READ operatorName NOTIFY modeChanged)
  Q_PROPERTY(QString caseId READ caseId NOTIFY modeChanged)
  Q_PROPERTY(QString evidenceId READ evidenceId NOTIFY modeChanged)
  Q_PROPERTY(QString sessionId READ sessionId NOTIFY sessionChanged)
  Q_PROPERTY(QString viewId READ viewId NOTIFY sessionChanged)
  Q_PROPERTY(bool restored READ restored NOTIFY sessionChanged)
  Q_PROPERTY(QObject* sessions READ sessions CONSTANT)
  Q_PROPERTY(QObject* audit READ audit CONSTANT)
  Q_PROPERTY(QVariantMap sessionInfo READ sessionInfo NOTIFY sessionChanged)
  Q_PROPERTY(bool auditIntact READ auditIntact NOTIFY sessionChanged)
  Q_PROPERTY(qulonglong auditBrokenAt READ auditBrokenAt NOTIFY sessionChanged)
  Q_PROPERTY(QString dbPath READ dbPath CONSTANT)
  Q_PROPERTY(bool storeOk READ storeOk CONSTANT)
 public:
  explicit Backend(QObject* parent = nullptr);
  ~Backend() override;

  bool busy() const { return busy_; }
  QString phase() const { return phase_; }
  double progress() const { return progress_; }
  QString statusText() const { return status_; }
  QString errorText() const { return error_; }
  bool hasSource() const { return bool(src_); }
  QString sourceName() const { return srcName_; }
  QString sourcePath() const { return srcPath_; }
  QString sourceKind() const { return srcKind_; }
  QString sourceSizeText() const { return src_ ? humanSize(src_->size()) : QString(); }
  QStringList sourceWarnings() const { return srcWarnings_; }
  QString partitionSummary() const { return partSummary_; }
  bool scanDone() const { return scanDone_; }
  QVariantMap summary() const { return summary_; }
  QStringList scanWarnings() const { return scanWarnings_; }
  int totalCount() const { return int(findings_.all().size()); }
  int selectedCount() const { return int(findings_.selectedIds().size()); }
  QString selectedBytesText() const { return humanSize(findings_.selectedBytes()); }
  QString theme() const { return theme_; }
  void setTheme(const QString& t);
  bool sidebarCollapsed() const { return sidebarCollapsed_; }
  void setSidebarCollapsed(bool v);
  int alignment() const { return alignment_; }
  void setAlignment(int v);
  int retries() const { return retries_; }
  void setRetries(int v);
  bool healthyFirst() const { return healthyFirst_; }
  void setHealthyFirst(bool v);
  int blockSizeKiB() const { return blockKiB_; }
  void setBlockSizeKiB(int v);
  int maxConsecutive() const { return maxConsec_; }
  void setMaxConsecutive(int v);
  QString engineVersion() const { return QString::fromLatin1(rx::kVersion); }
  QString signaturePack() const { return QString::fromStdString(rx::signaturePackVersion()); }
  QObject* devices() { return &devices_; }
  QObject* partitions() { return &partitions_; }
  QObject* findings() { return &proxy_; }
  FindingsModel& findingsModel() { return findings_; }
  FindingsProxy& findingsProxy() { return proxy_; }
  bool acqRunning() const { return acqRunning_; }
  double acqProgress() const { return acqProgress_; }
  QString acqAcquired() const { return acqAcquired_; }
  QString acqUnreadable() const { return acqUnreadable_; }
  QString acqSpeed() const { return acqSpeed_; }
  QString acqStatus() const { return acqStatus_; }
  QString acqHash() const { return acqHash_; }
  QString acqImagePath() const { return acqImage_; }
  QStringList acqMessages() const { return acqMessages_; }
  int acqRetriesUsed() const { return acqRetriesUsed_; }
  QString hexRegionName() const { return hexRegionName_; }
  QString mode() const { return mode_; }
  QString operatorName() const { return operator_; }
  QString caseId() const { return caseId_; }
  QString evidenceId() const { return evidenceId_; }
  QString sessionId() const { return sessionId_; }
  QString viewId() const { return viewId_; }
  bool restored() const { return restored_; }
  QObject* sessions() { return &sessions_; }
  QObject* audit() { return &audit_; }
  QVariantMap sessionInfo() const { return viewInfo_; }
  bool auditIntact() const { return auditBrokenAt_ == 0; }
  qulonglong auditBrokenAt() const { return auditBrokenAt_; }
  QString dbPath() const { return dbPath_; }
  bool storeOk() const { return bool(store_); }

  // ---- sources ----
  Q_INVOKABLE void refreshDevices();
  Q_INVOKABLE bool openImage(const QUrl& url);
  Q_INVOKABLE bool openDevice(int row, bool confirmed);
  Q_INVOKABLE QStringList deviceWarnings(int row) const;
  Q_INVOKABLE void closeSource();
  // ---- scan / recover ----
  Q_INVOKABLE void startScan(const QVariantMap& options);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE QVariantMap checkDestination(const QUrl& dir) const;
  Q_INVOKABLE void exportSelected(const QUrl& dir);
  Q_INVOKABLE void selectVisible(bool on);
  Q_INVOKABLE void toggle(int proxyRow);
  Q_INVOKABLE void clearSelection();
  Q_INVOKABLE QVariantMap preview(int proxyRow);
  Q_INVOKABLE QVariantMap finding(int proxyRow) const;
  Q_INVOKABLE QStringList fileTypes() const;
  // ---- acquisition ----
  Q_INVOKABLE void startAcquisition(const QUrl& imageFile);
  Q_INVOKABLE void verifyAcquired();
  Q_INVOKABLE bool useAcquiredImage();
  // ---- hex viewer ----
  Q_INVOKABLE void setHexRegion(int partitionRow);
  Q_INVOKABLE quint64 hexSize() const { return hexSrc_ ? hexSrc_->size() : 0; }
  Q_INVOKABLE QVariantList hexRows(quint64 offset, int rows);
  Q_INVOKABLE qint64 searchBytes(const QString& pattern, bool ascii, quint64 from);
  // ---- misc ----
  Q_INVOKABLE QString humanBytes(quint64 n) const { return humanSize(n); }
  Q_INVOKABLE QVariantList supportMatrix() const;
  Q_INVOKABLE void openFolder(const QString& path) const;
  Q_INVOKABLE void clearError() { setError({}); }
  // ---- sessions / forensic workflow ----
  Q_INVOKABLE bool setMode(const QString& mode, const QString& operatorName, const QString& caseId, const QString& evidenceId);
  Q_INVOKABLE void refreshSessions();
  Q_INVOKABLE void selectSession(const QString& id);
  Q_INVOKABLE bool restoreSession(const QString& id);
  Q_INVOKABLE bool addNote(const QString& text);
  Q_INVOKABLE bool setRetentionLock(bool locked);
  Q_INVOKABLE QString deleteSession(const QString& id);      // "" on success, otherwise the reason it was refused
  Q_INVOKABLE QVariantMap exportReport(const QString& format, const QUrl& file);
  Q_INVOKABLE QVariantMap reportPreview();

 signals:
  void busyChanged();
  void phaseChanged();
  void progressChanged();
  void statusTextChanged();
  void errorTextChanged();
  void sourceChanged();
  void summaryChanged();
  void selectionChanged();
  void settingsChanged();
  void acqChanged();
  void hexRegionChanged();
  void modeChanged();
  void sessionChanged();
  void scanFinished();
  void exportFinished(const QVariantMap& result);
  void acquisitionFinished();

 private:
  void setBusy(bool b);
  void setPhase(const QString& p, double f);
  void setStatus(const QString& s);
  void setError(const QString& e);
  void setSource(rx::SourcePtr s, const QString& name, const QString& path, const QString& kind, const QStringList& warnings, bool newSession = true);
  void finishScan(rx::ScanResult r, const QString& hashBefore, const QString& hashAfter, bool integrityChecked);
  void beginSession();
  void auditEvent(rx::Origin origin, const QString& action, const QString& object = {}, const QString& result = "ok", const QString& details = {});
  QString actor(rx::Origin o) const;
  QVariantMap summarize(const std::vector<rx::Finding>& f) const;
  void loadView(const QString& id);
  void saveSettings() const;
  void loadSettings();

  rx::SourcePtr src_, hexSrc_;
  QString srcName_, srcPath_, srcKind_, hexRegionName_ = QStringLiteral("Whole source");
  QStringList srcWarnings_, scanWarnings_, acqMessages_;
  QString partSummary_;
  rx::PartitionScan partScan_;
  DeviceModel devices_;
  PartitionModel partitions_;
  FindingsModel findings_;
  FindingsProxy proxy_;
  bool busy_ = false, scanDone_ = false;
  QString phase_, status_, error_;
  double progress_ = 0;
  QVariantMap summary_;
  std::atomic_bool cancel_{false};
  QFuture<void> job_;
  qint64 lastProgressMs_ = 0;
  // settings
  QString theme_ = QStringLiteral("dark");
  bool sidebarCollapsed_ = false;
  int alignment_ = 512, retries_ = 2, blockKiB_ = 1024, maxConsec_ = 0;
  bool healthyFirst_ = true;
  // acquisition state
  bool acqRunning_ = false;
  double acqProgress_ = 0;
  QString acqAcquired_, acqUnreadable_, acqSpeed_, acqStatus_, acqHash_, acqImage_;
  int acqRetriesUsed_ = 0;
  rx::AcquireReport lastAcq_;
  // sessions
  std::unique_ptr<rx::SessionStore> store_;
  SessionModel sessions_;
  AuditModel audit_;
  QString dbPath_, mode_ = QStringLiteral("recovery"), operator_, caseId_, evidenceId_, sessionId_, viewId_;
  QVariantMap viewInfo_;
  quint64 auditBrokenAt_ = 0;
  bool restored_ = false;
  std::int64_t jobId_ = 0;
};
