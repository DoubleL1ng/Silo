#include "HistoryItemDelegate.h"
#include "HistoryModel.h"
#include "UiIcons.h"
#include <QFileInfo>
#include <QAbstractItemView>
#include <QCursor>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QtMath>

namespace {
// Card geometry. The action hit areas (star / more) sit inside the header row
// and must stay in sync with editorEvent and MainWindow's click guard.
constexpr int kCardGap = 8;        // vertical space between cards
constexpr int kHeader = 32;        // header row: type, badges, time, actions
constexpr int kTextPad = 12;       // horizontal / bottom padding for text bodies
constexpr int kImagePad = 10;      // padding around image thumbnails
constexpr qreal kRadius = 10;

QRect cardRect(const QRect &row) { return row.adjusted(1, 1, -1, -(kCardGap + 1)); }

QPainterPath favoriteStar(const QPointF &center, qreal outer = 7.5)
{
    QPainterPath path;
    constexpr qreal pi = 3.14159265358979323846;
    const qreal inner = outer * 0.47;
    for (int point = 0; point < 10; ++point) {
        const qreal radius = point % 2 == 0 ? outer : inner;
        const qreal angle = -pi / 2 + point * pi / 5;
        const QPointF vertex = center + QPointF(qCos(angle) * radius, qSin(angle) * radius);
        if (point == 0) path.moveTo(vertex); else path.lineTo(vertex);
    }
    path.closeSubpath();
    return path;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

QColor withAlpha(QColor color, int alpha) { color.setAlpha(alpha); return color; }

// Small rounded pill used for status badges in the header row. Returns its width.
int drawPill(QPainter *p, int x, int centerY, const QString &text, const QColor &color, int fillAlpha)
{
    const int width = p->fontMetrics().horizontalAdvance(text) + 12;
    const QRect pill(x, centerY - 10, width, 20);
    p->setPen(Qt::NoPen); p->setBrush(withAlpha(color, fillAlpha)); p->drawRoundedRect(pill, 6, 6);
    p->setPen(color); p->drawText(pill, Qt::AlignCenter, text);
    return width;
}
}

QString HistoryItemDelegate::previewText(const HistoryEntry &entry) const
{
    const QString key = entry.id + ':' + entry.fingerprint;
    if (const auto *cached = entry.fingerprint.isEmpty() ? nullptr : previews.object(key)) return *cached;
    // Bound only the visual preview; clipboard content remains untouched.
    const QString text = entry.preview().left(4096);
    if (!entry.fingerprint.isEmpty()) previews.insert(key, new QString(text), qMax(1, int(text.size() * 2)));
    return text;
}

QSize HistoryItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *view = qobject_cast<const QAbstractItemView *>(parent());
    const int width = qMax(120, view ? view->viewport()->width() : option.rect.width());
    if (!index.data(HistoryModel::HeaderRole).toString().isEmpty()) return QSize(width, 34);
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    const int chrome = kCardGap + 2 + kHeader; // gap + card inset + header row
    if (entry.type == ContentType::Image) {
        const int contentWidth = qMax(80, width - 2 - kImagePad * 2);
        const QSize imageSize = entry.imageSize.isValid() ? entry.imageSize : entry.thumbnail.size();
        const int bodyHeight = imageSize.isValid() && imageSize.width() > 0
            ? qBound(88, qRound(qreal(contentWidth) * imageSize.height() / imageSize.width()), 176) : 132;
        return QSize(width, chrome + bodyHeight + kImagePad);
    }
    const int contentWidth = qMax(80, width - 2 - kTextPad * 2);
    int bodyHeight = 44;
    if (entry.type == ContentType::Files) {
        bodyHeight = entry.urls.size() > 1 ? 64 : 42;
    } else {
        QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::Normal);
        const QString key = entry.id + ':' + entry.fingerprint + ':' + QString::number(contentWidth) + ':' + font.key();
        if (const auto *cached = entry.fingerprint.isEmpty() ? nullptr : heights.object(key)) bodyHeight = *cached;
        else {
            QString text = previewText(entry); text.replace('\n', QChar::LineSeparator);
            QTextLayout layout(text, font);
            QTextOption opts; opts.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere); layout.setTextOption(opts);
            layout.beginLayout();
            qreal height = 0;
            for (int count = 0; count < 4; ++count) {
                auto line = layout.createLine();
                if (!line.isValid()) break;
                line.setLineWidth(contentWidth);
                height += qMax(qreal(21), line.height());
            }
            layout.endLayout();
            bodyHeight = qMax(21, qCeil(height));
            if (!entry.fingerprint.isEmpty()) heights.insert(key, new int(bodyHeight));
        }
    }
    return QSize(width, chrome + bodyHeight + kTextPad);
}

void HistoryItemDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QString header = index.data(HistoryModel::HeaderRole).toString();
    if (!header.isEmpty()) {
        p->setPen(QColor(colors.secondaryText));
        QFont font = option.font; font.setPixelSize(13); font.setWeight(QFont::Normal); p->setFont(font);
        p->drawText(option.rect.adjusted(4, 4, -4, 0), Qt::AlignVCenter, header);
        p->restore(); return;
    }
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hover = option.state.testFlag(QStyle::State_MouseOver);
    const bool current = index.data(HistoryModel::CurrentRole).toBool();
    const bool light = QColor(colors.secondaryBackground).lightnessF() > 0.5;
    const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
    const QColor accent(colors.accent), text(colors.text), secondary(colors.secondaryText), border(colors.border);
    const QColor surface(colors.secondaryBackground);
    const QRect card = cardRect(option.rect);
    const QRectF cardF = QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5);

    // Surface: soft elevation in light mode, hairline border in dark mode.
    if (light && !selected) {
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(15, 23, 42, hover ? 16 : 10)); p->drawRoundedRect(cardF.translated(0, 1.5), kRadius, kRadius);
    }
    const QColor fill = selected ? mix(surface, accent, light ? 0.07 : 0.13) : hover ? QColor(colors.cardHover) : surface;
    QColor outline = selected ? accent : light ? withAlpha(border, hover ? 255 : 190) : (hover ? mix(border, secondary, 0.25) : border);
    p->setBrush(fill); p->setPen(QPen(outline, 1));
    p->drawRoundedRect(cardF, kRadius, kRadius);

    // The entry currently on the system clipboard gets an accent rail.
    if (current) {
        p->setPen(Qt::NoPen); p->setBrush(accent);
        p->drawRoundedRect(QRectF(card.left() + 2.5, card.top() + 12, 3, card.height() - 24), 1.5, 1.5);
    }

    // ---- Header row: [icon] type · badges ............ time [★][⋯]
    QFont small = option.font; small.setPixelSize(12); small.setWeight(QFont::Normal); p->setFont(small);
    const int headerMid = card.top() + kHeader / 2 + 1;
    const QRect starRect(card.right() - 66, card.top(), 32, 32);
    const QRect moreRect(card.right() - 34, card.top(), 32, 32);
    const bool showActions = hover || selected;

    const QString time = entry.activity() > 0 ? QDateTime::fromMSecsSinceEpoch(entry.activity()).toString("HH:mm") : QString();
    const int timeWidth = p->fontMetrics().horizontalAdvance(time);
    const int timeRight = showActions ? starRect.left() - 2 : card.right() - kTextPad;
    p->setPen(secondary);
    p->drawText(QRect(timeRight - timeWidth, card.top(), timeWidth, kHeader + 2), Qt::AlignVCenter | Qt::AlignRight, time);
    int leftLimit = timeRight - timeWidth - 8;

    if (showActions) {
        if (hover) {
            if (const auto *view = qobject_cast<const QAbstractItemView *>(parent())) {
                const QPoint cursorPos = view->viewport()->mapFromGlobal(QCursor::pos());
                const QColor hoverBg = withAlpha(border, light ? 140 : 120);
                if (starRect.contains(cursorPos)) {
                    p->setPen(Qt::NoPen); p->setBrush(hoverBg);
                    p->drawRoundedRect(starRect.adjusted(2, 2, -2, -2), 6, 6);
                } else if (moreRect.contains(cursorPos)) {
                    p->setPen(Qt::NoPen); p->setBrush(hoverBg);
                    p->drawRoundedRect(moreRect.adjusted(2, 2, -2, -2), 6, 6);
                }
            }
        }
        p->setPen(QPen(entry.favorite ? accent : secondary, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(entry.favorite ? QBrush(accent) : QBrush(Qt::NoBrush));
        p->drawPath(favoriteStar(QPointF(starRect.center()) + QPointF(0.5, 1.5)));
        p->setPen(Qt::NoPen); p->setBrush(secondary);
        for (int dot = -1; dot <= 1; ++dot) p->drawEllipse(QPointF(moreRect.center()) + QPointF(dot * 4.5 + 0.5, 1.5), 1.25, 1.25);
    } else if (entry.favorite) {
        const QPointF center(timeRight - timeWidth - 10, headerMid);
        p->setPen(QPen(accent, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p->setBrush(accent);
        p->drawPath(favoriteStar(center, 5.5));
        leftLimit -= 16;
    }

    QString iconName = QStringLiteral("text"), typeLabel = entry.type == ContentType::Html ? QStringLiteral("富文本") : QStringLiteral("文字");
    if (entry.type == ContentType::Image) {
        iconName = QStringLiteral("image");
        typeLabel = entry.imageSize.isValid() ? QStringLiteral("%1 × %2").arg(entry.imageSize.width()).arg(entry.imageSize.height()) : QStringLiteral("图片");
    } else if (entry.type == ContentType::Files) {
        iconName = QStringLiteral("file");
        typeLabel = entry.urls.size() > 1 ? QStringLiteral("%1 个文件").arg(entry.urls.size()) : QStringLiteral("文件");
    }
    int x = card.left() + kTextPad;
    const QIcon icon = tintedIcon(iconName, colors.secondaryText, dpr, 14);
    icon.paint(p, QRect(x, headerMid - 7, 14, 14));
    x += 20;
    p->setPen(secondary);
    const int labelWidth = qMin(p->fontMetrics().horizontalAdvance(typeLabel) + 4, qMax(0, leftLimit - x));
    p->drawText(QRect(x, card.top(), labelWidth, kHeader + 2), Qt::AlignVCenter | Qt::AlignLeft,
                p->fontMetrics().elidedText(typeLabel, Qt::ElideRight, labelWidth));
    x += labelWidth + 8;

    // Status pills, most important first; skipped when there is no room.
    QList<QPair<QString, QColor>> pills;
    if (!entry.error.isEmpty()) pills << qMakePair(entry.state == SaveState::Failed ? QStringLiteral("保存失败") : QStringLiteral("无法读取"), QColor(colors.error));
    else if (entry.persistent && entry.state == SaveState::Failed) pills << qMakePair(QStringLiteral("未保存"), QColor(colors.error));
    else if (entry.persistent && entry.state == SaveState::Pending && entry.pendingSinceMs > 0
             && QDateTime::currentMSecsSinceEpoch() - entry.pendingSinceMs >= 1000) pills << qMakePair(QStringLiteral("保存中"), secondary);
    if (current) pills << qMakePair(QStringLiteral("当前"), accent);
    if (!entry.persistent) pills << qMakePair(QStringLiteral("临时"), secondary);
    for (const auto &pill : pills) {
        if (x + p->fontMetrics().horizontalAdvance(pill.first) + 12 > leftLimit) break;
        x += drawPill(p, x, headerMid, pill.first, pill.second, pill.second == secondary ? 22 : 30) + 6;
    }

    // ---- Body
    QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::Normal); p->setFont(font);
    if (entry.type == ContentType::Image) {
        const QRect body = card.adjusted(kImagePad, kHeader, -kImagePad, -kImagePad);
        QPainterPath well; well.addRoundedRect(QRectF(body), 6, 6);
        p->save();
        p->setClipPath(well);
        p->fillRect(body, light ? QColor(colors.background) : mix(surface, QColor(colors.background), 0.6));
        if (!entry.thumbnail.isNull()) {
            const QSize size = entry.thumbnail.size().scaled(body.size(), Qt::KeepAspectRatio);
            const QRect target(body.center() - QPoint(size.width() / 2, size.height() / 2), size);
            p->setRenderHint(QPainter::SmoothPixmapTransform); p->drawImage(target, entry.thumbnail);
        } else {
            p->setPen(secondary); p->setFont(small);
            p->drawText(body, Qt::AlignCenter, entry.error.isEmpty() ? QStringLiteral("正在加载图片…") : QStringLiteral("无法打开图片"));
        }
        p->restore();
        // Hairline keeps very light screenshots from bleeding into the card.
        p->setPen(QPen(withAlpha(border, light ? 200 : 160), 1)); p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(QRectF(body).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    } else if (entry.type == ContentType::Files) {
        const QRect body = card.adjusted(kTextPad, kHeader, -kTextPad, -kTextPad);
        p->save(); p->setClipRect(body);
        if (!entry.urls.isEmpty()) {
            const auto &url = entry.urls.first();
            QString name = url.fileName(); if (name.isEmpty()) name = url.toDisplayString(QUrl::PreferLocalFile);
            QFont nameFont = font; nameFont.setWeight(QFont::Normal);
            p->setFont(nameFont); p->setPen(text);
            p->drawText(QRect(body.left(), body.top(), body.width(), 21), Qt::AlignVCenter,
                p->fontMetrics().elidedText(name, Qt::ElideMiddle, body.width()));
            p->setFont(small); p->setPen(secondary);
            p->drawText(QRect(body.left(), body.top() + 22, body.width(), 18), Qt::AlignVCenter,
                p->fontMetrics().elidedText(url.toDisplayString(QUrl::PreferLocalFile), Qt::ElideMiddle, body.width()));
            if (entry.urls.size() > 1)
                p->drawText(QRect(body.left(), body.top() + 43, body.width(), 18), Qt::AlignVCenter,
                    QStringLiteral("另外 %1 个文件").arg(entry.urls.size() - 1));
        }
        p->restore();
    } else {
        const QRect body = card.adjusted(kTextPad, kHeader, -kTextPad, -kTextPad);
        p->setPen(text);
        QString preview = previewText(entry);
        preview.replace('\n', QChar::LineSeparator);
        QTextLayout layout(preview, font);
        QTextOption opts; opts.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere); layout.setTextOption(opts);
        layout.beginLayout();
        qreal y = 0;
        while (true) {
            auto line = layout.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(body.width()); line.setPosition(QPointF(0, y)); y += qMax(qreal(21), line.height());
            if (y >= body.height()) break;
        }
        layout.endLayout();
        p->save(); p->setClipRect(body); layout.draw(p, body.topLeft()); p->restore();
    }
    p->restore();
}

bool HistoryItemDelegate::editorEvent(QEvent *event, QAbstractItemModel *, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    if (entry.id.isEmpty() || (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonRelease)) return false;
    const auto *mouse = static_cast<QMouseEvent *>(event);
    if (mouse->button() != Qt::LeftButton) return false;
    const QRect card = cardRect(option.rect);
    const int action = QRect(card.right() - 66, card.top(), 32, 32).contains(mouse->pos()) ? 1
        : QRect(card.right() - 34, card.top(), 32, 32).contains(mouse->pos()) ? 2 : 0;
    if (event->type() == QEvent::MouseButtonPress) { pressedId = entry.id; pressedAction = action; return action != 0; }
    if (pressedId == entry.id && pressedAction) {
        const int original = pressedAction; pressedAction = 0;
        if (original == action) { if (action == 1) emit favoriteRequested(entry.id); else emit moreRequested(entry.id); }
        return true;
    }
    return false;
}
