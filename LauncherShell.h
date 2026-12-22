#pragma once

#include "LauncherEntry.h"
#include <QImage>
#include <QObject>
#include <memory>

class LauncherShellPrivate;

// Windows integration stays asynchronous so opening the sidebar never waits on
// shell extensions, icon extraction or a slow application's startup.
class LauncherShell : public QObject {
    Q_OBJECT
public:
    explicit LauncherShell(QObject *parent = nullptr);
    ~LauncherShell() override;

    QList<LauncherEntry> cachedCatalog() const;
    bool hasCatalogCache() const;
    bool catalogScanInProgress() const;
    void scanStartMenu();
    void requestIcon(const QString &path, int size = 32, qreal dpr = 1.0, bool refresh = false);
    void launch(const QString &id, const QString &path);

signals:
    void catalogReady(const QList<LauncherEntry> &entries, const QString &error);
    void iconReady(const QString &path, const QImage &image);
    void launchFinished(const QString &id, bool accepted, const QString &error, bool cancelled);

private:
    std::unique_ptr<LauncherShellPrivate> d;
};
