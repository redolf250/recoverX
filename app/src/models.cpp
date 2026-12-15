#include "models.h"
#include <QVariantList>
#include <QVariantMap>

QString humanSize(quint64 n) {
  const char* u[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  double v = double(n); int i = 0;
  while (v >= 1024 && i < 4) { v /= 1024; ++i; }
  return i == 0 ? QStringLiteral("%1 B").arg(n) : QStringLiteral("%1 %2").arg(v, 0, 'f', v < 10 ? 2 : 1).arg(u[i]);
}
static QString q(const std::string& s) { return QString::fromStdString(s); }
static QStringList ql(const std::vector<std::string>& v) { QStringList l; for (auto& s : v) l << q(s); return l; }

// ---------- DeviceModel ----------
QHash<int, QByteArray> DeviceModel::roleNames() const {
  return {{IdRole, "devId"}, {NameRole, "name"}, {KindRole, "kind"}, {CapacityRole, "capacity"}, {SectorRole, "sector"}, {TransportRole, "transport"},
          {MountedRole, "mounted"}, {SystemRole, "isSystem"}, {RemovableRole, "removable"}, {WarningsRole, "warnings"}, {DetailRole, "detail"}};
}
void DeviceModel::setDevices(std::vector<rx::DeviceInfo> d) { beginResetModel(); devs_ = std::move(d); endResetModel(); }
QVariant DeviceModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= int(devs_.size())) return {};
  const auto& d = devs_[size_t(i.row())];
  switch (role) {
    case IdRole: return q(d.id);
    case NameRole: return q(d.displayName);
    case KindRole: return q(rx::toString(d.kind));
    case CapacityRole: return d.capacityBytes ? humanSize(d.capacityBytes) : QStringLiteral("unavailable");
    case SectorRole: return d.logicalSector ? QString::number(d.logicalSector) + (d.physicalSector && d.physicalSector != d.logicalSector ? QStringLiteral("/%1").arg(d.physicalSector) : QString()) : QStringLiteral("unavailable");
    case TransportRole: return d.transport.empty() ? QStringLiteral("unavailable") : q(d.transport);
    case MountedRole: return d.mounted;
    case SystemRole: return d.isSystemDisk;
    case RemovableRole: return d.removable;
    case WarningsRole: return ql(rx::sourceWarnings(d));
    case DetailRole: {
      QStringList l;
      if (!d.serial.empty()) l << QStringLiteral("Serial: ") + q(d.serial);
      if (!d.filesystem.empty()) l << QStringLiteral("Filesystem: ") + q(d.filesystem);
      if (!d.mountPoints.empty()) l << QStringLiteral("Mounted at: ") + ql(d.mountPoints).join(", ");
      l << QStringLiteral("Device path: ") + q(d.id);
      return l.join('\n');
    }
  }
  return {};
}

// ---------- PartitionModel ----------
QHash<int, QByteArray> PartitionModel::roleNames() const {
  return {{IndexRole, "index_"}, {StartRole, "start"}, {LengthRole, "length"}, {TypeRole, "typeName"}, {FsRole, "fs"}, {StatusRole, "status"},
          {ConfidenceRole, "confidence"}, {SchemeRole, "scheme"}, {EvidenceRole, "evidence"}, {WarningsRole, "warnings"}, {NameRole, "name"}};
}
void PartitionModel::setPartitions(std::vector<rx::PartitionInfo> p) { beginResetModel(); parts_ = std::move(p); endResetModel(); }
QVariant PartitionModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= int(parts_.size())) return {};
  const auto& p = parts_[size_t(i.row())];
  switch (role) {
    case IndexRole: return p.index;
    case StartRole: return QStringLiteral("%1 (%2)").arg(p.startByte).arg(humanSize(p.startByte));
    case LengthRole: return p.lengthByte ? humanSize(p.lengthByte) : QStringLiteral("unknown");
    case TypeRole: return q(p.typeName.empty() ? p.typeId : p.typeName);
    case FsRole: return q(rx::toString(p.fs));
    case StatusRole: return q(p.status);
    case ConfidenceRole: return q(rx::toString(p.confidence));
    case SchemeRole: return q(rx::toString(p.scheme));
    case EvidenceRole: return ql(p.evidence);
    case WarningsRole: return ql(p.warnings);
    case NameRole: return q(p.name);
  }
  return {};
}

