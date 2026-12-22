#include "LauncherDialogs.h"
#include "LauncherGrid.h"
#include "LauncherModel.h"
#include "LauncherShell.h"
#include "ThemeManager.h"
#include "UiIcons.h"
#include "WindowPlacement.h"
#include <QAction>
#include <QCollator>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace {
using namespace LauncherUi;
constexpr int nameRole = Qt::UserRole + 40, pathRole = Qt::UserRole + 41, subtitleRole = Qt::UserRole + 42, addedRole = Qt::UserRole + 43;
LauncherEntry fileEntry(const QString &path) { return {{}, QFileInfo(path).completeBaseName(), QDir::cleanPath(QDir::fromNativeSeparators(path))}; }
class CatalogDelegate final : public QStyledItemDelegate {
public:
    explicit CatalogDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    AppSettings::ThemePalette colors;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(200, 56); }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const bool added = index.data(addedRole).toBool(), checked = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        const QRect rect = option.rect.adjusted(1, 2, -1, -2);
        p->save(); p->setRenderHint(QPainter::Antialiasing);
        if (option.state.testFlag(QStyle::State_MouseOver) || option.state.testFlag(QStyle::State_Selected)) {
            p->setPen(Qt::NoPen); p->setBrush(QColor(colors.cardHover)); p->drawRoundedRect(rect, 6, 6);
        }
        if (option.state.testFlag(QStyle::State_HasFocus)) { p->setBrush(Qt::NoBrush); p->setPen(QPen(QColor(colors.accent), 1)); p->drawRoundedRect(rect, 6, 6); }
        const QRect check(rect.left() + 10, rect.center().y() - 8, 16, 16);
        QColor outline(checked ? colors.accent : colors.secondaryText); if (added) outline.setAlpha(100);
        p->setPen(QPen(outline, 1)); p->setBrush(checked ? QBrush(outline) : Qt::NoBrush); p->drawRoundedRect(check, 4, 4);
        if (checked) {
            p->setPen(QPen(QColor(colors.accentText), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath mark; mark.moveTo(check.left() + 3, check.top() + 8); mark.lineTo(check.left() + 6.5, check.top() + 11.5); mark.lineTo(check.left() + 13, check.top() + 5); p->drawPath(mark);
        }
        if (added) p->setOpacity(0.65);
        paintAppIcon(p, QRect(rect.left() + 38, rect.center().y() - 16, 32, 32), qvariant_cast<QIcon>(index.data(Qt::DecorationRole)), QColor(colors.secondaryText));
        const int left = rect.left() + 82, width = qMax(40, rect.right() - left - 8);
        QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::Normal); p->setFont(font); p->setPen(QColor(colors.text));
        const QString subtitle = index.data(subtitleRole).toString();
        p->drawText(QRect(left, subtitle.isEmpty() ? rect.top() : rect.top() + 6, width, subtitle.isEmpty() ? rect.height() : 21), Qt::AlignVCenter, QFontMetrics(font).elidedText(index.data(nameRole).toString(), Qt::ElideRight, width));
        if (!subtitle.isEmpty()) {
            font.setPixelSize(12); p->setFont(font); p->setPen(QColor(colors.secondaryText));
            p->drawText(QRect(left, rect.top() + 28, width, 18), Qt::AlignVCenter, QFontMetrics(font).elidedText(subtitle, Qt::ElideMiddle, width));
        }
        p->restore();
    }
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &, const QModelIndex &index) override {
        if (!index.isValid() || index.data(addedRole).toBool()) return false;
        const bool click = event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton;
        const bool key = event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space;
        if (click || key) return model->setData(index, index.data(Qt::CheckStateRole).toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
        return false;
    }
};
class AddAppDialog final : public QDialog {
public:
    AddAppDialog(LauncherModel *model, LauncherShell *service, QWidget *parent) : QDialog(parent), apps(model), shell(service) {
        setWindowTitle(QStringLiteral("添加应用 · 侧影")); setModal(true);
        auto *root = new QVBoxLayout(this); root->setContentsMargins(24, 20, 24, 20); root->setSpacing(12);
        auto *title = new QLabel(QStringLiteral("添加应用"), this); title->setObjectName("detailTitle"); root->addWidget(title);
        auto *description = new QLabel(QStringLiteral("从开始菜单选择，也可以添加程序或快捷方式。"), this); description->setObjectName("hintLabel"); description->setWordWrap(true); root->addWidget(description);
        auto *searchRow = new QHBoxLayout; searchRow->setSpacing(8);
        search = new QLineEdit(this); search->setPlaceholderText(QStringLiteral("搜索应用")); search->setClearButtonEnabled(false);
        searchLeading = search->addAction(QIcon(), QLineEdit::LeadingPosition);
        searchClear = search->addAction(QIcon(), QLineEdit::TrailingPosition);
        searchClear->setVisible(false);
        searchClear->setToolTip(QStringLiteral("清除搜索"));
        connect(searchClear, &QAction::triggered, this, [this] { search->clear(); search->setFocus(); });
        searchRow->addWidget(search, 1);
        refresh = new QToolButton(this); refresh->setText(QStringLiteral("刷新")); refresh->setObjectName("topActionButton"); refresh->setFixedSize(52, 34); refresh->setToolTip(QStringLiteral("重新读取开始菜单")); searchRow->addWidget(refresh); root->addLayout(searchRow);
        items = new QStandardItemModel(this); proxy = new QSortFilterProxyModel(this); proxy->setSourceModel(items); proxy->setFilterRole(nameRole); proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        list = new QListView(this); list->setModel(proxy); delegate = new CatalogDelegate(list); list->setItemDelegate(delegate); list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        list->setUniformItemSizes(true); list->setMouseTracking(true); list->setSelectionMode(QAbstractItemView::SingleSelection); list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel); list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setAccessibleName(QStringLiteral("开始菜单中的应用")); root->addWidget(list, 1);
        auto *selectionRow = new QHBoxLayout; selectionCount = new QLabel(this); selectionCount->setObjectName("hintLabel"); selectionRow->addWidget(selectionCount); selectionRow->addStretch();
        clear = new QPushButton(QStringLiteral("清空已选"), this); clear->setObjectName("viewerToolButton"); selectionRow->addWidget(clear); root->addLayout(selectionRow);
        hint = new QLabel(this); hint->setObjectName("hintLabel"); hint->setWordWrap(true); root->addWidget(hint);
        auto *footer = new QHBoxLayout; auto *choose = new QPushButton(QStringLiteral("选择文件…"), this); footer->addWidget(choose); footer->addStretch();
        auto *cancel = new QPushButton(QStringLiteral("取消"), this); footer->addWidget(cancel); add = new QPushButton(QStringLiteral("添加"), this); add->setObjectName("primaryButton"); add->setDefault(true); footer->addWidget(add); root->addLayout(footer);
        for (const auto &entry : apps->entries()) existing.insert(pathKey(entry.path));
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject); connect(add, &QPushButton::clicked, this, &QDialog::accept);
        connect(refresh, &QToolButton::clicked, this, [this] { beginRefresh(); });
        connect(clear, &QPushButton::clicked, this, [this] { chosen.clear(); rebuild(); });
        connect(search, &QLineEdit::textChanged, this, [this](const QString &text) { if (searchClear) searchClear->setVisible(!text.isEmpty()); proxy->setFilterFixedString(text.trimmed()); updateHint(); iconTimer.start(); });
        connect(items, &QStandardItemModel::itemChanged, this, [this](QStandardItem *item) {
            if (rebuilding || item->data(addedRole).toBool()) return;
            const QString key = pathKey(item->data(pathRole).toString());
            if (item->checkState() == Qt::Checked) chosen.insert(key); else chosen.remove(key); updateCount();
        });
        connect(choose, &QPushButton::clicked, this, [this] {
            const auto files = QFileDialog::getOpenFileNames(this, QStringLiteral("选择应用"), {}, QStringLiteral("程序与快捷方式 (*.exe *.lnk)"), nullptr, QFileDialog::DontResolveSymlinks);
            QString duplicate;
            for (const auto &path : files) if (supportedPath(path)) {
                const auto entry = fileEntry(path); const auto key = pathKey(path);
                if (existing.contains(key)) { if (duplicate.isEmpty()) duplicate = path; }
                else { manual.insert(key, entry); chosen.insert(key); }
            }
            if (chosen.isEmpty() && !duplicate.isEmpty()) { existingRequest = fileEntry(duplicate); accept(); return; }
            mergeCatalog(catalog); search->clear();
        });
        connect(shell, &LauncherShell::catalogReady, this, [this](const QList<LauncherEntry> &entries, const QString &error) {
            loading = false; catalogError = error; refresh->setEnabled(true); mergeCatalog(entries);
        });
        connect(shell, &LauncherShell::iconReady, this, [this](const QString &path, const QImage &image) {
            const QString key = pathKey(path);
            if (image.isNull()) { requested.remove(requestKey(path)); return; }
            icons.insert(key, QIcon(QPixmap::fromImage(image)));
            if (auto *item = byPath.value(key, nullptr)) item->setIcon(icons.value(key));
        });
        iconTimer.setSingleShot(true); iconTimer.setInterval(0); connect(&iconTimer, &QTimer::timeout, this, [this] { requestVisibleIcons(); });
        connect(list->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { iconTimer.start(); });
        applyTheme();
        if (shell->hasCatalogCache()) mergeCatalog(shell->cachedCatalog()); else { updateCount(); updateHint(); }
        placeWindow(this, QSize(520, 600));
        QTimer::singleShot(0, this, [this] { search->setFocus(); beginRefresh(); });
    }
    QList<LauncherEntry> selectedEntries() const {
        if (!existingRequest.path.isEmpty()) return {existingRequest};
        QList<LauncherEntry> selected;
        for (const auto &entry : candidates) if (chosen.contains(pathKey(entry.path)) && !existing.contains(pathKey(entry.path))) selected.append(entry);
        return selected;
    }
