#include "CaptureTool.h"
#include "CaptureGeometry.h"
#include "AppSettings.h"
#include "FileSaver.h"
#include "ImageViewer.h"
#include "ThemeManager.h"
#include "WindowPlacement.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QRect desktopGeometry() {
    QRect rect;
    for (auto *screen : QApplication::screens()) rect = rect.united(screen->geometry());
    return rect;
}
qreal desktopDpr() {
    qreal dpr = 1;
    for (auto *screen : QApplication::screens()) dpr = qMax(dpr, screen->devicePixelRatio());
    return dpr;
}
QPixmap grabDesktop(const QRect &rect) {
    if (rect.isEmpty()) return {};
    const auto dpr = desktopDpr();
    QPixmap image(qCeil(rect.width() * dpr), qCeil(rect.height() * dpr));
    image.setDevicePixelRatio(dpr); image.fill(Qt::black);
    QPainter p(&image);
    for (auto *screen : QApplication::screens()) p.drawPixmap(screen->geometry().topLeft() - rect.topLeft(), screen->grabWindow(0));
    return image;
}
class PreviewDialog : public QDialog {
public:
    ImageViewer *viewer;
    QLabel *status;
    QPushButton *copyButton;
    QPushButton *saveButton;
    QPushButton *retakeButton;
    QPushButton *folderButton;
    bool saving = false;
    bool pendingClose = false;
    QString savedPath;
    bool jpegExplained = false;
    PreviewDialog() {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(QStringLiteral("截图预览"));
        auto *layout = new QVBoxLayout(this); layout->setContentsMargins(16, 12, 16, 16); layout->setSpacing(12);
        viewer = new ImageViewer(this); layout->addWidget(viewer, 1);
        status = new QLabel(this); status->setObjectName("hintLabel"); status->setWordWrap(true); status->setTextInteractionFlags(Qt::TextSelectableByMouse); layout->addWidget(status);
        auto *bar = new QHBoxLayout;
        retakeButton = new QPushButton(QStringLiteral("重新截图"), this); bar->addWidget(retakeButton);
        folderButton = new QPushButton(QStringLiteral("打开文件夹"), this); folderButton->hide(); bar->addWidget(folderButton);
        bar->addStretch();
        auto *closeButton = new QPushButton(QStringLiteral("关闭"), this); bar->addWidget(closeButton);
        saveButton = new QPushButton(QStringLiteral("另存为…"), this); bar->addWidget(saveButton);
        copyButton = new QPushButton(QStringLiteral("复制并关闭"), this); copyButton->setProperty("accent", true); bar->addWidget(copyButton);
        for (auto *button : {closeButton, saveButton, copyButton, retakeButton, folderButton}) button->setAutoDefault(false);
        layout->addLayout(bar);
        connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
        connect(folderButton, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(savedPath).absolutePath())); });
        const auto settings = AppSettings::createSettings();
        placeWindow(this, QSize(920, 680), settings.value("windows/capture").toByteArray());
        setMinimumSize(qMin(560, activeWorkArea().width() - 32), qMin(420, activeWorkArea().height() - 32));
    }
protected:
    void closeEvent(QCloseEvent *event) override {
        if (saving) { pendingClose = true; status->setText(QStringLiteral("正在保存…")); event->ignore(); return; }
        AppSettings::createSettings().setValue("windows/capture", saveGeometry());
        QDialog::closeEvent(event);
    }
    void reject() override {
        if (saving) { pendingClose = true; status->setText(QStringLiteral("正在保存…")); return; }
        QDialog::reject();
    }
};
}

