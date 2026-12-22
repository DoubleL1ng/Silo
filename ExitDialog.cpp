#include "ExitDialog.h"
#include "ThemeManager.h"
#include "UiIcons.h"
#include "WindowPlacement.h"
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

ExitDialog::ExitDialog(QWidget *owner, const QStringList &warnings, int sessionCount, bool settingsDraft, bool saved)
    : QDialog(owner, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowStaysOnTopHint)
{
    setWindowTitle(QStringLiteral("退出侧影"));
    setObjectName("exitDialog");
    setAttribute(Qt::WA_TranslucentBackground);
    const auto palette = ThemeManager::paletteFromSettings();
    setStyleSheet(QStringLiteral(
        "QDialog#exitDialog { background: transparent; }"
        "QFrame#exitSurface { background: %1; border: 1px solid %2; border-radius: 13px; }"
        "QLabel#exitHeading { font-size: 17px; font-weight: 400; }"
        "QLabel#exitDescription { font-size: 13px; color: %3; }"
        "QPushButton { font-size: 13px; font-weight: 400; min-height: 30px; min-width: 60px; padding: 0 10px; }"
        "QPushButton#exitCancel { background: %4; border: 1px solid %2; color: %5; font-weight: 400; }"
        "QPushButton#exitCancel:hover { background: %6; }"
        "QPushButton#exitCancel:pressed { background: %7; }"
        "QPushButton#exitCancel:focus { border-color: %8; }"
        "QPushButton#exitDiscard { background: transparent; border: 1px solid transparent; color: %9; }"
        "QPushButton#exitDiscard:hover { background: %6; }"
        "QPushButton#exitDiscard:focus { border-color: %9; }")
        .arg(palette.secondaryBackground, palette.border, palette.secondaryText, palette.buttonBackground,
             palette.text, palette.buttonHover, palette.buttonPressed, palette.accent, palette.error));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 20);
    auto *surface = new QFrame(this);
    surface->setObjectName("exitSurface");
    outer->addWidget(surface);
    auto *shadow = new QGraphicsDropShadowEffect(surface);
    shadow->setOffset(0, 4);
    shadow->setBlurRadius(16);
    shadow->setColor(QColor(0, 0, 0, 68));
    surface->setGraphicsEffect(shadow);
    auto *body = new QVBoxLayout(surface);
    body->setContentsMargins(20, 18, 20, 16);
    body->setSpacing(0);
    auto *heading = new QHBoxLayout;
    heading->setSpacing(9);
    auto *logo = new QLabel(surface);
    const auto ratio = owner->devicePixelRatioF();
    logo->setPixmap(tintedIcon("brand", palette.text, ratio, 20).pixmap(QSize(20, 20), ratio));
    heading->addWidget(logo);
    auto *title = new QLabel(QStringLiteral("退出侧影？"), surface);
    title->setObjectName("exitHeading");
    heading->addWidget(title, 1);
    body->addLayout(heading);
    body->addSpacing(10);
    QStringList lines = warnings;
    if (sessionCount)
        lines << QStringLiteral("退出后将清除 %1 条临时记录。").arg(sessionCount);
    if (lines.isEmpty()) lines << QStringLiteral("退出后，侧栏和快捷键将停止工作。");
    auto *description = new QLabel(lines.join('\n'), surface);
    description->setObjectName("exitDescription");
    description->setWordWrap(true);
    description->setTextFormat(Qt::PlainText);
    body->addWidget(description);
    body->addSpacing(20);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    auto makeButton = [this, surface](const QString &text, const QString &name, Choice choice) {
        auto *button = new QPushButton(text, surface);
        button->setObjectName(name);
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, [this, choice] { done(choice); });
        return button;
    };
    const bool warning = !warnings.isEmpty();
    if (warning) actions->addWidget(makeButton(QStringLiteral("仍然退出"), "exitDiscard", Quit));
    actions->addStretch();
    auto *cancel = makeButton(QStringLiteral("取消"), "exitCancel", Cancel);
    actions->addWidget(cancel);
    cancel->setDefault(true);
    cancel->setFocus();
    QString confirm = QStringLiteral("退出");
    if (settingsDraft) confirm = saved ? QStringLiteral("应用设置并退出") : QStringLiteral("应用并重试保存");
    else if (!saved) confirm = QStringLiteral("重试保存并退出");
    actions->addWidget(makeButton(confirm, "primaryButton", warning ? SaveAndQuit : Quit));
    body->addLayout(actions);
    setAccessibleDescription(description->text());
    ensurePolished();
    const auto work = activeWorkArea();
    setFixedWidth(qMin(work.width(), warning ? 424 : 352));
    adjustSize();
    const auto center = owner->isVisible() && owner->width() > 100 ? owner->frameGeometry().center() : work.center();
    move(qBound(work.left(), center.x() - width() / 2, qMax(work.left(), work.right() - width() + 1)),
         qBound(work.top(), center.y() - height() / 2, qMax(work.top(), work.bottom() - height() + 1)));
}