// ---------- FindingsModel ----------
QHash<int, QByteArray> FindingsModel::roleNames() const {
  return {{IdRole, "fid"}, {NameRole, "name"}, {PathRole, "path"}, {TypeRole, "fileType"}, {SizeRole, "size"}, {SizeTextRole, "sizeText"}, {OffsetRole, "offset"},
          {MethodRole, "method"}, {StateRole, "state"}, {CompletenessRole, "completeness"}, {ConfidenceRole, "confidence"}, {SelectedRole, "selected"},
          {NameOriginalRole, "nameOriginal"}, {WarningsRole, "warnings"}, {RationaleRole, "rationale"}, {ScanMethodRole, "scanMethod"},
          {ContainedInRole, "containedIn"}, {DuplicateOfRole, "duplicateOf"}, {ModifiedRole, "modified"}, {ExtentsRole, "extents"}, {FullPathRole, "fullPath"}};
}
void FindingsModel::setFindings(std::vector<rx::Finding> f) { beginResetModel(); items_ = std::move(f); selected_.clear(); endResetModel(); emit selectionChanged(); }
QVariant FindingsModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= int(items_.size())) return {};
  const auto& f = items_[size_t(i.row())];
  switch (role) {
    case IdRole: return qulonglong(f.id);
    case NameRole: return q(f.name);
    case PathRole: return q(f.path);
    case TypeRole: return q(f.fileType);
    case SizeRole: return qulonglong(f.size);
    case SizeTextRole: return humanSize(f.size);
    case OffsetRole: return qulonglong(f.sourceOffset);
    case MethodRole: return q(rx::toString(f.method));
    case StateRole: return q(rx::toString(f.state));
    case CompletenessRole: return q(rx::toString(f.completeness));
    case ConfidenceRole: return q(rx::toString(f.confidence));
    case SelectedRole: return selected_.contains(f.id);
    case NameOriginalRole: return f.nameIsOriginal;
    case WarningsRole: return ql(f.warnings);
    case RationaleRole: return q(f.rationale);
    case ScanMethodRole: return q(f.scanMethod);
    case ContainedInRole: return qulonglong(f.containedIn);
    case DuplicateOfRole: return qulonglong(f.duplicateOf);
    case ModifiedRole: return q(f.modified);
    case FullPathRole: return q(rx::fullPath(f));
    case ExtentsRole: {
      QStringList l;
      for (size_t k = 0; k < f.extents.size() && k < 12; ++k) l << QStringLiteral("offset %1, %2").arg(f.extents[k].sourceOffset).arg(humanSize(f.extents[k].length));
      if (f.extents.size() > 12) l << QStringLiteral("… and %1 more extents").arg(f.extents.size() - 12);
      return l;
    }
  }
  return {};
}
bool FindingsModel::setData(const QModelIndex& i, const QVariant& v, int role) {
  if (role != SelectedRole || !i.isValid()) return false;
  auto id = items_[size_t(i.row())].id;
  if (v.toBool()) selected_.insert(id); else selected_.remove(id);
  emit dataChanged(i, i, {SelectedRole});
  emit selectionChanged();
  return true;
}
quint64 FindingsModel::selectedBytes() const { quint64 n = 0; for (auto& f : items_) if (selected_.contains(f.id)) n += f.size; return n; }
void FindingsModel::setSelected(const QList<int>& rows, bool on) {
  for (int r : rows) { if (r < 0 || r >= int(items_.size())) continue; auto id = items_[size_t(r)].id; if (on) selected_.insert(id); else selected_.remove(id); }
  if (!items_.empty()) emit dataChanged(index(0), index(int(items_.size()) - 1), {SelectedRole});
  emit selectionChanged();
}
void FindingsModel::clearSelection() { selected_.clear(); if (!items_.empty()) emit dataChanged(index(0), index(int(items_.size()) - 1), {SelectedRole}); emit selectionChanged(); }

