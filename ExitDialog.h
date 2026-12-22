#pragma once
#include <QDialog>

class ExitDialog final : public QDialog {
public:
    enum Choice { Cancel = QDialog::Rejected, Quit = QDialog::Accepted, SaveAndQuit = 2 };
    ExitDialog(QWidget *owner, const QStringList &warnings, int sessionCount, bool settingsDraft, bool saved);
};