protected:
    void resizeEvent(QResizeEvent *event) override { QDialog::resizeEvent(event); iconTimer.start(); }
    bool event(QEvent *event) override {
        const bool result = QDialog::event(event);
        if (event->type() == QEvent::DevicePixelRatioChange && delegate) { requested.clear(); applyTheme(); iconTimer.start(); }
        return result;
    }
private:
    QString requestKey(const QString &path) const { return pathKey(path) + QLatin1Char('@') + QString::number(devicePixelRatioF(), 'f', 2); }
    void applyTheme() {
        const auto palette = ThemeManager::paletteFromSettings();
        const auto dpr = devicePixelRatioF();
        if (searchLeading) searchLeading->setIcon(tintedIcon("search", palette.secondaryText, dpr, 13));
        if (searchClear) searchClear->setIcon(tintedIcon("close", palette.secondaryText, dpr, 12));
        delegate->colors = palette;
        list->viewport()->update();
        ThemeManager::applyNativeFrame(this, palette);
    }
    void beginRefresh() {
        loading = true; catalogError.clear(); refresh->setEnabled(false); updateHint();
        // Force is explicit here; ordinary scrolling keeps the shell's cache.
        requested.clear(); iconTimer.start(); shell->scanStartMenu();
    }
    void mergeCatalog(const QList<LauncherEntry> &entries) {
        QHash<QString, LauncherEntry> keep = manual;
        for (const auto &entry : candidates) if (chosen.contains(pathKey(entry.path))) keep.insert(pathKey(entry.path), entry);
        catalog = entries;
        for (const auto &entry : entries) if (supportedPath(entry.path)) keep.insert(pathKey(entry.path), entry);
        candidates = keep.values();
        QCollator order; order.setCaseSensitivity(Qt::CaseInsensitive); order.setNumericMode(true);
        std::stable_sort(candidates.begin(), candidates.end(), [&order](const LauncherEntry &a, const LauncherEntry &b) {
            const int compared = order.compare(a.name, b.name); return compared ? compared < 0 : pathKey(a.path) < pathKey(b.path);
        });
        rebuild();
    }
    void rebuild() {
        const int oldScroll = list->verticalScrollBar()->value();
        const int first = qBound(0, oldScroll / 56, qMax(0, proxy->rowCount() - 1));
        const QString anchor = pathKey(proxy->index(first, 0).data(pathRole).toString());
        const int offset = proxy->rowCount() ? list->visualRect(proxy->index(first, 0)).top() : 0;
        const QString selected = pathKey(list->currentIndex().data(pathRole).toString());
        QHash<QString, int> names; for (const auto &entry : candidates) ++names[entry.name.toCaseFolded()];
        rebuilding = true; byPath.clear(); items->clear();
        for (const auto &entry : candidates) {
            const QString key = pathKey(entry.path); const bool already = existing.contains(key);
            auto *item = new QStandardItem(entry.name); item->setData(entry.name, nameRole); item->setData(entry.path, pathRole); item->setData(already, addedRole);
            item->setData(already ? QStringLiteral("已添加") : names.value(entry.name.toCaseFolded()) > 1 ? QDir::toNativeSeparators(QFileInfo(entry.path).path()) : QString(), subtitleRole);
            item->setToolTip(entry.name + '\n' + QDir::toNativeSeparators(entry.path));
            item->setFlags(already ? Qt::NoItemFlags : Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(already || chosen.contains(key) ? Qt::Checked : Qt::Unchecked);
            if (icons.contains(key)) item->setIcon(icons.value(key));
            items->appendRow(item); byPath.insert(key, item);
        }
        rebuilding = false;
        list->doItemsLayout();
        if (auto *item = byPath.value(selected, nullptr)) list->setCurrentIndex(proxy->mapFromSource(item->index()));
        if (auto *item = byPath.value(anchor, nullptr)) {
            const auto index = proxy->mapFromSource(item->index());
            if (index.isValid()) { list->scrollTo(index, QAbstractItemView::PositionAtTop); list->verticalScrollBar()->setValue(list->verticalScrollBar()->value() - offset); }
            else list->verticalScrollBar()->setValue(oldScroll);
        } else list->verticalScrollBar()->setValue(oldScroll);
        updateCount(); updateHint(); iconTimer.start();
    }
    void updateCount() {
        add->setEnabled(!chosen.isEmpty()); clear->setEnabled(!chosen.isEmpty());
        selectionCount->setText(chosen.isEmpty() ? QStringLiteral("选择要添加的应用") : QStringLiteral("已选 %1 个").arg(chosen.size()));
        add->setText(chosen.isEmpty() ? QStringLiteral("添加") : QStringLiteral("添加 %1 个").arg(chosen.size()));
    }
    void updateHint() {
        if (loading) hint->setText(candidates.isEmpty() ? QStringLiteral("正在读取开始菜单…") : QStringLiteral("正在刷新开始菜单…"));
        else if (!catalogError.isEmpty()) hint->setText(QStringLiteral("部分应用未能读取，可点击刷新重试，或通过“选择文件”添加。"));
        else if (!proxy->rowCount()) hint->setText(search->text().trimmed().isEmpty() ? QStringLiteral("开始菜单中没有找到应用，可以通过“选择文件”添加。") : QStringLiteral("没有找到应用，也可以通过“选择文件”添加。"));
        else hint->setText(QStringLiteral("未列出的应用可以通过“选择文件”添加。"));
    }
    void requestVisibleIcons() {
        const int first = qMax(0, list->verticalScrollBar()->value() / 56 - 1);
        const int end = qMin(proxy->rowCount(), (list->verticalScrollBar()->value() + list->viewport()->height() + 55) / 56 + 1);
        for (int row = first; row < end; ++row) {
            const auto index = proxy->index(row, 0); const QString path = index.data(pathRole).toString(), key = requestKey(path);
            if (!requested.contains(key)) { requested.insert(key); shell->requestIcon(path, 32, devicePixelRatioF()); }
        }
    }
    LauncherModel *apps;
    LauncherShell *shell;
    QLineEdit *search = nullptr;
    QAction *searchLeading = nullptr, *searchClear = nullptr;
    QListView *list = nullptr;
    QStandardItemModel *items = nullptr;
    QSortFilterProxyModel *proxy = nullptr;
    CatalogDelegate *delegate = nullptr;
    QLabel *hint = nullptr, *selectionCount = nullptr;
    QPushButton *add = nullptr, *clear = nullptr;
    QToolButton *refresh = nullptr;
    QTimer iconTimer;
    QList<LauncherEntry> candidates, catalog;
    QSet<QString> existing, chosen, requested;
    QHash<QString, LauncherEntry> manual;
    QHash<QString, QIcon> icons;
    QHash<QString, QStandardItem *> byPath;
    LauncherEntry existingRequest;
    QString catalogError;
    bool loading = false, rebuilding = false;
};
} // namespace

