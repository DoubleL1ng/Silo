#pragma once
#include "AppSettings.h"
#include <QListView>
#include <QHash>
#include <QTimer>
#include <functional>
class QMimeData;
class QPainter;
class QIcon;
class QColor;
class AppDelegate;
namespace LauncherUi {
QString pathKey(const QString &path);
bool supportedPath(const QString &path);
QStringList mimePaths(const QMimeData *mime);
void paintAppIcon(QPainter *p, const QRect &rect, const QIcon &icon, const QColor &color);
}
class LauncherGrid final : public QListView {
public:
    explicit LauncherGrid(QWidget *parent);
    void setTheme(const AppSettings::ThemePalette &colors);
    void setFailure(const QString &id, const QString &message);
    QString failure(const QString &id) const;
    QPair<int, int> visibleRows(int bufferRows = 1) const;
    QString pressedEntry() const { return pressedId; }
    std::function<void(const QString &)> openEntry, removeEntry;
    std::function<void(const QString &, const QString &)> moveEntry;
    std::function<void(const QStringList &)> addFiles;
    std::function<void(bool)> dragState;
    std::function<bool()> allowReorder, allowAdd;
    std::function<void()> reorderUnavailable, viewportChanged;
protected:
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;
private:
    void updateGrid();
    void updateDropPosition(const QPoint &position);
    void updateDragState();
    void endHoverDrag();
    AppDelegate *delegate;
    AppSettings::ThemePalette colors;
    QHash<QString, QString> failures;
    QTimer edgeTimer;
    QString pressedId;
    QPoint pressPoint, dragPoint;
    int dropRow = -1;
    bool internalDrag = false, hoveringDrag = false, internalHover = false, reportedDrag = false;
};
