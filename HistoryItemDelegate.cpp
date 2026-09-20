#include "HistoryItemDelegate.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QEvent>
#include <QFontMetrics>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QtMath>
#include <QTextLayout>

namespace {

qint64 timestampMs(const QModelIndex &index)
{
    return index.data(HistoryItemDelegate::TimestampRole).toLongLong();
}

QString timeBadgeText(const QModelIndex &index)
{
    return QDateTime::fromMSecsSinceEpoch(timestampMs(index)).toString(QStringLiteral("HH:mm"));
}

QRect cardRect(const QRect &itemRect)
{
    return itemRect.adjusted(1, 0, -1, -HistoryItemDelegate::kItemSpacing);
}

QFont uiFont(int pixelSize, bool semibold = false)
{
    QFont font;
    font.setFamilies({QStringLiteral("Segoe UI Variable Text"),
                      QStringLiteral("Microsoft YaHei UI"),
                      QStringLiteral("Microsoft YaHei")});
    font.setPixelSize(pixelSize);
    font.setWeight(semibold ? QFont::DemiBold : QFont::Normal);
    font.setStyleStrategy(QFont::PreferAntialias);
    return font;
}

QFont badgeFont()
{
    return uiFont(11, true);
}

QFont itemTextFont()
{
    return uiFont(13);
}

QString stripHtmlTags(const QString &html)
{
    QString text = html;
    static const QRegularExpression tagPattern(QStringLiteral("<[^>]*>"));
    text.replace(tagPattern, QStringLiteral(" "));
    static const QRegularExpression spacePattern(QStringLiteral("[ \\t]{2,}"));
    text.replace(spacePattern, QStringLiteral(" "));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    return text.trimmed();
}

QRect badgeRect(const QRect &card, const QFontMetrics &fm, const QString &text)
{
    const int width = fm.horizontalAdvance(text) + 16;
    return QRect(card.left() + 8, card.top() + HistoryItemDelegate::kTopPadding, width,
                 HistoryItemDelegate::kBadgeHeight);
}

QPolygonF starPolygon(const QPointF &center, qreal outerRadius)
{
    QPolygonF star;
    const qreal innerRadius = outerRadius * 0.42;
    for (int i = 0; i < 10; ++i) {
        const qreal angle = qDegreesToRadians(qreal(-90 + i * 36));
        const qreal radius = (i % 2 == 0) ? outerRadius : innerRadius;
        star << center + QPointF(qCos(angle) * radius, qSin(angle) * radius);
    }
    return star;
}

QRect contentRect(const QRect &card)
{
    using D = HistoryItemDelegate;
    const int top = card.top() + D::kTopPadding + D::kBadgeHeight + D::kBadgeGap;
    return QRect(card.left() + 8, top, card.width() - 16,
                 card.bottom() - D::kBottomPadding - top + 1);
}

// 把原始文本按 maxWidth 软换行，最多 maxLines 行，超出部分在末行加省略号。
QString buildMultilinePreview(const QString &input, const QFontMetrics &fontMetrics,
                              const QFont &font, int maxWidth, int maxLines)
{
    QString text = input;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    if (text.isEmpty() || maxWidth <= 0 || maxLines <= 0) {
        return QString();
    }

    QStringList wrappedLines;
    bool truncated = false;
    const QStringList paragraphs = text.split(QLatin1Char('\n'));

    for (int i = 0; i < paragraphs.size(); ++i) {
        const QString paragraph = paragraphs.at(i);
        if (paragraph.isEmpty()) {
            if (wrappedLines.size() < maxLines) {
                wrappedLines.append(QString());
                continue;
            }
            truncated = true;
            break;
        }

        QTextLayout textLayout(paragraph, font);
        textLayout.beginLayout();
        while (true) {
            QTextLine line = textLayout.createLine();
            if (!line.isValid()) {
                break;
            }

            line.setLineWidth(maxWidth);
            const QString segment = paragraph.mid(line.textStart(), line.textLength());
            if (wrappedLines.size() < maxLines) {
                wrappedLines.append(segment);
            } else {
                truncated = true;
                break;
            }
        }
        textLayout.endLayout();

        if (truncated) {
            break;
        }

        if (i < paragraphs.size() - 1 && wrappedLines.size() >= maxLines) {
            truncated = true;
            break;
        }
    }

    if (wrappedLines.isEmpty()) {
        return QString();
    }

    if (truncated) {
        wrappedLines.last() = fontMetrics.elidedText(wrappedLines.last() + QStringLiteral(" ..."),
                                                     Qt::ElideRight, maxWidth);
    }

    return wrappedLines.join(QLatin1Char('\n'));
}

int imagePreviewHeight(const QPixmap &pixmap, int maxWidth)
{
    using D = HistoryItemDelegate;
    if (pixmap.isNull() || pixmap.width() <= 0 || pixmap.height() <= 0) {
        return 40;
    }
    const qreal scale = qMin(maxWidth / qreal(pixmap.width()), D::kMaxImageHeight / qreal(pixmap.height()));
    return qMax(24, qRound(pixmap.height() * scale));
}

} // namespace


