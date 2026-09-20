#pragma once

#include "AppSettings.h"

#include <QPersistentModelIndex>
#include <QStyledItemDelegate>
#include <QVariant>

// 剪贴板历史条目绘制：卡片背景 + 时间徽章 + 预览 + 常驻收藏五角星。
// 描边规则：收藏=金框常驻，当前剪贴板内容/悬停=文字色描边。
class HistoryItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    enum Roles {
        DataRole = Qt::UserRole,          // QString 文本 / QPixmap 图片 / QStringList 文件路径 / QString HTML
        TimestampRole = Qt::UserRole + 1, // qint64 毫秒时间戳
        FavoriteRole = Qt::UserRole + 2,  // bool 收藏置顶
        TypeRole = Qt::UserRole + 3,      // ItemType
        ClipboardRole = Qt::UserRole + 4, // bool 当前剪贴板内容（常驻描边）
    };

    enum ItemType {
        TypeText = 0,
        TypeImage = 1,
        TypeFiles = 2,
        TypeHtml = 3,
    };

    static constexpr int kItemSpacing = 8;   // 卡片底部间隔
    static constexpr int kCardRadius = 6;
    static constexpr int kTopPadding = 6;
    static constexpr int kBadgeHeight = 20;
    static constexpr int kBadgeGap = 6;
    static constexpr int kBottomPadding = 8;
    static constexpr int kMaxTextLines = 4;
    static constexpr int kMaxImageHeight = 260;

    explicit HistoryItemDelegate(QObject *parent = nullptr);

    void setPalette(const AppSettings::ThemePalette &palette);

    // 条目在无图标场景下使用的展示文本（文件路径拼接 / HTML 去标签）。
    static QString previewText(const QVariant &data, int itemType);
    // 用于搜索过滤的可匹配文本。
    static QString searchableText(const QVariant &data, int itemType);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                     const QModelIndex &index) override;

signals:
    void favoriteRequested(const QModelIndex &index);

private:
    static QRect starRect(const QRect &card);

    AppSettings::ThemePalette palette_;
    mutable QPersistentModelIndex hoveredIndex_;
    mutable bool hoverOnStar_ = false;
};