class SelectionOverlay : public QWidget {
public:
    explicit SelectionOverlay(CaptureTool *owner) : tool(owner) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
        setAttribute(Qt::WA_DeleteOnClose); setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::StrongFocus); setMouseTracking(true); setCursor(Qt::CrossCursor);
        toolbar = new QWidget(this); toolbar->setObjectName("selectionToolbar");
        auto *bar = new QHBoxLayout(toolbar); bar->setContentsMargins(8, 8, 8, 8); bar->setSpacing(8);
        dimensions = new QLabel(toolbar); bar->addWidget(dimensions);
        auto add = [&](const QString &text, auto slot) {
            auto *button = new QPushButton(text, toolbar); button->setAutoDefault(false); bar->addWidget(button);
            connect(button, &QPushButton::clicked, this, slot); return button;
        };
        add(QStringLiteral("重选"), [this] { selection = {}; toolbar->hide(); update(); setFocus(); });
        add(tool->replacing ? QStringLiteral("返回预览") : QStringLiteral("取消"), [this] { tool->cancelSelection(); });
        add(QStringLiteral("完成 ↵"), [this] { confirm(); })->setProperty("accent", true);
        toolbar->setStyleSheet(ThemeManager::dialogStyleSheet(ThemeManager::paletteFromSettings())
            + QStringLiteral("QWidget#selectionToolbar { background:%1; border:1px solid %2; border-radius:8px; }")
                .arg(ThemeManager::paletteFromSettings().secondaryBackground, ThemeManager::paletteFromSettings().border));
        toolbar->hide();
    }
    void confirm() {
        if (dragging || selection.isEmpty()) return;
        bool onScreen = false;
        const QRect global = selection.translated(tool->virtualRect.topLeft());
        for (auto *screen : QApplication::screens()) if (screen->geometry().intersects(global)) onScreen = true;
        if (!onScreen) { hint = QStringLiteral("请在屏幕范围内选择"); update(); return; }
        if (!pixelRect().isEmpty()) tool->selected(selection);
    }
