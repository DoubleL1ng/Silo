#pragma once
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QPixmap>
#include <QRect>
#include <functional>
class QWidget;
class QDialog;
class SelectionOverlay;
class CaptureTool : public QObject {
    Q_OBJECT
public:
    explicit CaptureTool(QObject *parent = nullptr);
    ~CaptureTool();
    void startCapture() { captureRegion(); }
    void captureFullScreen();
    void captureRegion();
    std::function<bool(const QImage &)> acceptCapture;
    std::function<qint64()> transientUsage;
    QString lastError;
    bool busy() const { return state != State::Idle; }
    void refreshTheme();
signals:
    void regionCaptureStateChanged(bool active);
    void previewDialogStateChanged(bool visible);
    void feedback(const QString &message);
private:
    friend int runUiChecks();
    friend class SelectionOverlay;
    enum class State { Idle, Selecting, Previewing };
    State state = State::Idle;
    QPointer<SelectionOverlay> overlay;
    QPointer<QDialog> preview;
    QPixmap frozen;
    QRect virtualRect;
    QImage currentImage;
    QList<QPointer<QWidget>> hiddenWindows;
    bool replacing = false;
    bool shuttingDown = false;
    void begin(bool full, bool replace = false);
    void selected(const QRect &rect);
    void cancelSelection(const QString &message = {});
    void showPreview(const QImage &image);
    void finish();
    void hideOwnedWindows();
    void restoreOwnedWindows();
};
