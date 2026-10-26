#include "HistoryModel.h"
#include "AppSettings.h"
#include "ImageCache.h"
#include <QSet>
#include <QUuid>
#include <algorithm>

HistoryModel::HistoryModel(QObject *parent) : QAbstractListModel(parent)
{
    favoritesCollapsed = AppSettings::createSettings().value("history/favoritesCollapsed", false).toBool();
    undoTimer.setSingleShot(true);
    undoTimer.setInterval(5000);
    connect(&undoTimer, &QTimer::timeout, this, [this] {
        removed = {};
        emit undoChanged(false);
        touch();
    });
}
int HistoryModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : rows.size(); }
QVariant HistoryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rows.size()) return {};
    const auto &row = rows[index.row()];
    if (role == HeaderRole) return row.header;
    const auto *entry = find(row.id);
    if (!entry) return row.header;
    if (role == EntryRole) {
        if (entry->type != ContentType::Image) entry->preview();
        auto view = *entry;
        if (const auto *thumbnail = imageCache().object(thumbnailKey(entry->fingerprint))) view.thumbnail = *thumbnail;
        else if (entry->type == ContentType::Image && !pendingThumbnails.contains(entry->id)) {
            pendingThumbnails.insert(entry->id);
            emit const_cast<HistoryModel *>(this)->thumbnailRequested(entry->id, entry->imageFile);
        }
        return QVariant::fromValue(view);
    }
    if (role == CurrentRole) return entry->fingerprint == current;
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return entry->preview();
    if (role == Qt::ToolTipRole) return entry->error;
    return {};
}
Qt::ItemFlags HistoryModel::flags(const QModelIndex &index) const
{
    return idAt(index).isEmpty() ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}