// ---------- FindingsProxy ----------
FindingsProxy::FindingsProxy(QObject* p) : QSortFilterProxyModel(p) {
  setSortCaseSensitivity(Qt::CaseInsensitive);
  setDynamicSortFilter(true);
  connect(this, &QAbstractItemModel::rowsInserted, this, &FindingsProxy::countChanged);
  connect(this, &QAbstractItemModel::rowsRemoved, this, &FindingsProxy::countChanged);
  connect(this, &QAbstractItemModel::modelReset, this, &FindingsProxy::countChanged);
  connect(this, &QAbstractItemModel::layoutChanged, this, &FindingsProxy::countChanged);
}
void FindingsProxy::refresh() { invalidate(); sort(0, asc_ ? Qt::AscendingOrder : Qt::DescendingOrder); emit changed(); emit countChanged(); }
void FindingsProxy::setText(const QString& v) { if (text_ != v) { text_ = v; refresh(); } }
void FindingsProxy::setType(const QString& v) { if (type_ != v) { type_ = v; refresh(); } }
void FindingsProxy::setMethod(const QString& v) { if (method_ != v) { method_ = v; refresh(); } }
void FindingsProxy::setCompleteness(const QString& v) { if (completeness_ != v) { completeness_ = v; refresh(); } }
void FindingsProxy::setState(const QString& v) { if (state_ != v) { state_ = v; refresh(); } }
void FindingsProxy::setSortKey(const QString& v) { if (sortKey_ != v) { sortKey_ = v; refresh(); } }
void FindingsProxy::setAscending(bool v) { if (asc_ != v) { asc_ = v; refresh(); } }
bool FindingsProxy::filterAcceptsRow(int row, const QModelIndex&) const {
  auto* m = static_cast<FindingsModel*>(sourceModel());
  const auto* f = m ? m->at(row) : nullptr;
  if (!f) return false;
  if (!type_.isEmpty() && q(f->fileType) != type_) return false;
  if (!method_.isEmpty() && q(rx::toString(f->method)) != method_) return false;
  if (!completeness_.isEmpty() && q(rx::toString(f->completeness)) != completeness_) return false;
  if (!state_.isEmpty() && q(rx::toString(f->state)) != state_) return false;
  if (!text_.isEmpty() && !q(rx::fullPath(*f)).contains(text_, Qt::CaseInsensitive)) return false;
  return true;
}
bool FindingsProxy::lessThan(const QModelIndex& a, const QModelIndex& b) const {
  auto* m = static_cast<FindingsModel*>(sourceModel());
  const auto *x = m->at(a.row()), *y = m->at(b.row());
  if (!x || !y) return false;
  if (sortKey_ == QLatin1String("name")) return QString::compare(q(rx::fullPath(*x)), q(rx::fullPath(*y)), Qt::CaseInsensitive) < 0;
  if (sortKey_ == QLatin1String("size")) return x->size < y->size;
  if (sortKey_ == QLatin1String("type")) return x->fileType < y->fileType;
  if (sortKey_ == QLatin1String("confidence")) return x->confidence < y->confidence;
  if (sortKey_ == QLatin1String("method")) return x->method < y->method;
  if (sortKey_ == QLatin1String("status")) return x->completeness < y->completeness;
  return x->sourceOffset < y->sourceOffset;
}
QList<int> FindingsProxy::visibleSourceRows() const {
  QList<int> r; r.reserve(rowCount());
  for (int i = 0; i < rowCount(); ++i) r << mapToSource(index(i, 0)).row();
  return r;
}

// ---------- SessionModel ----------
QHash<int, QByteArray> SessionModel::roleNames() const {
  return {{IdRole, "sid"}, {TitleRole, "title"}, {ModeRole, "mode"}, {StatusRole, "status"}, {CreatedRole, "created"}, {OperatorRole, "operatorName"},
          {CaseRole, "caseId"}, {EvidenceRole, "evidenceId"}, {SourceRole, "source"}, {LockedRole, "locked"}, {UpdatedRole, "updated"}};
}
void SessionModel::setSessions(std::vector<rx::SessionInfo> s) { beginResetModel(); items_ = std::move(s); endResetModel(); }
int SessionModel::rowOf(const QString& id) const {
  for (size_t i = 0; i < items_.size(); ++i) if (q(items_[i].id) == id) return int(i);
  return -1;
}
QVariant SessionModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= int(items_.size())) return {};
  const auto& s = items_[size_t(i.row())];
  switch (role) {
    case IdRole: return q(s.id);
    case TitleRole: return q(s.title);
    case ModeRole: return q(rx::toString(s.mode));
    case StatusRole: return q(s.status);
    case CreatedRole: return q(s.createdAt);
    case UpdatedRole: return q(s.updatedAt);
    case OperatorRole: return q(s.operatorName);
    case CaseRole: return q(s.caseId);
    case EvidenceRole: return q(s.evidenceId);
    case SourceRole: return q(s.sourceIdentity);
    case LockedRole: return s.retentionLock;
  }
  return {};
}

// ---------- AuditModel ----------
QHash<int, QByteArray> AuditModel::roleNames() const {
  return {{SeqRole, "seq"}, {TimeRole, "time"}, {ActorRole, "actor"}, {OriginRole, "origin"}, {ActionRole, "action"}, {ObjectRole, "object"}, {ResultRole, "result"}, {DetailsRole, "details"}};
}
void AuditModel::setEvents(std::vector<rx::AuditEvent> e) { beginResetModel(); items_ = std::move(e); endResetModel(); }
QVariant AuditModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= int(items_.size())) return {};
  const auto& e = items_[size_t(i.row())];
  switch (role) {
    case SeqRole: return qulonglong(e.seq);
    case TimeRole: return q(e.timestamp);
    case ActorRole: return q(e.actor);
    case OriginRole: return q(rx::toString(e.origin));
    case ActionRole: return q(e.action);
    case ObjectRole: return q(e.object);
    case ResultRole: return q(e.result);
    case DetailsRole: return q(e.details);
  }
  return {};
}