protected:
    QRect pixelRect() const { return capturePixelRect(QRectF(selection), size(), tool->frozen.size()); }
    QList<QPoint> handles() const {
        return {selection.topLeft(), QPoint(selection.center().x(), selection.top()), selection.topRight(),
            QPoint(selection.right(), selection.center().y()), selection.bottomRight(), QPoint(selection.center().x(), selection.bottom()),
            selection.bottomLeft(), QPoint(selection.left(), selection.center().y())};
    }
    int hitHandle(QPoint point) const {
        const auto points = handles();
        if (selection.isEmpty()) return -1;
        for (int i = 0; i < points.size(); ++i) if (QRect(points[i] - QPoint(6, 6), QSize(12, 12)).contains(point)) return i;
        return -1;
    }
    QRect hostArea() const {
        QRect chosen;
        int best = -1;
        const QRect global = selection.translated(tool->virtualRect.topLeft());
        for (auto *screen : QApplication::screens()) {
            const auto overlap = screen->geometry().intersected(global);
            int score = overlap.width() * overlap.height();
            if (screen->geometry().contains(global.center())) score = INT_MAX;
            if (score > best) { best = score; chosen = screen->availableGeometry().translated(-tool->virtualRect.topLeft()); }
        }
        return chosen.adjusted(8, 8, -8, -8);
    }
    void positionToolbar() {
        if (selection.isEmpty() || dragging) { toolbar->hide(); return; }
        const auto pixels = pixelRect();
        dimensions->setText(QStringLiteral("%1 × %2 px").arg(pixels.width()).arg(pixels.height()));
        toolbar->adjustSize();
        const auto area = hostArea();
        int x = selection.right() - toolbar->width();
        int y = selection.bottom() + 8;
        if (y + toolbar->height() > area.bottom()) y = selection.top() - toolbar->height() - 8;
        if (y < area.top()) y = selection.top() + 12;
        x = qBound(area.left(), x, qMax(area.left(), area.right() - toolbar->width()));
        y = qBound(area.top(), y, qMax(area.top(), area.bottom() - toolbar->height()));
        toolbar->move(x, y); toolbar->show();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.drawPixmap(rect(), tool->frozen); p.fillRect(rect(), QColor(0, 0, 0, 97));
        const QColor accent(ThemeManager::paletteFromSettings().accent);
        const QColor pillBg(24, 24, 27, 215);
        const QColor pillBorder(255, 255, 255, 40);
        if (!selection.isEmpty()) {
            p.save(); p.setClipRect(selection); p.drawPixmap(rect(), tool->frozen); p.restore();
            p.setPen(QPen(accent, 1.5)); p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(selection).adjusted(0.5, 0.5, -0.5, -0.5));
            p.setPen(QPen(accent, 1.5)); p.setBrush(Qt::white);
            for (auto point : handles()) p.drawRoundedRect(QRectF(point.x() - 3.5, point.y() - 3.5, 7, 7), 2, 2);
            const auto pixels = pixelRect();
            const auto area = hostArea();
            const QString dimText = QStringLiteral("%1 × %2 px").arg(pixels.width()).arg(pixels.height());
            const int pillWidth = qMax(92, p.fontMetrics().horizontalAdvance(dimText) + 20);
            QRect label(selection.left(), selection.top() - 32, pillWidth, 24);
            if (label.top() < area.top()) label.moveTop(selection.top() + 8);
            label.moveLeft(qBound(area.left(), label.left(), qMax(area.left(), area.right() - label.width())));
            p.setPen(QPen(pillBorder, 1)); p.setBrush(pillBg);
            p.drawRoundedRect(QRectF(label).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
            p.setPen(Qt::white);
            p.drawText(label, Qt::AlignCenter, dimText);
        } else {
            auto *screen = QApplication::screenAt(QCursor::pos());
            const QRect area = (screen ? screen->availableGeometry() : tool->virtualRect).translated(-tool->virtualRect.topLeft());
            const QString text = hint.isEmpty() ? QStringLiteral("拖动选择区域 · Esc 退出") : hint;
            const int pillWidth = qMax(260, p.fontMetrics().horizontalAdvance(text) + 36);
            const QRect label(area.center().x() - pillWidth / 2, area.top() + 18, pillWidth, 38);
            p.setPen(QPen(pillBorder, 1)); p.setBrush(pillBg);
            p.drawRoundedRect(QRectF(label).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
            p.setPen(Qt::white);
            p.drawText(label, Qt::AlignCenter, text);
        }
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) return;
        origin = event->pos(); oldSelection = selection; handle = hitHandle(origin);
        mode = handle >= 0 ? 2 : selection.contains(origin) ? 1 : 0;
        dragging = true; toolbar->hide(); setFocus();
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        const auto point = event->pos();
        if (!dragging) {
            const int hit = hitHandle(point);
            if (hit == 0 || hit == 4) setCursor(Qt::SizeFDiagCursor);
            else if (hit == 2 || hit == 6) setCursor(Qt::SizeBDiagCursor);
            else if (hit == 1 || hit == 5) setCursor(Qt::SizeVerCursor);
            else if (hit >= 0) setCursor(Qt::SizeHorCursor);
            else setCursor(selection.contains(point) ? Qt::SizeAllCursor : Qt::CrossCursor);
            return;
        }
        const auto delta = point - origin;
        if (mode == 1) {
            selection = oldSelection.translated(delta);
            selection.moveLeft(qBound(0, selection.left(), qMax(0, width() - selection.width())));
            selection.moveTop(qBound(0, selection.top(), qMax(0, height() - selection.height())));
        } else if (mode == 2) {
            QPoint first = oldSelection.topLeft(), second = oldSelection.bottomRight();
            if (handle == 0 || handle == 6 || handle == 7) first.setX(first.x() + delta.x());
            if (handle == 0 || handle == 1 || handle == 2) first.setY(first.y() + delta.y());
            if (handle == 2 || handle == 3 || handle == 4) second.setX(second.x() + delta.x());
            if (handle == 4 || handle == 5 || handle == 6) second.setY(second.y() + delta.y());
            selection = QRect(first, second).normalized().intersected(rect());
        } else if ((point - origin).manhattanLength() > 0) selection = QRect(origin, point).normalized().intersected(rect());
        update();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (!dragging || event->button() != Qt::LeftButton) return;
        dragging = false;
        if (origin == event->pos() && mode == 0) selection = oldSelection;
        if (pixelRect().isEmpty()) { selection = {}; hint = QStringLiteral("拖动以选择区域"); }
        const bool quick = AppSettings::createSettings().value("capture/quickSelection", false).toBool();
        if (quick && !selection.isEmpty()) { confirm(); return; }
        positionToolbar(); update();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (selection.contains(event->pos()) && hitHandle(event->pos()) < 0) { dragging = false; confirm(); }
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape) { tool->cancelSelection(); return; }
        if (dragging) return;
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) { confirm(); return; }
        if (!selection.isEmpty()) {
            const int step = event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
            QPoint delta;
            if (event->key() == Qt::Key_Left) delta.setX(-step);
            if (event->key() == Qt::Key_Right) delta.setX(step);
            if (event->key() == Qt::Key_Up) delta.setY(-step);
            if (event->key() == Qt::Key_Down) delta.setY(step);
            if (!delta.isNull()) {
                if (event->modifiers().testFlag(Qt::ControlModifier)) {
                    selection.setWidth(qBound(1, selection.width() + delta.x(), width() - selection.left()));
                    selection.setHeight(qBound(1, selection.height() + delta.y(), height() - selection.top()));
                } else {
                    selection.translate(delta);
                    selection.moveLeft(qBound(0, selection.left(), width() - selection.width()));
                    selection.moveTop(qBound(0, selection.top(), height() - selection.height()));
                }
                positionToolbar(); update(); return;
            }
        }
        QWidget::keyPressEvent(event);
    }