QString HistoryItemDelegate::previewText(const QVariant &data, int itemType)
{
    switch (itemType) {
    case TypeFiles:
        return data.toStringList().join(QLatin1Char('\n'));
    case TypeHtml:
        return stripHtmlTags(data.toString());
    default:
        return data.toString();
    }
}

QString HistoryItemDelegate::searchableText(const QVariant &data, int itemType)
{
    if (itemType == TypeImage) {
        return QString();
    }
    return previewText(data, itemType);
}

HistoryItemDelegate::HistoryItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent), palette_(AppSettings::getDarkThemePalette())
{
}

void HistoryItemDelegate::setPalette(const AppSettings::ThemePalette &palette)
{
    palette_ = palette;
    if (auto *view = qobject_cast<QAbstractItemView *>(parent())) {
        view->viewport()->update();
    }
}

QRect HistoryItemDelegate::starRect(const QRect &card)
{
    const int size = 18;
    return QRect(card.right() - 6 - size, card.top() + kTopPadding - 1, size, size);
}

QSize HistoryItemDelegate::sizeHint(const QStyleOptionViewItem &option,
                                    const QModelIndex &index) const
{
    int viewWidth = 250;
    if (auto *view = qobject_cast<QAbstractItemView *>(const_cast<QWidget *>(option.widget))) {
        viewWidth = qMax(160, view->viewport()->width());
    }

    const QRect card = cardRect(QRect(0, 0, viewWidth, 0));
    const QRect content = contentRect(card);
    const QVariant data = index.data(DataRole);
    const int itemType = index.data(TypeRole).toInt();

    int bodyHeight = 40;
    if (itemType == TypeImage) {
        bodyHeight = imagePreviewHeight(data.value<QPixmap>(), content.width());
    } else {
        const QFont font = itemTextFont();
        const QFontMetrics fm(font);
        const QString preview =
            buildMultilinePreview(previewText(data, itemType), fm, font, content.width(), kMaxTextLines);
        const int lines = qMax(1, preview.isEmpty() ? 1 : preview.count(QLatin1Char('\n')) + 1);
        bodyHeight = lines * fm.lineSpacing();
    }

    const int height = qMax(72, kTopPadding + kBadgeHeight + kBadgeGap + bodyHeight
                                    + kBottomPadding + kItemSpacing);
    return QSize(viewWidth, height);
}

void HistoryItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                const QModelIndex &index) const
{
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRect card = cardRect(option.rect);
    const bool hovered = option.state & QStyle::State_MouseOver;
    const bool favorite = index.data(FavoriteRole).toBool();
    const bool onClipboard = index.data(ClipboardRole).toBool();
    const int itemType = index.data(TypeRole).toInt();

    // 收藏=金框常驻；当前剪贴板内容/悬停=文字色描边；其余无边框。
    const QColor gold(QStringLiteral("#F0A30A"));
    QColor frameColor;
    if (favorite) {
        frameColor = gold;
    } else if (onClipboard || hovered) {
        frameColor = QColor(palette_.text);
    }

    painter->setPen(frameColor.isValid() ? QPen(frameColor, 1.2) : QPen(Qt::NoPen));
    painter->setBrush(QColor(hovered ? palette_.cardHover : palette_.secondaryBackground));
    painter->drawRoundedRect(card, kCardRadius, kCardRadius);

    const QFont bFont = badgeFont();
    const QFontMetrics bFm(bFont);

    // 时间徽章
    const QString timeText = timeBadgeText(index);
    const QRect badge = badgeRect(card, bFm, timeText);

    painter->setPen(QPen(QColor(palette_.buttonHover), 1.0));
    painter->setBrush(QColor(palette_.background));
    painter->drawRoundedRect(badge, 7, 7);
    painter->setFont(bFont);
    painter->setPen(QColor(palette_.text));
    painter->drawText(badge, Qt::AlignCenter, timeText);

    // 常驻五角星：收藏为金色实心，否则为空心（悬停可点击收藏）。
    const QRect star = starRect(card);
    const QPolygonF starShape =
        starPolygon(QPointF(star.center()) + QPointF(0.5, 0.5), star.width() / 2.0 - 1.0);
    if (favorite) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(gold);
        painter->drawPolygon(starShape);
    } else {
        painter->setPen(QPen(QColor(hovered ? palette_.text : palette_.secondaryText), 1.2));
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(starShape);
    }

    const QRect content = contentRect(card);
    const QVariant data = index.data(DataRole);
    if (itemType == TypeImage) {
        const QPixmap pixmap = data.value<QPixmap>();
        if (!pixmap.isNull()) {
            const QPixmap preview = pixmap.scaled(content.width(), kMaxImageHeight,
                                                  Qt::KeepAspectRatio, Qt::SmoothTransformation);
            painter->drawPixmap(
                QRect(content.center() - QPoint(preview.width() / 2, preview.height() / 2),
                      preview.size()),
                preview);
        }
    } else {
        const QFont font = itemTextFont();
        const QFontMetrics fm(font);
        const QString preview =
            buildMultilinePreview(previewText(data, itemType), fm, font, content.width(), kMaxTextLines);
        painter->setFont(font);
        painter->setPen(QColor(palette_.text));
        painter->drawText(content, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, preview);
    }
}

bool HistoryItemDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                      const QStyleOptionViewItem &option,
                                      const QModelIndex &index)
{
    Q_UNUSED(model);
    auto *view = qobject_cast<QAbstractItemView *>(const_cast<QWidget *>(option.widget));
    const QRect card = cardRect(option.rect);

    switch (event->type()) {
    case QEvent::MouseMove: {
        if (!view) {
            break;
        }
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        const bool onStar = starRect(card).contains(mouseEvent->pos());
        view->viewport()->setCursor(onStar ? Qt::PointingHandCursor : Qt::ArrowCursor);

        if (hoveredIndex_ != index) {
            const QPersistentModelIndex previous = hoveredIndex_;
            hoveredIndex_ = index;
            hoverOnStar_ = onStar;
            if (previous.isValid()) {
                view->viewport()->update(view->visualRect(QModelIndex(previous)));
            }
            view->viewport()->update(view->visualRect(index));
        } else if (onStar != hoverOnStar_) {
            hoverOnStar_ = onStar;
            // 悬停时星星描边加深，需要局部重绘
            view->viewport()->update(view->visualRect(index));
        }
        break;
    }
    case QEvent::Leave: {
        hoverOnStar_ = false;
        if (view && hoveredIndex_.isValid()) {
            const QPersistentModelIndex previous = hoveredIndex_;
            hoveredIndex_ = QPersistentModelIndex();
            view->viewport()->update(view->visualRect(QModelIndex(previous)));
        }
        break;
    }
    case QEvent::MouseButtonRelease: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton && starRect(card).contains(mouseEvent->pos())) {
            emit favoriteRequested(index);
            return true;
        }
        break;
    }
    default:
        break;
    }

    return QStyledItemDelegate::editorEvent(event, model, option, index);
}
