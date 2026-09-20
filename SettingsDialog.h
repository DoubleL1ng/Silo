#pragma once

#include <QDialog>
#include <QKeySequence>

class QCheckBox;
class QComboBox;
class QKeySequenceEdit;
class QLineEdit;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    QKeySequence captureHotkey() const;
    QString savePath() const;
    QString saveFormat() const;
    bool hideSidebar() const;
    bool directToHistory() const;
    int historyMaxItems() const;
    bool shouldClearHistory() const;
    bool autoStartEnabled() const;
    int dockStripWidth() const;
    int dockStripHeight() const;
    int dockStripBorderRadius() const;
    int autoDockDelayMs() const;

protected:
    void accept() override;

private:
    void buildUi();
    void loadCurrentSettings();
    void applyTheme();

    QKeySequenceEdit *hotkeyEdit = nullptr;
    QLineEdit *savePathEdit = nullptr;
    QComboBox *saveFormatCombo = nullptr;
    QCheckBox *hideSidebarCheck = nullptr;
    QCheckBox *directToHistoryCheck = nullptr;
    QComboBox *historyLimitCombo = nullptr;
    QPushButton *clearHistoryButton = nullptr;
    QCheckBox *autoStartCheck = nullptr;
    QSpinBox *dockStripWidthSpin = nullptr;
    QSpinBox *dockStripHeightSpin = nullptr;
    QSpinBox *dockStripRadiusSpin = nullptr;
    QSpinBox *autoDockDelaySpin = nullptr;

    bool clearHistoryRequested = false;
};
