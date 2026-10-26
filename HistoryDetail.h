#pragma once
#include "HistoryEntry.h"
#include <QDialog>
class HistoryModel;
class HistoryPersistence;
class ImageViewer;
class QPlainTextEdit;
class QLineEdit;
class QLabel;
class QPushButton;
class QListWidget;
class QVBoxLayout;

class HistoryDetail : public QDialog {
    Q_OBJECT
public:
    HistoryDetail(HistoryModel *model, HistoryPersistence *persistence);
    void openEntry(const QString &id);
    void refreshTheme();
    QString entryId() const { return id; }
    void showResult(const QString &message);
    void showSavedFile(const QString &path, const QString &warning);
signals:
    void copyRequested(const QString &id, bool plainOnly);
    void menuRequested(const QString &id);
protected:
    void reject() override;
    void closeEvent(QCloseEvent *event) override;
private:
    HistoryModel *model;
    HistoryPersistence *persistence;
    QString id;
    quint64 imageRequest = 0;
    QImage original;
    QVBoxLayout *body;
    QWidget *content = nullptr;
    QPlainTextEdit *text = nullptr;
    QLineEdit *findEdit = nullptr;
    QLabel *findCount = nullptr;
    QLabel *status;
    QLabel *title;
    QLabel *metadata;
    QPushButton *copyButton;
    QPushButton *moreButton;
    QPushButton *folderButton;
    QString savedPath;
    QPushButton *imageSaveButton = nullptr;
    ImageViewer *viewer = nullptr;
    QListWidget *files = nullptr;
    void refreshState();
    void findNext(bool backwards = false);
    void showFind();
    void buildText(const HistoryEntry &entry);
    void buildFiles(const HistoryEntry &entry);
    void loadImage();
};
