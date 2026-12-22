#include "LauncherModel.h"
#include "LauncherStore.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QPixmap>
#include <QSet>
#include <QUuid>
#include <utility>

namespace {
QString normalizedPath(QString path)
{
    path = QDir::fromNativeSeparators(path.trimmed());
    if (path.isEmpty() || path.contains(QChar::Null) || !QDir::isAbsolutePath(path)) return {};
    path = QDir::cleanPath(path);
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QStringLiteral("exe") || suffix == QStringLiteral("lnk") ? path : QString();
}
QString pathKey(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
}
QString displayName(QString name, const QString &path)
{
    name = name.trimmed();
    return name.isEmpty() ? QFileInfo(path).completeBaseName() : name;
}
}

LauncherModel::LauncherModel(QObject *parent) : QAbstractListModel(parent), m_store(new LauncherStore(this))
{
    m_undoTimer.setSingleShot(true);
    m_undoTimer.setInterval(5000);
    connect(&m_undoTimer, &QTimer::timeout, this, &LauncherModel::clearUndo);
    connect(m_store, &LauncherStore::loaded, this, [this](const QList<LauncherEntry> &entries, const QString &error) {
        m_loading = false;
        m_error = error;
        m_ready = error.isEmpty();
        m_writable = error.isEmpty();
        if (m_ready) {
            beginResetModel();
            m_entries = entries;
            m_icons.clear();
            m_revision = m_savedRevision = 0;
            endResetModel();
            clearUndo();
            emit changed();
        }
        emit stateChanged();
    });
    connect(m_store, &LauncherStore::saved, this, [this](quint64 revision, const QString &error) {
        if (error.isEmpty()) {
            m_savedRevision = qMax(m_savedRevision, revision);
            m_error.clear();
        } else {
            m_error = error;
        }
        emit stateChanged();
    });
}

int LauncherModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant LauncherModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.row() < 0 || index.row() >= m_entries.size()) return {};
    const auto &entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
    case Qt::ToolTipRole:
    case Qt::AccessibleTextRole:
    case NameRole: return entry.name;
    case IdRole: return entry.id;
    case PathRole: return entry.path;
    case Qt::DecorationRole: {
        const auto it = m_icons.constFind(pathKey(entry.path));
        return it == m_icons.cend() ? QVariant() : QVariant::fromValue(it.value());
    }
    default: return {};
    }
}

Qt::ItemFlags LauncherModel::flags(const QModelIndex &index) const
{
    if (!index.isValid()) return writable() ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
    auto result = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (writable()) result |= Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled;
    return result;
}

int LauncherModel::rowForId(const QString &id) const
{
    for (int row = 0; row < m_entries.size(); ++row)
        if (m_entries.at(row).id == id) return row;
    return -1;
}

LauncherEntry LauncherModel::entry(const QString &id) const
{
    const int row = rowForId(id);
    return row < 0 ? LauncherEntry{} : m_entries.at(row);
}

QString LauncherModel::idAt(const QModelIndex &index) const
{
    return data(index, IdRole).toString();
}

bool LauncherModel::containsPath(const QString &path, const QString &exceptId) const
{
    const auto key = pathKey(path);
    for (const auto &entry : m_entries)
        if (entry.id != exceptId && pathKey(entry.path) == key) return true;
    return false;
}

bool LauncherModel::allowEdit()
{
    if (writable()) return true;
    emit feedback(m_loading ? QStringLiteral("正在读取应用列表，请稍候。") : QStringLiteral("请先重新读取应用列表，再进行修改。"));
    return false;
}

void LauncherModel::touch()
{
    ++m_revision;
    emit changed();
    emit stateChanged();
    m_store->save(m_entries, m_revision);
}

QStringList LauncherModel::addEntries(const QList<LauncherEntry> &entries)
{
    QStringList ids;
    if (!allowEdit()) return ids;
    QList<LauncherEntry> added;
    QSet<QString> keys;
    for (const auto &entry : m_entries) keys.insert(pathKey(entry.path));
    int invalid = 0;
    for (const auto &candidate : entries) {
        const auto path = normalizedPath(candidate.path);
        if (path.isEmpty()) { ++invalid; continue; }
        const auto key = pathKey(path);
        if (keys.contains(key)) continue;
        LauncherEntry entry{QUuid::createUuid().toString(QUuid::WithoutBraces), displayName(candidate.name, path), path};
        keys.insert(key);
        ids.append(entry.id);
        added.append(std::move(entry));
    }
    if (!added.isEmpty()) {
        const int start = int(m_entries.size());
        beginInsertRows({}, start, start + int(added.size()) - 1);
        m_entries.append(added);
        endInsertRows();
        touch();
        emit feedback(invalid ? QStringLiteral("已添加 %1 个应用；部分文件不是程序或快捷方式。").arg(added.size())
                              : QStringLiteral("已添加 %1 个应用").arg(added.size()));
    } else if (invalid) {
        emit feedback(QStringLiteral("请选择程序或快捷方式（.exe、.lnk）。"));
    } else if (!entries.isEmpty()) {
        emit feedback(QStringLiteral("应用已在列表中"));
    }
    return ids;
}

