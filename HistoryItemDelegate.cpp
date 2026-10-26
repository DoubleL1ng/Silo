#include "HistoryItemDelegate.h"
#include "HistoryModel.h"
#include <QFileInfo>
#include <QAbstractItemView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QtMath>

namespace {
QPainterPath favoriteStar(const QPointF &center)
{
    QPainterPath path;
    constexpr qreal pi = 3.14159265358979323846;
    for (int point = 0; point < 10; ++point) {
        const qreal radius = point % 2 == 0 ? 7.5 : 3.5;
        const qreal angle = -pi / 2 + point * pi / 5;
        const QPointF vertex = center + QPointF(qCos(angle) * radius, qSin(angle) * radius);
        if (point == 0) path.moveTo(vertex); else path.lineTo(vertex);
    }
    path.closeSubpath();
    return path;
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
    if (!index.data(HistoryModel::HeaderRole).toString().isEmpty()) return QSize(width, 36);
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    const int contentWidth = qMax(80, width - 26);
    int bodyHeight = 44;
    if (entry.type == ContentType::Image) {
        const QSize imageSize = entry.imageSize.isValid() ? entry.imageSize : entry.thumbnail.size();
        bodyHeight = imageSize.isValid()
            ? qBound(88, qRound(qreal(contentWidth) * imageSize.height() / imageSize.width()), 176) : 132;
    } else if (entry.type == ContentType::Files) {
        bodyHeight = entry.urls.size() > 1 ? 66 : 44;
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
    return QSize(width, bodyHeight + 72);
}
void HistoryItemDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QString header = index.data(HistoryModel::HeaderRole).toString();
    if (!header.isEmpty()) {
        p->setPen(QColor(colors.secondaryText));
        QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::DemiBold); p->setFont(font);
        p->drawText(option.rect.adjusted(4, 4, -4, 0), Qt::AlignVCenter, header);
        p->restore(); return;
    }
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hover = option.state.testFlag(QStyle::State_MouseOver);
    const QRect card = option.rect.adjusted(1, 1, -1, -9);
    p->setBrush(QColor(selected ? colors.selected : hover ? colors.cardHover : colors.secondaryBackground));
    p->setPen(QPen(QColor(selected ? colors.accent : colors.border), selected ? 1.1 : 0.7));
    p->drawRoundedRect(card, 10, 10);
    QFont small = option.font; small.setPixelSize(12); small.setWeight(QFont::Normal); p->setFont(small);
    QString badge;
    QColor badgeColor(colors.secondaryText);
    if (!entry.persistent) badge = QStringLiteral("临时");
    else if (entry.state == SaveState::Failed) { badge = QStringLiteral("未保存"); badgeColor = QColor(colors.error); }
    else if (entry.state == SaveState::Pending && entry.pendingSinceMs > 0 && QDateTime::currentMSecsSinceEpoch() - entry.pendingSinceMs >= 1000) badge = QStringLiteral("保存中");
    else if (entry.type == ContentType::Files && entry.urls.size() > 1) badge = QStringLiteral("%1 个文件").arg(entry.urls.size());
    if (!badge.isEmpty()) {
        const QRect badgeRect(card.left() + 12, card.top() + 7, p->fontMetrics().horizontalAdvance(badge) + 12, 19);
        QColor fill = badgeColor; fill.setAlpha(18);
        p->setPen(Qt::NoPen); p->setBrush(fill); p->drawRoundedRect(badgeRect, 4, 4);
        p->setPen(badgeColor); p->drawText(badgeRect, Qt::AlignCenter, badge);
    }
    // Keep action hit areas in sync with editorEvent and MainWindow's click guard.
    const QRect starRect(card.right() - 66, card.top(), 32, 32);
    const QRect moreRect(card.right() - 34, card.top(), 32, 32);
    p->setPen(QPen(QColor(entry.favorite ? colors.accent : colors.secondaryText), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(entry.favorite ? QBrush(QColor(colors.accent)) : QBrush(Qt::NoBrush));
    p->drawPath(favoriteStar(QPointF(starRect.center()) + QPointF(0.5, 0.5)));
    p->setPen(Qt::NoPen); p->setBrush(QColor(colors.secondaryText));
    for (int dot = -1; dot <= 1; ++dot) p->drawEllipse(QPointF(moreRect.center()) + QPointF(dot * 4.5 + 0.5, 0.5), 1.25, 1.25);
    QRect body = card.adjusted(12, 34, -12, -28);
    p->setPen(QColor(colors.text));
    QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::Normal); p->setFont(font);
    if (entry.type == ContentType::Image) {
        if (!entry.thumbnail.isNull()) {
            const QSize size = entry.thumbnail.size().scaled(body.size(), Qt::KeepAspectRatio);
            const QRect target(body.center() - QPoint(size.width() / 2, size.height() / 2), size);
            p->save(); p->setRenderHint(QPainter::SmoothPixmapTransform); p->drawImage(target, entry.thumbnail); p->restore();
        } else { p->setPen(QColor(colors.secondaryText)); p->setFont(small); p->drawText(body, Qt::AlignCenter, entry.error.isEmpty() ? QStringLiteral("正在加载图片…") : QStringLiteral("无法打开图片")); }
    } else if (entry.type == ContentType::Files) {
        p->save(); p->setClipRect(body);
        QFont nameFont = font; nameFont.setWeight(QFont::DemiBold);
        const int y = body.top();
        const int visibleFiles = qMin(1, int(entry.urls.size()));
        for (int i = 0; i < visibleFiles; ++i) {
            const auto &url = entry.urls[i];
            QString name = url.fileName(); if (name.isEmpty()) name = url.toDisplayString(QUrl::PreferLocalFile);
            p->setFont(nameFont); p->setPen(QColor(colors.text));
            p->drawText(QRect(body.left(), y, body.width(), 21), Qt::AlignVCenter,
                p->fontMetrics().elidedText(name, Qt::ElideMiddle, body.width()));
            p->setFont(small); p->setPen(QColor(colors.secondaryText));
            p->drawText(QRect(body.left(), y + 23, body.width(), 18), Qt::AlignVCenter,
                p->fontMetrics().elidedText(url.toDisplayString(QUrl::PreferLocalFile), Qt::ElideMiddle, body.width()));
            if (entry.urls.size() > 1)
                p->drawText(QRect(body.left(), y + 45, body.width(), 18), Qt::AlignVCenter,
                    QStringLiteral("另外 %1 个文件").arg(entry.urls.size() - 1));
        }
        p->restore();
    } else {
        QString text = previewText(entry);
        text.replace('\n', QChar::LineSeparator);
        QTextLayout layout(text, font);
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
    p->setFont(small); p->setPen(QColor(colors.secondaryText));
    QString info;
    if (!entry.error.isEmpty()) { info = entry.state == SaveState::Failed ? QStringLiteral("保存失败") : QStringLiteral("无法读取"); p->setPen(QColor(colors.error)); }
    else if (index.data(HistoryModel::CurrentRole).toBool()) { info = QStringLiteral("当前"); p->setPen(QColor(colors.accent)); }
    p->drawText(card.adjusted(12, 0, -65, -8), Qt::AlignBottom | Qt::AlignLeft, info);
    p->setPen(QColor(colors.secondaryText));
    const QString time = entry.activity() > 0 ? QDateTime::fromMSecsSinceEpoch(entry.activity()).toString("HH:mm") : QString();
    p->drawText(card.adjusted(0, 0, -12, -8), Qt::AlignBottom | Qt::AlignRight, time);
    p->restore();
}
bool HistoryItemDelegate::editorEvent(QEvent *event, QAbstractItemModel *, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    const auto entry = index.data(HistoryModel::EntryRole).value<HistoryEntry>();
    if (entry.id.isEmpty() || (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonRelease)) return false;
    const auto *mouse = static_cast<QMouseEvent *>(event);
    if (mouse->button() != Qt::LeftButton) return false;
    const QRect card = option.rect.adjusted(1, 1, -1, -9);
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
