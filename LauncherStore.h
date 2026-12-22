#pragma once

#include "LauncherEntry.h"
#include <QObject>
#include <QThread>
#include <optional>

// All filesystem work runs on one FIFO worker. Pending snapshots are coalesced,
// so an older completed write can never replace a newer completed write.
class LauncherStore final : public QObject {
    Q_OBJECT
public:
    explicit LauncherStore(QObject *parent = nullptr);
    ~LauncherStore() override;
    static QString storagePath();
    void load();
    void save(const QList<LauncherEntry> &entries, quint64 revision);
    bool busy() const;
signals:
    void loaded(const QList<LauncherEntry> &entries, const QString &error);
    void saved(quint64 revision, const QString &error);
private:
    struct SaveRequest {
        QList<LauncherEntry> entries;
        quint64 revision = 0;
    };
    void startNextSave();
    QThread m_thread;
    QObject *m_worker = nullptr;
    QString m_path;
    std::optional<SaveRequest> m_pending;
    bool m_loading = false;
    bool m_saving = false;
    bool m_writable = false;
    quint64 m_runningRevision = 0;
    quint64 m_savedRevision = 0;
};