bool LauncherModel::editEntry(const QString &id, const QString &name, const QString &path)
{
    if (!allowEdit()) return false;
    const int row = rowForId(id);
    if (row < 0) return false;
    const auto normalized = normalizedPath(path);
    if (normalized.isEmpty()) { emit feedback(QStringLiteral("请选择程序或快捷方式（.exe、.lnk）。")); return false; }
    if (containsPath(normalized, id)) { emit feedback(QStringLiteral("这个应用已在列表中")); return false; }
    const QString title = displayName(name, normalized);
    auto &entry = m_entries[row];
    if (entry.name == title && entry.path == normalized) return true;
    entry.name = title;
    entry.path = normalized;
    emit dataChanged(index(row), index(row), {Qt::DisplayRole, Qt::EditRole, Qt::ToolTipRole, Qt::AccessibleTextRole, Qt::DecorationRole, NameRole, PathRole});
    touch();
    return true;
}

void LauncherModel::removeEntry(const QString &id)
{
    if (!allowEdit()) return;
    const int row = rowForId(id);
    if (row < 0) return;
    m_removed = m_entries.at(row);
    m_removedPosition = row;
    m_removedNextId = row + 1 < m_entries.size() ? m_entries.at(row + 1).id : QString();
    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();
    m_undoTimer.start();
    touch();
    emit undoChanged(true);
}

void LauncherModel::clearUndo()
{
    const bool hadUndo = canUndo();
    m_undoTimer.stop();
    m_removed = {};
    m_removedNextId.clear();
    m_removedPosition = -1;
    if (hadUndo) emit undoChanged(false);
}

void LauncherModel::undoRemove()
{
    if (!canUndo() || !allowEdit()) return;
    if (containsPath(m_removed.path)) {
        clearUndo();
        emit feedback(QStringLiteral("这个应用已在列表中"));
        return;
    }
    int row = rowForId(m_removedNextId);
    if (row < 0) row = qBound(0, m_removedPosition, int(m_entries.size()));
    beginInsertRows({}, row, row);
    m_entries.insert(row, m_removed);
    endInsertRows();
    clearUndo();
    touch();
}

bool LauncherModel::moveEntry(const QString &id, const QString &beforeId)
{
    if (!allowEdit()) return false;
    const int from = rowForId(id);
    const int destination = beforeId.isEmpty() ? int(m_entries.size()) : rowForId(beforeId);
    if (from < 0 || destination < 0) return false;
    if (destination == from || destination == from + 1) return true;
    if (!beginMoveRows({}, from, from, {}, destination)) return false;
    auto moved = m_entries.takeAt(from);
    m_entries.insert(destination > from ? destination - 1 : destination, std::move(moved));
    endMoveRows();
    touch();
    return true;
}

void LauncherModel::setIcon(const QString &path, const QImage &image)
{
    if (image.isNull()) return;
    const auto key = pathKey(path);
    m_icons.insert(key, QIcon(QPixmap::fromImage(image)));
    for (int row = 0; row < m_entries.size(); ++row)
        if (pathKey(m_entries.at(row).path) == key)
            emit dataChanged(index(row), index(row), {Qt::DecorationRole});
}

void LauncherModel::load()
{
    if (m_loading || hasPendingChanges() || m_store->busy()) return;
    m_loading = true;
    m_writable = false;
    m_error.clear();
    emit stateChanged();
    m_store->load();
}

void LauncherModel::retry()
{
    if (!m_ready || !m_writable) load();
    else if (hasPendingChanges()) m_store->save(m_entries, m_revision);
}

bool LauncherModel::flush(int timeoutMs)
{
    QElapsedTimer elapsed;
    elapsed.start();
    if (writable() && hasPendingChanges()) m_store->save(m_entries, m_revision);
    while ((m_loading || hasPendingChanges()) && elapsed.elapsed() < qMax(0, timeoutMs)) {
        if (!m_store->busy()) break;
        QEventLoop loop;
        connect(this, &LauncherModel::stateChanged, &loop, &QEventLoop::quit);
        QTimer::singleShot(qMin(25, qMax(1, timeoutMs - int(elapsed.elapsed()))), &loop, &QEventLoop::quit);
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    return !hasPendingChanges();
}