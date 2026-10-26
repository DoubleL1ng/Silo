#pragma once
#include "AppSettings.h"
#include <QCache>
#include <QStyledItemDelegate>
struct HistoryEntry;
class HistoryItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit HistoryItemDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}
    void setPalette(const AppSettings::ThemePalette &palette) { colors = palette; }
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;
signals:
    void favoriteRequested(const QString &id);
    void moreRequested(const QString &id);
private:
    AppSettings::ThemePalette colors = AppSettings::getLightThemePalette();
    // Repainting and panel animation must not repeatedly parse the same HTML.
    mutable QCache<QString, QString> previews{128 * 1024};
    mutable QCache<QString, int> heights{256};
    QString previewText(const HistoryEntry &entry) const;
    QString pressedId;
    int pressedAction = 0;
};
