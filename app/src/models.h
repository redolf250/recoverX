#pragma once
#include "recoverx/device.hpp"
#include "recoverx/partition.hpp"
#include "recoverx/finding.hpp"
#include "recoverx/session.hpp"
#include <QAbstractListModel>
#include <QSet>
#include <QSortFilterProxyModel>

QString humanSize(quint64 n);

class DeviceModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles { IdRole = Qt::UserRole + 1, NameRole, KindRole, CapacityRole, SectorRole, TransportRole, MountedRole, SystemRole, RemovableRole, WarningsRole, DetailRole };
  using QAbstractListModel::QAbstractListModel;
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(devs_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  void setDevices(std::vector<rx::DeviceInfo> d);
  const rx::DeviceInfo* at(int row) const { return row >= 0 && row < int(devs_.size()) ? &devs_[size_t(row)] : nullptr; }
 private:
  std::vector<rx::DeviceInfo> devs_;
};

class PartitionModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles { IndexRole = Qt::UserRole + 1, StartRole, LengthRole, TypeRole, FsRole, StatusRole, ConfidenceRole, SchemeRole, EvidenceRole, WarningsRole, NameRole };
  using QAbstractListModel::QAbstractListModel;
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(parts_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  void setPartitions(std::vector<rx::PartitionInfo> p);
  const rx::PartitionInfo* at(int row) const { return row >= 0 && row < int(parts_.size()) ? &parts_[size_t(row)] : nullptr; }
 private:
  std::vector<rx::PartitionInfo> parts_;
};

class FindingsModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles { IdRole = Qt::UserRole + 1, NameRole, PathRole, TypeRole, SizeRole, SizeTextRole, OffsetRole, MethodRole, StateRole, CompletenessRole,
               ConfidenceRole, SelectedRole, NameOriginalRole, WarningsRole, RationaleRole, ScanMethodRole, ContainedInRole, DuplicateOfRole, ModifiedRole, ExtentsRole, FullPathRole };
  using QAbstractListModel::QAbstractListModel;
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(items_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  bool setData(const QModelIndex& i, const QVariant& v, int role) override;
  Qt::ItemFlags flags(const QModelIndex& i) const override { return QAbstractListModel::flags(i) | Qt::ItemIsEditable; }
  QHash<int, QByteArray> roleNames() const override;
  void setFindings(std::vector<rx::Finding> f);
  const std::vector<rx::Finding>& all() const { return items_; }
  const rx::Finding* at(int row) const { return row >= 0 && row < int(items_.size()) ? &items_[size_t(row)] : nullptr; }
  QSet<quint64> selectedIds() const { return selected_; }
  quint64 selectedBytes() const;
  void setSelected(const QList<int>& rows, bool on);
  void clearSelection();
 signals:
  void selectionChanged();
 private:
  std::vector<rx::Finding> items_;
  QSet<quint64> selected_;
};

class FindingsProxy : public QSortFilterProxyModel {
  Q_OBJECT
  Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
  Q_PROPERTY(QString type READ type WRITE setType NOTIFY changed)
  Q_PROPERTY(QString method READ method WRITE setMethod NOTIFY changed)
  Q_PROPERTY(QString completeness READ completeness WRITE setCompleteness NOTIFY changed)
  Q_PROPERTY(QString state READ state WRITE setState NOTIFY changed)
  Q_PROPERTY(QString sortKey READ sortKey WRITE setSortKey NOTIFY changed)
  Q_PROPERTY(bool ascending READ ascending WRITE setAscending NOTIFY changed)
  Q_PROPERTY(int count READ count NOTIFY countChanged)
 public:
  explicit FindingsProxy(QObject* p = nullptr);
  QString text() const { return text_; } void setText(const QString& v);
  QString type() const { return type_; } void setType(const QString& v);
  QString method() const { return method_; } void setMethod(const QString& v);
  QString completeness() const { return completeness_; } void setCompleteness(const QString& v);
  QString state() const { return state_; } void setState(const QString& v);
  QString sortKey() const { return sortKey_; } void setSortKey(const QString& v);
  bool ascending() const { return asc_; } void setAscending(bool v);
  int count() const { return rowCount(); }
  Q_INVOKABLE int sourceRow(int proxyRow) const { return mapToSource(index(proxyRow, 0)).row(); }
  QList<int> visibleSourceRows() const;
 signals:
  void changed();
  void countChanged();
 protected:
  bool filterAcceptsRow(int row, const QModelIndex& parent) const override;
  bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
 private:
  void refresh();
  QString text_, type_, method_, completeness_, state_, sortKey_ = QStringLiteral("offset");
  bool asc_ = true;
};

class SessionModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles { IdRole = Qt::UserRole + 1, TitleRole, ModeRole, StatusRole, CreatedRole, OperatorRole, CaseRole, EvidenceRole, SourceRole, LockedRole, UpdatedRole };
  using QAbstractListModel::QAbstractListModel;
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(items_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  void setSessions(std::vector<rx::SessionInfo> s);
  int rowOf(const QString& id) const;
  const rx::SessionInfo* at(int row) const { return row >= 0 && row < int(items_.size()) ? &items_[size_t(row)] : nullptr; }
 private:
  std::vector<rx::SessionInfo> items_;
};

class AuditModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles { SeqRole = Qt::UserRole + 1, TimeRole, ActorRole, OriginRole, ActionRole, ObjectRole, ResultRole, DetailsRole };
  using QAbstractListModel::QAbstractListModel;
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(items_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  void setEvents(std::vector<rx::AuditEvent> e);
 private:
  std::vector<rx::AuditEvent> items_;
};