private:
    CaptureTool *tool;
    QWidget *toolbar;
    QLabel *dimensions;
    QRect selection, oldSelection;
    QPoint origin;
    int mode = 0, handle = -1;
    bool dragging = false;
    QString hint;
};

CaptureTool::CaptureTool(QObject *parent) : QObject(parent)
{
    auto watchScreen = [this](QScreen *screen) {
        auto cancel = [this] { if (state == State::Selecting) cancelSelection(QStringLiteral("屏幕布局已变化，请重新截图。")); };
        connect(screen, &QScreen::geometryChanged, this, cancel);
        connect(screen, &QScreen::logicalDotsPerInchChanged, this, cancel);
    };
    for (auto *screen : QApplication::screens()) watchScreen(screen);
    connect(qApp, &QGuiApplication::screenAdded, this, watchScreen);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this] { if (state == State::Selecting) cancelSelection(QStringLiteral("屏幕布局已变化，请重新截图。")); });
}
CaptureTool::~CaptureTool() {
    shuttingDown = true;
    if (overlay) delete overlay;
    if (preview) delete preview;
}
void CaptureTool::captureRegion() { begin(false); }
void CaptureTool::captureFullScreen() { begin(true); }
void CaptureTool::hideOwnedWindows() {
    if (!hiddenWindows.isEmpty()) return;
    for (auto *window : QApplication::topLevelWidgets()) {
        if (auto *menu = qobject_cast<QMenu *>(window)) { menu->close(); continue; }
        if (window->isVisible() && window != overlay && window != preview) { hiddenWindows << window; window->hide(); }
    }
}
void CaptureTool::restoreOwnedWindows() {
    for (auto window : hiddenWindows) if (window) {
        const bool previous = window->testAttribute(Qt::WA_ShowWithoutActivating);
        window->setAttribute(Qt::WA_ShowWithoutActivating, true); window->show(); window->setAttribute(Qt::WA_ShowWithoutActivating, previous);
    }
    hiddenWindows.clear();
}
void CaptureTool::begin(bool full, bool replace) {
    if (state == State::Selecting) { if (overlay) { overlay->raise(); overlay->activateWindow(); } return; }
    if (state == State::Previewing && !replace) { if (preview) { preview->show(); preview->raise(); preview->activateWindow(); } return; }
    if (auto *dialog = dynamic_cast<PreviewDialog *>(preview.data()); dialog && dialog->saving) return;
    const QRect desktop = desktopGeometry();
    const qint64 estimate = qint64(qCeil(desktop.width() * desktopDpr())) * qCeil(desktop.height() * desktopDpr()) * 4;
    const qint64 occupied = transientUsage ? transientUsage() : 0;
    if (estimate + currentImage.sizeInBytes() + occupied > 256ll * 1024 * 1024) {
        if (auto *dialog = dynamic_cast<PreviewDialog *>(preview.data())) dialog->status->setText(QStringLiteral("可用内存不足，请先保存或关闭这张截图。"));
        return;
    }
    replacing = replace;
    state = State::Selecting;
    if (preview) preview->hide();
    hideOwnedWindows();
    emit regionCaptureStateChanged(true);
    QTimer::singleShot(AppSettings::kPreCaptureDelayMs, this, [this, desktop, full] {
        if (state != State::Selecting) return;
        virtualRect = desktop;
        frozen = grabDesktop(desktop);
        if (frozen.isNull()) { cancelSelection(QStringLiteral("无法获取屏幕画面，请重试。")); return; }
        if (full) {
            QImage image = frozen.toImage(); image.setDevicePixelRatio(1); frozen = {};
            emit regionCaptureStateChanged(false); showPreview(image); return;
        }
        overlay = new SelectionOverlay(this);
        overlay->setGeometry(desktop); overlay->show(); overlay->raise(); overlay->activateWindow(); overlay->setFocus();
    });
}
void CaptureTool::selected(const QRect &rect) {
    if (state != State::Selecting || frozen.isNull()) return;
    const auto source = capturePixelRect(QRectF(rect), virtualRect.size(), frozen.size());
    if (source.isEmpty()) return;
    QImage image = frozen.copy(source).toImage(); image.setDevicePixelRatio(1);
    if (overlay) { overlay->close(); overlay = nullptr; }
    frozen = {};
    emit regionCaptureStateChanged(false);
    showPreview(image);
}
void CaptureTool::cancelSelection(const QString &message) {
    if (state != State::Selecting) return;
    if (overlay) { overlay->close(); overlay = nullptr; }
    frozen = {};
    emit regionCaptureStateChanged(false);
    if (replacing && preview) {
        state = State::Previewing; replacing = false;
        placeWindow(preview, preview->size(), preview->saveGeometry());
        preview->show(); preview->raise(); preview->activateWindow();
        if (!message.isEmpty()) static_cast<PreviewDialog *>(preview.data())->status->setText(message);
    } else { finish(); if (!message.isEmpty()) emit feedback(message); }
}
void CaptureTool::showPreview(const QImage &image) {
    replacing = false; currentImage = image; state = State::Previewing;
    lastError.clear();
    if (AppSettings::createSettings().value(AppSettings::kCaptureDirectToHistory, false).toBool()
        && acceptCapture && acceptCapture(image)) { finish(); return; }
    auto *dialog = dynamic_cast<PreviewDialog *>(preview.data());
    if (!dialog) {
        dialog = new PreviewDialog;
        preview = dialog;
        connect(dialog, &QObject::destroyed, this, [this] { preview = nullptr; if (!shuttingDown) finish(); });
        connect(dialog->copyButton, &QPushButton::clicked, dialog, [this, dialog] {
            dialog->copyButton->setEnabled(false);
            if (acceptCapture && acceptCapture(currentImage)) dialog->close();
            else { dialog->status->setText(lastError.isEmpty() ? QStringLiteral("未能复制，请重试或另存为图片。") : lastError); dialog->copyButton->setEnabled(true); }
        });
        connect(dialog->retakeButton, &QPushButton::clicked, dialog, [this] { begin(false, true); });
        connect(dialog->saveButton, &QPushButton::clicked, dialog, [this, dialog] {
            if (dialog->saving) return;
            dialog->saving = true; dialog->saveButton->setEnabled(false); dialog->retakeButton->setEnabled(false); dialog->copyButton->setEnabled(false);
            FileSaver::chooseAndSave(dialog, currentImage, [dialog](const QString &path, const QString &error) {
                dialog->saving = false; dialog->saveButton->setEnabled(true); dialog->retakeButton->setEnabled(true); dialog->copyButton->setEnabled(true);
                if (!path.isEmpty()) {
                    dialog->savedPath = path;
                    dialog->status->setText(QStringLiteral("已保存到 %1\n%2").arg(path, dialog->jpegExplained ? QString() : error));
                    dialog->jpegExplained |= !error.isEmpty(); dialog->folderButton->show();
                }
                else if (!error.isEmpty()) { dialog->status->setText(error); dialog->pendingClose = false; }
                if (dialog->pendingClose) dialog->close();
            });
        });
    }
    dialog->savedPath.clear(); dialog->folderButton->hide();
    dialog->viewer->setImage(image);
    dialog->status->setText(QStringLiteral("%1 × %2 px%3").arg(image.width()).arg(image.height()).arg(lastError.isEmpty() ? QString() : '\n' + lastError));
    refreshTheme(); dialog->show(); dialog->raise(); dialog->activateWindow(); dialog->viewer->canvas->setFocus();
    emit previewDialogStateChanged(true);
}
void CaptureTool::finish() {
    if (state == State::Idle && currentImage.isNull() && hiddenWindows.isEmpty()) return;
    state = State::Idle; replacing = false; frozen = {}; currentImage = {};
    if (preview) { auto dialog = preview; preview = nullptr; dialog->close(); }
    restoreOwnedWindows(); emit previewDialogStateChanged(false);
}
void CaptureTool::refreshTheme() {
    if (!preview) return;
    const auto palette = ThemeManager::paletteFromSettings();
    preview->setStyleSheet(ThemeManager::dialogStyleSheet(palette));
    ThemeManager::applyNativeFrame(preview, palette);
}
