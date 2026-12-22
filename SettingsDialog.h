#pragma once
#include <QDialog>
#include <QVariantMap>
#include <functional>
#include <QTimer>
class QComboBox;
class QKeySequenceEdit;
class QLineEdit;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QCheckBox;
class QStackedWidget;
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    std::function<QString(const QString &, const QString &)> applyHotkeys;
    // The extended callback reserves new shortcuts; finalize only after saving.
    std::function<QString(const QString &, const QString &, const QString &)> applyAllHotkeys;
    std::function<void(bool commit)> finishHotkeyUpdate;
    std::function<QString()> hotkeyStatus;
    void showPage(int page);
    void externalTheme(const QString &mode);
    void refreshImmediateState();
    bool hasDraft() const;
    bool apply();
signals:
    void settingsUpdated();
    void clearHistoryRequested();
    void pauseRequested();
    void exitRequested();
    void appearancePreview(const QString &mode, int width);
protected:
    void accept() override;
    void reject() override;
    void closeEvent(QCloseEvent *event) override;
private:
    friend int runUiChecks();
    friend int runFixChecks();
    QVariantMap baseline;
    QListWidget *navigation;
    QStackedWidget *pages;
    QPushButton *applyButton;
    QKeySequenceEdit *captureKey, *panelKey, *applicationsKey;
    QComboBox *mode, *format, *retention, *theme, *dockSide;
    QLineEdit *directory;
    QSpinBox *limit, *width, *stripWidth, *stripHeight, *stripRadius, *autoHideDelay;
    QCheckBox *autostart, *direct, *quick, *autoHide, *allowDrag;
    QLabel *error, *pauseState, *themeExample, *hotkeySummary;
    QPushButton *pauseButton;
    QTimer previewTimer;
    void preview();
    void updateExample();
    QVariantMap draft() const;
    void load();
    void updateDirty();
    void rollbackPreview();
    void setError(const QString &message);
};