HistoryEntry *HistoryModel::find(const QString &id)
{
    for (auto &entry : entries) if (entry.id == id) return &entry;
    return nullptr;
}
const HistoryEntry *HistoryModel::find(const QString &id) const
{
    for (const auto &entry : entries) if (entry.id == id) return &entry;
    return nullptr;
}
QString HistoryModel::idAt(const QModelIndex &index) const
{
    return index.isValid() && index.row() < rows.size() ? rows[index.row()].id : QString();
}
QModelIndex HistoryModel::indexForId(const QString &id) const
{
    for (int i = 0; i < rows.size(); ++i) if (rows[i].id == id && !id.isEmpty()) return index(i);
    return {};
}
void HistoryModel::touch(bool clearBoundary)
{
    ++revision;
    emit changed(clearBoundary);
    emit stateChanged();
}
bool HistoryModel::add(HistoryEntry entry)
{
    const auto settings = AppSettings::createSettings();
    entry.persistent = settings.value("history/mode", "persistent").toString() != "session";
    entry.state = entry.persistent ? SaveState::Pending : SaveState::Session;
    if (entry.fingerprint.isEmpty()) entry.fingerprint = contentFingerprint(entry);
    if (!entry.thumbnail.isNull()) cacheImage(thumbnailKey(entry.fingerprint), entry.thumbnail);
    entry.thumbnail = {};
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (auto &existing : entries) {
        if (existing.persistent == entry.persistent && existing.fingerprint == entry.fingerprint) {
            existing.lastCapturedAt = existing.retentionBaseAt = now;
            existing.metadataRevision = revision + 1;
            reorderPending = true;
            const auto id = existing.id;
            setCurrent(existing.fingerprint);
            touch();
            notifyEntry(id);
            return true;
        }
    }
    const qint64 incoming = entry.memoryBytes();
    const qint64 budget = 256ll * 1024 * 1024;
    if (incoming > budget) { emit feedback(QStringLiteral("历史容量已满，本次未加入历史。可保存到文件。")); return false; }
    while (transientBytes() + incoming > budget) {
        auto oldest = entries.end();
        for (auto it = entries.begin(); it != entries.end(); ++it)
            if (!it->favorite && (!it->persistent || !it->contentCommitted)
                && (oldest == entries.end() || it->activity() < oldest->activity())) oldest = it;
        if (oldest == entries.end()) { emit feedback(QStringLiteral("历史容量已满，本次未加入历史；收藏已保留。")); return false; }
        entries.erase(oldest);
    }
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.createdAt = entry.lastCapturedAt = entry.retentionBaseAt = now;
    entry.contentRevision = entry.metadataRevision = revision + 1;
    entry.pendingSinceMs = now;
    entry.contentCommitted = false;
    int insertion = 0;
    while (insertion < entries.size() && entries[insertion].favorite) ++insertion;
    entries.insert(insertion, entry);
    setCurrent(entry.fingerprint);
    enforceLimits();
    rebuild();
    touch();
    return true;
}
void HistoryModel::use(const QString &id)
{
    if (auto *entry = find(id)) {
        entry->lastUsedAt = QDateTime::currentMSecsSinceEpoch();
        entry->metadataRevision = revision + 1;
        reorderPending = true;
        // Do not reorder the source while the user is browsing.
        touch();
        notifyEntry(id);
    }
}
void HistoryModel::favorite(const QString &id)
{
    auto *entry = find(id);
    if (!entry) return;
    entry->favorite = !entry->favorite;
    entry->metadataRevision = revision + 1;
    if (entry->favorite) entry->favoriteOrder = QDateTime::currentMSecsSinceEpoch();
    else entry->lastUsedAt = entry->retentionBaseAt = QDateTime::currentMSecsSinceEpoch();
    enforceLimits();
    reorder();
    touch();
    notifyEntry(id);
}
void HistoryModel::remove(const QString &id)
{
    for (int i = 0; i < entries.size(); ++i) if (entries[i].id == id) {
        removed = entries.takeAt(i);
        removedPosition = i;
        undoTimer.start();
        emit undoChanged(true);
        rebuild();
        touch();
        return;
    }
}
void HistoryModel::undoRemove()
{
    if (removed.id.isEmpty()) return;
    entries.insert(qBound(0, removedPosition, int(entries.size())), removed);
    removed = {};
    undoTimer.stop();
    emit undoChanged(false);
    rebuild();
    touch();
    emit feedback(QStringLiteral("已撤销删除"));
}
void HistoryModel::clearIds(const QStringList &ids)
{
    const QSet<QString> selected(ids.cbegin(), ids.cend());
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &e) { return selected.contains(e.id); }), entries.end());
    removed = {};
    undoTimer.stop();
    emit undoChanged(false);
    ++generation;
    rebuild();
    touch(true);
}
void HistoryModel::filter(const QString &text, int type, bool favorites)
{
    if (query == text && typeFilter == type && onlyFavorites == favorites) return;
    query = text;
    typeFilter = type;
    onlyFavorites = favorites;
    rebuild();
}
void HistoryModel::reorder()
{
    reorderPending = false;
    auto sorted = entries;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        if (a.favorite != b.favorite) return a.favorite;
        return a.favorite ? a.favoriteOrder < b.favoriteOrder : a.activity() > b.activity();
    });
    bool same = sorted.size() == entries.size();
    for (int i = 0; same && i < sorted.size(); ++i) same = sorted[i].id == entries[i].id;
    if (!same) entries = std::move(sorted);
    rebuild();
}
void HistoryModel::rebuild()
{
    QList<Row> desired;
    const bool filtered = !query.isEmpty() || typeFilter || onlyFavorites;
    if (!filtered && favoriteCount()) desired << Row{{}, QStringLiteral("%1 收藏  %2").arg(favoritesCollapsed ? "▸" : "▾").arg(favoriteCount()), "favorites"};
    QString previousGroup;
    QHash<QString, int> groupOccurrences;
    for (const auto &entry : entries) {
        if (onlyFavorites && !entry.favorite) continue;
        if (typeFilter == 1 && entry.type != ContentType::Text && entry.type != ContentType::Html) continue;
        if (typeFilter == 2 && entry.type != ContentType::Image) continue;
        if (typeFilter == 3 && entry.type != ContentType::Files) continue;
        if (!query.isEmpty() && !entry.searchText().contains(query, Qt::CaseInsensitive)) continue;
        if (!filtered && entry.favorite && favoritesCollapsed) continue;
        if (!filtered && !entry.favorite) {
            const auto date = QDateTime::fromMSecsSinceEpoch(entry.activity()).date();
            const auto today = QDate::currentDate();
            const QString group = entry.activity() <= 0 ? QStringLiteral("时间未知")
                : date == today ? QStringLiteral("今天") : date == today.addDays(-1) ? QStringLiteral("昨天") : date.toString("yyyy-MM-dd");
            if (group != previousGroup) {
                desired << Row{{}, group, "date:" + group + ':' + QString::number(groupOccurrences[group]++)};
                previousGroup = group;
            }
        }
        desired << Row{entry.id, {}, "entry:" + entry.id};
    }
    bool same = desired.size() == rows.size();
    for (int i = 0; same && i < desired.size(); ++i) same = desired[i].key == rows[i].key && desired[i].header == rows[i].header;
    if (same) return;
    emit structureAboutToChange();
    QSet<QString> keys;
    for (const auto &row : desired) keys.insert(row.key);
    for (int i = rows.size() - 1; i >= 0; --i) if (!keys.contains(rows[i].key)) {
        beginRemoveRows({}, i, i); rows.removeAt(i); endRemoveRows();
    }
    for (int i = 0; i < desired.size(); ++i) {
        int existing = -1;
        for (int j = i; j < rows.size(); ++j) if (rows[j].key == desired[i].key) { existing = j; break; }
        if (existing < 0) { beginInsertRows({}, i, i); rows.insert(i, desired[i]); endInsertRows(); }
        else if (existing != i) { beginMoveRows({}, existing, existing, {}, i); rows.move(existing, i); endMoveRows(); }
        if (rows[i].header != desired[i].header) {
            rows[i].header = desired[i].header; emit dataChanged(index(i), index(i), {HeaderRole, Qt::DisplayRole});
        }
    }
    emit structureChanged();
}
void HistoryModel::setCurrent(const QString &signature)
{
    if (current == signature) return;
    const auto previous = current;
    current = signature;
    for (const auto &entry : entries)
        if (entry.fingerprint == previous || entry.fingerprint == current) notifyEntry(entry.id, {CurrentRole});
}
void HistoryModel::setLoaded(const LoadResult &result)
{
    // Events accepted during background startup must survive loading.
    HistoryEntries pending;
    for (const auto &entry : entries)
        if (!entry.persistent || !entry.contentCommitted || entry.metadataRevision > entry.committedRevision) pending << entry;
    entries = result.entries;
    for (auto &entry : entries) {
        entry.contentCommitted = entry.state == SaveState::Saved;
        if (!entry.thumbnail.isNull()) cacheImage(thumbnailKey(entry.fingerprint), entry.thumbnail);
        entry.thumbnail = {};
    }
    for (const auto &entry : pending) {
        auto existing = std::find_if(entries.begin(), entries.end(), [&](const auto &e) {
            return e.id == entry.id || (e.persistent == entry.persistent && e.fingerprint == entry.fingerprint);
        });
        if (existing == entries.end()) entries << entry;
        else {
            existing->lastCapturedAt = qMax(existing->lastCapturedAt, entry.lastCapturedAt);
            existing->lastUsedAt = qMax(existing->lastUsedAt, entry.lastUsedAt);
            existing->metadataRevision = qMax(existing->metadataRevision, entry.metadataRevision);
            if (entry.metadataRevision > entry.committedRevision) { existing->favorite = entry.favorite; existing->favoriteOrder = entry.favoriteOrder; }
        }
    }
    generation = result.generation;
    error = result.error;
    writable = result.writable;
    ready = true;
    reorder();
    emit stateChanged();
    if (revision) emit changed(false);
}
void HistoryModel::saved(const SaveResult &result)
{
    if (result.generation != generation || result.revision < committedRevision) return;
    if (!result.error.isEmpty()) {
        error = result.error;
        failedRevision = result.revision;
        for (auto &entry : entries) if (entry.persistent && !entry.contentCommitted && entry.contentRevision <= result.revision
            && result.attemptedIds.contains(entry.id)) {
            entry.state = SaveState::Failed; notifyEntry(entry.id);
        }
        emit stateChanged();
        return;
    }
    // A committed older snapshot already protects its content; later metadata remains dirty.
    for (const auto &saved : result.entries) if (auto *entry = find(saved.id)) {
        if (entry->fingerprint == saved.fingerprint) {
            const bool contentWasSaved = entry->contentCommitted;
            entry->imageFile = saved.imageFile;
            entry->imageBytes = saved.imageBytes;
            entry->committedRevision = qMax(entry->committedRevision, saved.metadataRevision);
            entry->contentCommitted = true;
            entry->state = SaveState::Saved;
            entry->image = {};
            if (!contentWasSaved) notifyEntry(entry->id);
        }
    }
    committedRevision = qMax(committedRevision, result.revision);
    if (failedRevision <= result.revision) { error.clear(); failedRevision = 0; }
    bool structureChanged = false;
    if (result.revision == revision) {
        for (const auto &id : result.evictedIds) {
            structureChanged |= find(id) != nullptr;
            entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &e) { return e.id == id; }), entries.end());
        }
        for (auto it = promotions.begin(); it != promotions.end();) {
            const auto *target = find(it.value());
            if (target && target->state == SaveState::Saved) {
                const auto source = it.key();
                entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &e) { return e.id == source; }), entries.end());
                structureChanged = true;
                it = promotions.erase(it);
            } else ++it;
        }
    }
    if (structureChanged) rebuild();
    emit stateChanged();
}
void HistoryModel::enforceLimits()
{
    const auto settings = AppSettings::createSettings();
    const int limit = AppSettings::normalizeHistoryMaxItems(settings.value(AppSettings::kHistoryMaxItems, 30).toInt());
    const int days = settings.value("history/retentionDays", 0).toInt();
    const qint64 cutoff = QDateTime::currentMSecsSinceEpoch() - qint64(days) * 86400000;
    for (bool persistent : {false, true}) {
        HistoryEntries candidates;
        for (const auto &entry : entries) if (!entry.favorite && entry.persistent == persistent) candidates << entry;
        std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.activity() > b.activity(); });
        QSet<QString> remove;
        for (int i = 0; i < candidates.size(); ++i) {
            const auto &entry = candidates[i];
            if (i >= limit || (days > 0 && entry.retentionBaseAt > 0 && entry.retentionBaseAt < cutoff)) remove.insert(entry.id);
        }
        entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &e) { return remove.contains(e.id); }), entries.end());
    }
}
void HistoryModel::setFavoritesCollapsed(bool collapsed)
{
    favoritesCollapsed = collapsed;
    AppSettings::createSettings().setValue("history/favoritesCollapsed", collapsed);
    rebuild();
}
void HistoryModel::applyPolicy()
{
    const auto countBefore = entries.size();
    enforceLimits();
    if (entries.size() != countBefore) { rebuild(); touch(); }
}
int HistoryModel::matches() const { int n = 0; for (const auto &row : rows) if (!row.id.isEmpty()) ++n; return n; }
int HistoryModel::favoriteCount() const { int n = 0; for (const auto &e : entries) n += e.favorite; return n; }
QStringList HistoryModel::protectedFiles() const
{
    return removed.imageFile.isEmpty() ? QStringList() : QStringList{removed.imageFile};
}
qint64 HistoryModel::transientBytes() const
{
    qint64 size = removed.memoryBytes();
    QSet<QString> seen;
    for (const auto &e : entries)
        if ((!e.persistent || !e.contentCommitted) && !seen.contains(e.fingerprint)) {
            seen.insert(e.fingerprint); size += e.memoryBytes();
        }
    return size;
}
int HistoryModel::unsavedCount() const
{
    int n = 0;
    for (const auto &entry : entries) if (entry.persistent && !entry.contentCommitted && entry.contentRevision > 0) ++n;
    return n;
}
bool HistoryModel::promote(const QString &id)
{
    const auto *source = find(id);
    if (!source || source->persistent) return false;
    auto promoted = *source;
    for (auto &target : entries) if (target.persistent && target.fingerprint == promoted.fingerprint) {
        target.favorite |= promoted.favorite;
        target.favoriteOrder = target.favoriteOrder ? target.favoriteOrder : promoted.favoriteOrder;
        target.lastCapturedAt = qMax(target.lastCapturedAt, promoted.lastCapturedAt);
        target.lastUsedAt = qMax(target.lastUsedAt, promoted.lastUsedAt);
        target.retentionBaseAt = qMax(target.retentionBaseAt, promoted.retentionBaseAt);
        if (promoted.createdAt > 0 && (target.createdAt <= 0 || promoted.createdAt < target.createdAt)) target.createdAt = promoted.createdAt;
        promotions.insert(id, target.id);
        target.metadataRevision = revision + 1;
        rebuild();
        touch();
        return true;
    }
    promoted.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    promoted.persistent = true;
    promoted.state = SaveState::Pending;
    promoted.contentCommitted = false;
    promoted.contentRevision = promoted.metadataRevision = revision + 1;
    promoted.pendingSinceMs = QDateTime::currentMSecsSinceEpoch();
    entries << promoted;
    promotions.insert(id, promoted.id);
    rebuild();
    touch();
    return true;
}

