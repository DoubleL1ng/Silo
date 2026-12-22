#include "HistoryDetail.h"
#include "AppSettings.h"
#include "FileSaver.h"
#include "HistoryModel.h"
#include "HistoryRepository.h"
#include "ImageViewer.h"
#include "ThemeManager.h"
#include "WindowPlacement.h"
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QtConcurrentRun>

HistoryDetail::HistoryDetail(HistoryModel *source, HistoryPersistence *storage)
    : model(source), persistence(storage)
{
    setWindowTitle(QStringLiteral("记录详情 · 侧影"));
    auto *layout = new QVBoxLayout(this); layout->setContentsMargins(24, 20, 24, 20); layout->setSpacing(12);
    title = new QLabel(this); title->setObjectName("detailTitle"); layout->addWidget(title);
    metadata = new QLabel(this); metadata->setObjectName("hintLabel"); metadata->setWordWrap(true); layout->addWidget(metadata);
    body = new QVBoxLayout; layout->addLayout(body, 1);
    status = new QLabel(this); status->setObjectName("hintLabel"); status->setWordWrap(true); status->setTextInteractionFlags(Qt::TextSelectableByMouse); layout->addWidget(status);
    auto *bar = new QHBoxLayout;
    moreButton = new QPushButton(QStringLiteral("更多"), this); bar->addWidget(moreButton); bar->addStretch();
    folderButton = new QPushButton(QStringLiteral("打开文件夹"), this); folderButton->hide(); folderButton->setAutoDefault(false); bar->addWidget(folderButton);
    connect(folderButton, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(savedPath).absolutePath())); });
    auto *close = new QPushButton(QStringLiteral("关闭"), this); bar->addWidget(close);
    copyButton = new QPushButton(QStringLiteral("复制"), this); copyButton->setProperty("accent", true); bar->addWidget(copyButton);
    for (auto *button : {moreButton, close, copyButton}) button->setAutoDefault(false);
    layout->addLayout(bar);
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    connect(copyButton, &QPushButton::clicked, this, [this] { emit copyRequested(id, false); });
    connect(moreButton, &QPushButton::clicked, this, [this] { emit menuRequested(id); });
    connect(this, &QDialog::finished, this, [this] {
        AppSettings::createSettings().setValue("windows/detail", saveGeometry());
        ++imageRequest; original = {}; if (viewer) viewer->setImage({});
    });
    connect(model, &HistoryModel::stateChanged, this, &HistoryDetail::refreshState);
    connect(model, &HistoryModel::structureChanged, this, &HistoryDetail::refreshState);
    connect(persistence, &HistoryPersistence::imageReady, this, [this](const QString &entryId, quint64 request, const QImage &image) {
        if (id != entryId || request != imageRequest || !viewer || !model->find(id)) return;
        original = image;
        if (!image.isNull()) {
            if (auto *entry = model->find(id)) entry->error.clear();
            model->thumbnailReady(id, image.scaled(640, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        viewer->setImage(image);
        copyButton->setEnabled(!image.isNull());
        if (imageSaveButton) imageSaveButton->setEnabled(!image.isNull());
        status->setText(image.isNull() ? QStringLiteral("无法读取图片，请重试。") : QStringLiteral("%1 × %2 像素").arg(image.width()).arg(image.height()));
    });
    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, this, &HistoryDetail::showFind);
    const auto settings = AppSettings::createSettings();
    placeWindow(this, QSize(800, 620), settings.value("windows/detail").toByteArray());
    refreshTheme();
}
void HistoryDetail::refreshTheme() {
    const auto palette = ThemeManager::paletteFromSettings();
    setStyleSheet(ThemeManager::dialogStyleSheet(palette));
    ThemeManager::applyNativeFrame(this, palette);
}
void HistoryDetail::showResult(const QString &message) { status->setText(message); }
void HistoryDetail::showSavedFile(const QString &path, const QString &warning) {
    savedPath = path; status->setText(QStringLiteral("已保存到 %1").arg(path) + (warning.isEmpty() ? QString() : QLatin1Char('\n') + warning)); folderButton->show();
}
void HistoryDetail::openEntry(const QString &entryId)
{
    const auto *entry = model->find(entryId);
    if (!entry) return;
    if (id == entryId && isVisible()) { raise(); activateWindow(); return; }
    id = entryId; ++imageRequest; original = {};
    title->setText(entry->type == ContentType::Image ? QStringLiteral("图片") : entry->type == ContentType::Files ? QStringLiteral("文件") : QStringLiteral("文本"));
    setWindowTitle(title->text() + QStringLiteral(" · 侧影"));
    status->clear();
    folderButton->hide(); savedPath.clear();
    if (content) delete content;
    content = new QWidget(this); body->addWidget(content);
    text = nullptr; findEdit = nullptr; viewer = nullptr; files = nullptr; imageSaveButton = nullptr;
    if (entry->type == ContentType::Image) {
        auto *layout = new QVBoxLayout(content); layout->setContentsMargins(0, 0, 0, 0);
        viewer = new ImageViewer(content); layout->addWidget(viewer, 1);
        auto *bar = new QHBoxLayout;
        auto *retry = new QPushButton(QStringLiteral("重新加载"), content);
        auto *save = new QPushButton(QStringLiteral("另存为…"), content);
        imageSaveButton = save;
        retry->setAutoDefault(false); save->setAutoDefault(false); bar->addWidget(retry); bar->addWidget(save); bar->addStretch(); layout->addLayout(bar);
        connect(retry, &QPushButton::clicked, this, &HistoryDetail::loadImage);
        connect(save, &QPushButton::clicked, this, [this, save] {
            save->setEnabled(false);
            const QPointer<QPushButton> button = save;
            const auto requestedId = id;
            FileSaver::chooseAndSave(this, original, [this, button, requestedId](const QString &path, const QString &error) {
                if (button) button->setEnabled(true);
                if (requestedId != id) return;
                if (!path.isEmpty()) showSavedFile(path, error);
                else if (!error.isEmpty()) status->setText(error);
            });
        });
        loadImage();
    } else if (entry->type == ContentType::Files) buildFiles(*entry);
    else buildText(*entry);
    refreshState(); show(); raise(); activateWindow();
    if (text) text->setFocus();
    else if (viewer) viewer->canvas->setFocus();
    else if (files) files->setFocus();
}
void HistoryDetail::loadImage()
{
    const auto *entry = model->find(id);
    if (!entry || !viewer) return;
    ++imageRequest;
    if (!entry->image.isNull()) { original = entry->image; viewer->setImage(original); copyButton->setEnabled(true); if (imageSaveButton) imageSaveButton->setEnabled(true); status->setText(QStringLiteral("%1 × %2 像素").arg(original.width()).arg(original.height())); }
    else {
        original = {}; status->setText(QStringLiteral("正在加载图片…")); copyButton->setEnabled(false);
        if (imageSaveButton) imageSaveButton->setEnabled(false);
        persistence->readImage(id, entry->imageFile, imageRequest);
    }
}
void HistoryDetail::buildText(const HistoryEntry &entry)
{
    auto *layout = new QVBoxLayout(content); layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QHBoxLayout;
    auto *findButton = new QPushButton(QStringLiteral("查找"), content);
    auto *wrap = new QPushButton(QStringLiteral("自动换行"), content); wrap->setCheckable(true); wrap->setChecked(true);
    auto *fontSize = new QComboBox(content); for (int size : {12, 14, 16, 18, 20}) fontSize->addItem(QString::number(size), size); fontSize->setCurrentIndex(1); fontSize->setFixedWidth(76); fontSize->setToolTip(QStringLiteral("文字大小")); fontSize->setAccessibleName(QStringLiteral("文字大小"));
    auto *plain = new QPushButton(QStringLiteral("复制为文本"), content); plain->setToolTip(QStringLiteral("复制文字，不保留格式")); plain->setVisible(entry.type == ContentType::Html);
    for (auto *button : {findButton, wrap, plain}) { button->setAutoDefault(false); button->setObjectName("viewerToolButton"); }
    bar->addWidget(findButton); bar->addWidget(wrap); bar->addWidget(fontSize); bar->addStretch(); bar->addWidget(plain); layout->addLayout(bar);
    findEdit = new QLineEdit(content); findEdit->setPlaceholderText(QStringLiteral("查找内容")); findEdit->setToolTip(QStringLiteral("Enter 查找下一处，Shift+Enter 查找上一处")); findEdit->setClearButtonEnabled(true); findEdit->hide(); layout->addWidget(findEdit);
    findCount = new QLabel(content); findCount->setObjectName("hintLabel"); findCount->hide(); layout->addWidget(findCount);
    text = new QPlainTextEdit(content); text->setReadOnly(true);
    auto contentFont = text->font(); contentFont.setPixelSize(14); text->setFont(contentFont);
    text->setPlainText(entry.type == ContentType::Html ? entry.preview() : entry.plain);
    text->setTabStopDistance(32); layout->addWidget(text, 1);
    if (entry.type == ContentType::Html) status->setText(QStringLiteral("这里仅显示文字。点击“复制”会保留原格式。")); else status->clear();
    connect(findButton, &QPushButton::clicked, this, &HistoryDetail::showFind);
    connect(wrap, &QPushButton::toggled, this, [this](bool checked) { text->setLineWrapMode(checked ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap); });
    connect(fontSize, &QComboBox::currentIndexChanged, this, [this, fontSize] { auto font = text->font(); font.setPixelSize(fontSize->currentData().toInt()); text->setFont(font); });
    connect(plain, &QPushButton::clicked, this, [this] { emit copyRequested(id, true); });
    connect(findEdit, &QLineEdit::returnPressed, this, [this] { findNext(QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier)); });
    connect(findEdit, &QLineEdit::textChanged, this, [this](const QString &query) {
        const int count = query.isEmpty() ? 0 : text->toPlainText().count(query, Qt::CaseInsensitive);
        findCount->setText(QStringLiteral("%1 处匹配").arg(count));
    });
}
void HistoryDetail::showFind()
{
    if (!findEdit) return;
    findEdit->show(); findCount->show(); findEdit->setFocus(); findEdit->selectAll();
}
void HistoryDetail::findNext(bool backwards)
{
    if (!text || !findEdit || findEdit->text().isEmpty()) return;
    auto flags = backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    if (!text->find(findEdit->text(), flags)) {
        auto cursor = text->textCursor(); cursor.movePosition(backwards ? QTextCursor::End : QTextCursor::Start); text->setTextCursor(cursor);
        text->find(findEdit->text(), flags);
    }
    const auto selection = text->textCursor();
    const int position = text->toPlainText().left(selection.selectionEnd()).count(findEdit->text(), Qt::CaseInsensitive);
    findCount->setText(QStringLiteral("%1 / %2 处匹配").arg(position).arg(text->toPlainText().count(findEdit->text(), Qt::CaseInsensitive)));
}
void HistoryDetail::buildFiles(const HistoryEntry &entry)
{
    auto *layout = new QVBoxLayout(content); layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QHBoxLayout;
    auto *open = new QPushButton(QStringLiteral("打开"), content);
    auto *folder = new QPushButton(QStringLiteral("打开文件位置"), content);
    auto *path = new QPushButton(QStringLiteral("复制路径"), content);
    auto *all = new QPushButton(QStringLiteral("复制全部路径"), content);
    for (auto *button : {open, folder, path, all}) { button->setAutoDefault(false); bar->addWidget(button); }
    layout->addLayout(bar);
    files = new QListWidget(content); files->setWordWrap(true); layout->addWidget(files, 1);
    QStringList paths;
    for (const auto &url : entry.urls) {
        const auto value = url.toDisplayString(QUrl::PreferLocalFile); paths << value;
        auto *item = new QListWidgetItem(QStringLiteral("%1\n%2\n正在检查…").arg(QFileInfo(url.toLocalFile()).fileName(), value), files);
        item->setData(Qt::UserRole, url); item->setData(Qt::UserRole + 1, -1);
    }
    for (auto *button : {open, folder, path}) button->setEnabled(false);
    connect(files, &QListWidget::currentRowChanged, this, [open, folder, path](int row) { for (auto *button : {open, folder, path}) button->setEnabled(row >= 0); });
    connect(path, &QPushButton::clicked, this, [this] { if (files->currentItem()) QApplication::clipboard()->setText(files->currentItem()->data(Qt::UserRole).toUrl().toDisplayString(QUrl::PreferLocalFile)); });
    connect(all, &QPushButton::clicked, this, [paths] { QApplication::clipboard()->setText(paths.join('\n')); });
    auto openCurrent = [this](bool parent) {
        auto *item = files->currentItem(); if (!item) return;
        const auto url = item->data(Qt::UserRole).toUrl();
        if (item->data(Qt::UserRole + 1).toInt() == 0) { status->setText(QStringLiteral("文件已移动或删除，可复制路径。")); return; }
        if (!QDesktopServices::openUrl(parent && url.isLocalFile() ? QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absolutePath()) : url)) status->setText(QStringLiteral("无法打开此路径，可复制路径后重试。"));
    };
    connect(open, &QPushButton::clicked, this, [openCurrent] { openCurrent(false); });
    connect(folder, &QPushButton::clicked, this, [openCurrent] { openCurrent(true); });
    connect(files, &QListWidget::itemDoubleClicked, this, [openCurrent] { openCurrent(false); });
    auto *valid = new QPushButton(QStringLiteral("仅复制可用文件"), content); valid->setAutoDefault(false); valid->setEnabled(false); layout->addWidget(valid);
    connect(valid, &QPushButton::clicked, this, [this] {
        QList<QUrl> urls;
        for (int i = 0; i < files->count(); ++i) if (files->item(i)->data(Qt::UserRole + 1).toInt() == 1) urls << files->item(i)->data(Qt::UserRole).toUrl();
        auto *mime = new QMimeData; mime->setUrls(urls); QApplication::clipboard()->setMimeData(mime); status->setText(QStringLiteral("已复制 %1 个文件").arg(urls.size()));
    });
    const auto requestId = id;
    auto *watcher = new QFutureWatcher<QList<int>>(content);
    connect(watcher, &QFutureWatcher<QList<int>>::finished, content, [this, watcher, requestId, valid] {
        if (id != requestId || !files) return;
        const auto states = watcher->result(); int missing = 0, existing = 0;
        for (int i = 0; i < qMin(int(states.size()), files->count()); ++i) {
            auto *item = files->item(i); item->setData(Qt::UserRole + 1, states[i]);
            item->setText(item->text().section('\n', 0, 1) + '\n' + (states[i] < 0 ? QStringLiteral("网络或外部位置") : states[i] ? QStringLiteral("可用") : QStringLiteral("已移动或删除")));
            missing += states[i] == 0; existing += states[i] == 1;
        }
        valid->setEnabled(existing > 0);
        status->setText(missing > 0
            ? QStringLiteral("%1 个文件中，%2 个已移动或删除。“复制”仍会包含这些文件的原路径。").arg(states.size()).arg(missing)
            : QStringLiteral("%1 个文件").arg(states.size()));
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([urls = entry.urls] {
        QList<int> states;
        for (const auto &url : urls) {
            const auto path = url.toLocalFile();
            // Do not synchronously probe remote shares or treat an unverified URL as deleted.
            states << (!url.isLocalFile() || path.startsWith("//") || path.startsWith("\\\\") ? -1 : QFileInfo::exists(path) ? 1 : 0);
        }
        return states;
    }));
}
void HistoryDetail::refreshState()
{
    const auto *entry = model->find(id);
    if (!entry) {
        status->setText(QStringLiteral("这条记录已不可用。如果刚刚删除了它，可以返回侧栏撤销。"));
        copyButton->setEnabled(false); moreButton->setEnabled(false); if (content) content->setEnabled(false); return;
    }
    if (content) content->setEnabled(true);
    moreButton->setEnabled(true); copyButton->setEnabled(entry->type != ContentType::Image || !original.isNull());
    auto time = [](qint64 value) { return value > 0 ? QDateTime::fromMSecsSinceEpoch(value).toString("yyyy-MM-dd HH:mm:ss") : QStringLiteral("未知"); };
    const QString storage = !entry->persistent ? QStringLiteral("临时记录 · 退出后清除") : entry->state == SaveState::Saved ? QStringLiteral("已保留") : entry->state == SaveState::Failed ? QStringLiteral("保存失败") : QStringLiteral("正在保存…");
    QString dates = QStringLiteral("添加时间 %1").arg(time(entry->createdAt));
    if (entry->lastUsedAt > 0) dates += QStringLiteral("  ·  最近使用 %1").arg(time(entry->lastUsedAt));
    metadata->setText(dates + QLatin1Char('\n') + storage + (entry->favorite ? QStringLiteral(" · 已收藏") : QString()));
}
void HistoryDetail::reject()
{
    if (findEdit && findEdit->isVisible()) { findEdit->hide(); findCount->hide(); text->setFocus(); return; }
    QDialog::reject();
}
void HistoryDetail::closeEvent(QCloseEvent *event)
{
    AppSettings::createSettings().setValue("windows/detail", saveGeometry());
    ++imageRequest; original = {};
    if (viewer) viewer->setImage({});
    QDialog::reject();
    event->accept();
}
