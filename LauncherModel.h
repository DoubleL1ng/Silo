#pragma once

#include "LauncherEntry.h"
#include <QAbstractListModel>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QTimer>

class LauncherStore;

class LauncherModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, PathRole };
    explicit LauncherModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    const QList<LauncherEntry> &entries() const { return m_entries; }
    LauncherEntry entry(const QString &id) const;
    QString idAt(const QModelIndex &index) const;
    QStringList addEntries(const QList<LauncherEntry> &entries);
    bool editEntry(const QString &id, const QString &name, const QString &path);
    void removeEntry(const QString &id);
    void undoRemove();
    bool canUndo() const { return !m_removed.id.isEmpty(); }
    bool moveEntry(const QString &id, const QString &beforeId);
    void setIcon(const QString &path, const QImage &image);
    void load();
    bool hasPendingChanges() const { return m_revision > m_savedRevision; }
    bool writable() const { return m_ready && m_writable; }
    QString error() const { return m_error; }
    bool flush(int timeoutMs = 1500);
    void retry();
signals:
    void changed();
    void stateChanged();
    void undoChanged(bool available);
    void feedback(const QString &text);
private:
    int rowForId(const QString &id) const;
    bool containsPath(const QString &path, const QString &exceptId = {}) const;
    bool allowEdit();
    void touch();
    void clearUndo();
    LauncherStore *m_store;
    QList<LauncherEntry> m_entries;
    QHash<QString, QIcon> m_icons;
    QTimer m_undoTimer;
    LauncherEntry m_removed;
    QString m_removedNextId;
    int m_removedPosition = -1;
    bool m_loading = false;
    bool m_ready = false;
    bool m_writable = false;
    QString m_error;
    quint64 m_revision = 0;
    quint64 m_savedRevision = 0;
};