QList<LauncherEntry> chooseLauncherEntries(LauncherModel *model, LauncherShell *shell, QWidget *parent) {
    AddAppDialog dialog(model, shell, parent);
    return dialog.exec() == QDialog::Accepted ? dialog.selectedEntries() : QList<LauncherEntry>();
}
bool editLauncherEntry(LauncherModel *model, const QString &id, QWidget *parent, bool chooseLocationOnly) {
    using namespace LauncherUi;
    const auto entry = model->entry(id); if (entry.id.isEmpty()) return false;
    if (chooseLocationOnly) {
        const auto path = QFileDialog::getOpenFileName(parent, QStringLiteral("重新选择应用位置"), QFileInfo(entry.path).path(), QStringLiteral("程序与快捷方式 (*.exe *.lnk)"), nullptr, QFileDialog::DontResolveSymlinks);
        return !path.isEmpty() && model->editEntry(id, entry.name, path);
    }
    QDialog dialog(parent); dialog.setWindowTitle(QStringLiteral("编辑应用 · 侧影")); dialog.setModal(true);
    auto *layout = new QVBoxLayout(&dialog); layout->setContentsMargins(24, 20, 24, 20); layout->setSpacing(14);
    auto *title = new QLabel(QStringLiteral("编辑应用"), &dialog); title->setObjectName("detailTitle"); layout->addWidget(title);
    auto *form = new QFormLayout; form->setSpacing(12);
    auto *nameGroup = new QVBoxLayout; nameGroup->setSpacing(4);
    auto *name = new QLineEdit(entry.name, &dialog); name->setMaxLength(120); nameGroup->addWidget(name);
    auto *nameError = new QLabel(&dialog); nameError->setObjectName("errorLabel"); nameError->hide(); nameGroup->addWidget(nameError); form->addRow(QStringLiteral("名称"), nameGroup);
    auto *pathGroup = new QVBoxLayout; pathGroup->setSpacing(4); auto *pathRow = new QHBoxLayout; pathRow->setSpacing(8);
    auto *path = new QLineEdit(QDir::toNativeSeparators(entry.path), &dialog); path->setMinimumWidth(180); pathRow->addWidget(path, 1);
    auto *browse = new QPushButton(QStringLiteral("浏览…"), &dialog); pathRow->addWidget(browse); pathGroup->addLayout(pathRow);
    auto *pathError = new QLabel(&dialog); pathError->setWordWrap(true); pathError->setObjectName("errorLabel"); pathError->hide(); pathGroup->addWidget(pathError); form->addRow(QStringLiteral("程序位置"), pathGroup); layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save, &dialog);
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消")); buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存")); layout->addWidget(buttons);
    QObject::connect(name, &QLineEdit::textEdited, nameError, &QWidget::hide); QObject::connect(path, &QLineEdit::textEdited, pathError, &QWidget::hide);
    QObject::connect(browse, &QPushButton::clicked, &dialog, [&dialog, path, pathError] {
        const auto selected = QFileDialog::getOpenFileName(&dialog, QStringLiteral("选择应用"), QFileInfo(path->text()).path(), QStringLiteral("程序与快捷方式 (*.exe *.lnk)"), nullptr, QFileDialog::DontResolveSymlinks);
        if (!selected.isEmpty()) { path->setText(QDir::toNativeSeparators(selected)); pathError->hide(); }
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [model, &dialog, name, path, nameError, pathError, id] {
        if (name->text().trimmed().isEmpty()) { nameError->setText(QStringLiteral("请输入应用名称")); nameError->show(); name->setFocus(); return; }
        if (!supportedPath(path->text().trimmed())) { pathError->setText(QStringLiteral("请选择程序或快捷方式（.exe、.lnk）。")); pathError->show(); return; }
        for (const auto &other : model->entries()) if (other.id != id && pathKey(other.path) == pathKey(path->text().trimmed())) { pathError->setText(QStringLiteral("这个应用已在列表中")); pathError->show(); return; }
        if (model->editEntry(id, name->text(), path->text())) dialog.accept();
    });
    placeWindow(&dialog, QSize(520, 280)); name->setFocus(); name->selectAll(); return dialog.exec() == QDialog::Accepted;
}