void HistoryModel::thumbnailReady(const QString &id, const QImage &image)
{
    if (!image.isNull()) pendingThumbnails.remove(id);
    auto *entry = find(id);
    if (!entry) return;
    if (image.isNull() && entry->error.isEmpty()) entry->error = QStringLiteral("缩略图无法读取，可打开详情重试");
    if (!image.isNull()) cacheImage(thumbnailKey(entry->fingerprint), image);
    const auto row = indexForId(id);
    if (row.isValid()) emit dataChanged(row, row, {EntryRole});
}

void HistoryModel::notifyEntry(const QString &id, const QList<int> &roles)
{
    const auto row = indexForId(id);
    if (row.isValid()) emit dataChanged(row, row, roles);
}
bool HistoryModel::savingSlowly() const
{
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (const auto &entry : entries)
        if (entry.persistent && !entry.contentCommitted && entry.state == SaveState::Pending
            && entry.pendingSinceMs > 0 && now - entry.pendingSinceMs >= 1000) return true;
    return false;
}
int HistoryModel::nextPendingNoticeMs() const
{
    int delay = -1;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (const auto &entry : entries)
        if (entry.persistent && !entry.contentCommitted && entry.state == SaveState::Pending && entry.pendingSinceMs > 0) {
            const auto remaining = 1000 - (now - entry.pendingSinceMs);
            if (remaining > 0) delay = delay < 0 ? int(remaining) : qMin(delay, int(remaining));
        }
    return delay;
}
void HistoryModel::refreshPendingRows()
{
    for (const auto &entry : entries) if (entry.persistent && !entry.contentCommitted) notifyEntry(entry.id);
}
