#pragma once
#include "LauncherEntry.h"
#include <QWidget>
#include <memory>

class LauncherPage : public QWidget {
    Q_OBJECT
public:
    explicit LauncherPage(QWidget *parent = nullptr);
    ~LauncherPage() override;
    void focusSearch();
    bool escapeSearch();
    void focusPage();
    bool holdsOpen() const;
    bool hasPendingChanges() const;
    QString storageError() const;
    bool flush(int timeoutMs = 1500);
    void refreshTheme();
signals:
    void launchRequested(const QString &requestId);
    void launchCompleted(const QString &requestId, bool accepted);
    void feedback(const QString &text);
    void holdChanged();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
    void refreshState();
    void requestVisibleIcons();
    void selectEntry(const QString &id);
    void addEntries(const QList<LauncherEntry> &entries);
    void addPaths(const QStringList &paths);
    void openAddDialog();
    void launchEntry(const QString &id);
    void openMenu(const QPoint &position);
    void refreshIcon(const QString &id);
    void editEntry(const QString &id, bool chooseLocationOnly = false);
};
