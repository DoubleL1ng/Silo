#include "SettingsDialog.h"
#include "AppSettings.h"
#include "HistoryRepository.h"
#include "ThemeManager.h"
#include "WindowPlacement.h"
#include "SettingsControls.h"
#include "UiIcons.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

static const QString runRegistry = QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");

namespace {
class SettingsNavDelegate final : public QStyledItemDelegate {
public:
    explicit SettingsNavDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    AppSettings::ThemePalette colors = AppSettings::getLightThemePalette();
    bool dark = false;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(136, 38); }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hover = option.state.testFlag(QStyle::State_MouseOver);
        const QRect rect = option.rect.adjusted(2, 2, -2, -2);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(colors.buttonPressed));
            p->drawRoundedRect(rect, 7, 7);
            p->setBrush(QColor(colors.accent));
            p->drawRoundedRect(QRectF(rect.left() + 1, rect.center().y() - 8, 3, 16), 1.5, 1.5);
        } else if (hover) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(colors.cardHover));
            p->drawRoundedRect(rect, 7, 7);
        }
        static const QStringList kIcons{"settings", "region", "clock", "theme", "info"};
        const int row = index.row();
        QString iconName = (row >= 0 && row < kIcons.size()) ? kIcons[row] : QStringLiteral("settings");
        if (iconName == QLatin1String("theme")) iconName = dark ? QStringLiteral("theme_light") : QStringLiteral("theme_dark");
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
        const QString iconColor = selected ? colors.accent : colors.secondaryText;
        const QIcon icon = tintedIcon(iconName, iconColor, dpr, 16);
        icon.paint(p, QRect(rect.left() + 12, rect.center().y() - 8, 16, 16));
        QFont font = option.font;
        font.setPixelSize(14);
        font.setWeight(QFont::Normal);
        p->setFont(font);
        p->setPen(QColor(colors.text));
        p->drawText(rect.adjusted(36, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, index.data(Qt::DisplayRole).toString());
        p->restore();
    }
};
}

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("设置 · 侧影"));
    setObjectName("settingsDialog");
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *main = new QHBoxLayout;
    main->setContentsMargins(12, 24, 0, 0);
    main->setSpacing(4);
    auto *rail = new QVBoxLayout;
    rail->setSpacing(20);
    auto *navTitle = new QLabel(QStringLiteral("设置"), this);
    navTitle->setObjectName("settingsNavTitle");
    navTitle->setContentsMargins(12, 0, 0, 0);
    rail->addWidget(navTitle);
    navigation = new QListWidget(this);
    navigation->setObjectName("settingsNavigation");
    navigation->setMouseTracking(true);
    navigation->setFixedWidth(148);
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setSpacing(2);
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *navDelegate = new SettingsNavDelegate(navigation);
    navigation->setItemDelegate(navDelegate);
    navigation->addItems({QStringLiteral("常规"), QStringLiteral("截图"), QStringLiteral("历史"), QStringLiteral("外观"), QStringLiteral("关于")});
    for (int i = 0; i < navigation->count(); ++i) navigation->item(i)->setSizeHint(QSize(136, 38));
    rail->addWidget(navigation, 1);
    main->addLayout(rail);
    pages = new QStackedWidget(this);
    main->addWidget(pages, 1);
    root->addLayout(main, 1);
    connect(navigation, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    auto page = [&](const QString &title) {
        auto *container = new QWidget(pages);
        auto *layout = new QVBoxLayout(container);
        layout->setContentsMargins(28, 0, 24, 0);
        layout->setSpacing(6);
        auto *heading = new QLabel(title, container);
        heading->setObjectName("settingsPageTitle");
        layout->addWidget(heading);
        layout->addSpacing(18);
        auto *scroll = new QScrollArea(container);
        scroll->setObjectName("settingsScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *body = new QWidget(scroll);
        body->setObjectName("settingsPageBody");
        auto *bodyLayout = new QVBoxLayout(body);
        bodyLayout->setContentsMargins(0, 0, 8, 24);
        bodyLayout->setSpacing(20);
        bodyLayout->setAlignment(Qt::AlignTop);
        scroll->setWidget(body);
        layout->addWidget(scroll, 1);
        pages->addWidget(container);
        return bodyLayout;
    };
    auto section = [&](QVBoxLayout *body, const QString &title) {
        auto *group = new QWidget(this);
        auto *groupLayout = new QVBoxLayout(group);
        groupLayout->setContentsMargins(0, 0, 0, 0);
        groupLayout->setSpacing(8);
        if (!title.isEmpty()) {
            auto *heading = new QLabel(title, group);
            heading->setObjectName("sectionTitle");
            heading->setContentsMargins(16, 0, 0, 0);
            groupLayout->addWidget(heading);
        }
        auto *card = new QFrame(group);
        card->setObjectName("settingsSection");
        auto *rows = new QVBoxLayout(card);
        rows->setContentsMargins(16, 4, 16, 4);
        rows->setSpacing(0);
        groupLayout->addWidget(card);
        body->addWidget(group);
        return rows;
    };
    auto row = [&](QVBoxLayout *rows, const QString &title, QWidget *control, const QString &description = QString()) {
        auto *item = new QWidget(this);
        auto *line = new QHBoxLayout(item);
        line->setContentsMargins(0, 10, 0, 10);
        line->setSpacing(16);
        auto *copy = new QVBoxLayout;
        copy->setSpacing(5);
        auto *label = new QLabel(title, item);
        label->setObjectName("settingLabel");
        label->setWordWrap(true);
        if (control) label->setBuddy(control);
        copy->addWidget(label);
        if (!description.isEmpty()) {
            auto *detail = new QLabel(description, item);
            detail->setObjectName("hintLabel");
            detail->setWordWrap(true);
            copy->addWidget(detail);
        }
        line->addLayout(copy, 1);
        if (control) {
            control->setAccessibleName(title);
            line->addWidget(control, 0, Qt::AlignVCenter);
        }
        item->setMinimumHeight(description.isEmpty() ? 54 : 66);
        if (rows->count() > 0) {
            auto *sep = new QFrame(rows->parentWidget());
            sep->setObjectName("settingsSeparator");
            sep->setFrameShape(QFrame::HLine);
            rows->addWidget(sep);
        }
        rows->addWidget(item);
    };
    auto hint = [&](QVBoxLayout *body, const QString &text) {
        auto *label = new QLabel(text, this);
        label->setObjectName("hintLabel");
        label->setWordWrap(true);
        body->addWidget(label);
        return label;
    };
    auto keyEdit = [&] {
        auto *edit = new QKeySequenceEdit(this);
        edit->setMaximumSequenceLength(1);
        edit->setFixedWidth(168);
        return edit;
    };
    auto combo = [&] {
        auto *field = new QComboBox(this);
        field->setFixedWidth(168);
        return field;
    };
    auto check = [&] {
        auto *field = new SettingsToggle(this);
        return field;
    };
    auto spin = [&](int min, int max) {
        auto *field = new CommitSpinBox(this);
        field->setRange(min, max);
        field->setFixedWidth(72);
        field->setAlignment(Qt::AlignCenter);
        return field;
    };
    auto numberRow = [&](QSpinBox *field, const QString &unit, bool slider = false) {
        auto *controlRow = new QWidget(this);
        auto *line = new QHBoxLayout(controlRow);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        if (slider) {
            auto *control = new QSlider(Qt::Horizontal, controlRow);
            control->setFixedWidth(92);
            control->setRange(field->minimum(), field->maximum());
            control->setFocusPolicy(Qt::StrongFocus);
            line->addWidget(control);
            connect(control, &QSlider::valueChanged, field, &QSpinBox::setValue);
            connect(field, &QSpinBox::valueChanged, control, &QSlider::setValue);
            connect(control, &QSlider::sliderReleased, this, &SettingsDialog::preview);
        }
        line->addWidget(field);
        auto *unitLabel = new QLabel(unit, controlRow);
        unitLabel->setObjectName("hintLabel");
        unitLabel->setFixedWidth(32);
        unitLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        line->addWidget(unitLabel);
        controlRow->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        return controlRow;
    };
    auto button = [&](const QString &text) {
        auto *control = new QPushButton(text, this);
        control->setMinimumWidth(96);
        control->setAutoDefault(false);
        return control;
    };

    auto *general = page(QStringLiteral("常规"));
    auto *startup = section(general, QStringLiteral("启动与快捷键"));
    autostart = check();
    row(startup, QStringLiteral("开机启动"), autostart);
    panelKey = keyEdit();
    row(startup, QStringLiteral("打开历史记录"), panelKey);
    applicationsKey = keyEdit(); applicationsKey->setClearButtonEnabled(true);
    if (auto *editor = applicationsKey->findChild<QLineEdit *>()) editor->setPlaceholderText(QStringLiteral("未设置"));
    row(startup, QStringLiteral("打开应用"), applicationsKey, QStringLiteral("可选，清空后关闭这个快捷键。"));
    hotkeySummary = hint(general, {});
    hotkeySummary->setObjectName("hotkeySummary");
    hotkeySummary->hide();
    auto *recording = section(general, QStringLiteral("剪贴板记录"));
    mode = combo();
    mode->addItem(QStringLiteral("保留历史"), "persistent");
    mode->addItem(QStringLiteral("退出时清除"), "session");
    row(recording, QStringLiteral("保存方式"), mode, QStringLiteral("仅应用于新记录，已有记录保留。"));
    pauseButton = button(QString());
    row(recording, QStringLiteral("自动记录"), pauseButton, QStringLiteral("暂停后仍可截图和复制历史内容。"));
    pauseState = new QLabel(this);
    pauseState->hide();
    connect(pauseButton, &QPushButton::clicked, this, [this] { emit pauseRequested(); refreshImmediateState(); });

    auto *capture = page(QStringLiteral("截图"));
    auto *captureOptions = section(capture, QStringLiteral("截图方式"));
    captureKey = keyEdit();
    row(captureOptions, QStringLiteral("区域截图快捷键"), captureKey);
    quick = check();
    row(captureOptions, QStringLiteral("快速截图"), quick, QStringLiteral("松开鼠标即完成，不再调整选区。"));
    direct = check();
    row(captureOptions, QStringLiteral("截图后直接复制"), direct, QStringLiteral("跳过预览，复制并加入历史记录。"));
    auto *captureFiles = section(capture, QStringLiteral("保存文件"));
    auto *pathBlock = new QWidget(this);
    auto *pathLayout = new QVBoxLayout(pathBlock);
    pathLayout->setContentsMargins(0, 10, 0, 10);
    pathLayout->setSpacing(8);
    auto *pathLabel = new QLabel(QStringLiteral("保存位置"), pathBlock);
    pathLabel->setObjectName("settingLabel");
    pathLayout->addWidget(pathLabel);
    auto *pathRow = new QHBoxLayout;
    pathRow->setSpacing(8);
    directory = new QLineEdit(this);
    directory->setAccessibleName(QStringLiteral("截图保存位置"));
    auto *browse = button(QStringLiteral("浏览…"));
    browse->setMinimumWidth(72);
    pathRow->addWidget(directory, 1);
    pathRow->addWidget(browse);
    pathLayout->addLayout(pathRow);
    captureFiles->addWidget(pathBlock);
    connect(browse, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getExistingDirectory(this, QStringLiteral("选择保存位置"), directory->text());
        if (!path.isEmpty()) directory->setText(path);
    });
    format = combo();
    format->addItems({"PNG", "JPG"});
    row(captureFiles, QStringLiteral("图片格式"), format);

    auto *history = page(QStringLiteral("历史"));
    auto *historyRules = section(history, QStringLiteral("保留规则"));
    limit = spin(1, 200);
    row(historyRules, QStringLiteral("最多保留"), numberRow(limit, QStringLiteral("条")), QStringLiteral("收藏不计入条数。"));
    retention = combo();
    for (int days : {0, 7, 30, 90}) retention->addItem(days ? QStringLiteral("%1 天").arg(days) : QStringLiteral("不自动过期"), days);
    row(historyRules, QStringLiteral("自动清理"), retention, QStringLiteral("删除超过期限的记录，收藏会保留。"));
    auto *historyStorage = section(history, QStringLiteral("存储与清理"));
    qint64 disk = 0;
    const QDir store(HistoryRepository::storageDir());
    for (const auto &file : QDir(store.filePath("images")).entryInfoList(QDir::Files)) disk += file.size();
    for (const auto &file : store.entryInfoList({"*.json"}, QDir::Files)) disk += file.size();
    auto *openData = button(QStringLiteral("打开文件夹"));
    openData->setToolTip(QDir::toNativeSeparators(HistoryRepository::storageDir()));
    row(historyStorage, QStringLiteral("本地数据"), openData, QStringLiteral("已用 %1 MB").arg(disk / (1024.0 * 1024), 0, 'f', 1));
    connect(openData, &QPushButton::clicked, this, [this] {
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(HistoryRepository::storageDir())))
            setError(QDir(HistoryRepository::storageDir()).exists()
                ? QStringLiteral("无法打开数据文件夹，请稍后重试。")
                : QStringLiteral("保存第一条记录后，会自动创建数据文件夹。"));
    });
    auto *clear = button(QStringLiteral("清空历史…"));
    clear->setObjectName("dangerButton");
    row(historyStorage, QStringLiteral("清理记录"), clear, QStringLiteral("清空前可选择是否保留收藏。"));
    connect(clear, &QPushButton::clicked, this, &SettingsDialog::clearHistoryRequested);

    auto *appearance = page(QStringLiteral("外观"));
    auto *look = section(appearance, QStringLiteral("显示"));
    theme = combo();
    theme->addItem(QStringLiteral("跟随系统"), "system");
    theme->addItem(QStringLiteral("浅色"), "light");
    theme->addItem(QStringLiteral("深色"), "dark");
    row(look, QStringLiteral("主题"), theme);
    width = spin(300, 400);
    width->setObjectName("panelWidth");
    row(look, QStringLiteral("侧栏宽度"), numberRow(width, QStringLiteral("px"), true));
    auto *sidebar = section(appearance, QStringLiteral("侧边栏"));
    dockSide = combo();
    dockSide->addItem(QStringLiteral("右侧"), "right");
    dockSide->addItem(QStringLiteral("左侧"), "left");
    row(sidebar, QStringLiteral("屏幕位置"), dockSide);
    autoHide = check();
    row(sidebar, QStringLiteral("自动收起"), autoHide, QStringLiteral("鼠标离开后收起，固定时保持展开。"));
    themeExample = new QLabel(this);
    themeExample->hide();
    auto *advanced = new QToolButton(this);
    advanced->setText(QStringLiteral("更多调整"));
    advanced->setObjectName("advancedToggle");
    advanced->setCheckable(true);
    advanced->setArrowType(Qt::RightArrow);
    advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    appearance->addWidget(advanced, 0, Qt::AlignLeft);
    auto *advancedBody = new QWidget(this);
    advancedBody->setObjectName("advancedBody");
    auto *advancedLayout = new QVBoxLayout(advancedBody);
    advancedLayout->setContentsMargins(0, 0, 0, 0);
    advancedLayout->setSpacing(20);
    auto *strip = section(advancedLayout, QStringLiteral("停靠条"));
    stripWidth = spin(4, 20);
    stripHeight = spin(40, 140);
    stripRadius = spin(0, 10);
    autoHideDelay = spin(0, 5000);
    allowDrag = check();
    row(strip, QStringLiteral("宽度"), numberRow(stripWidth, QStringLiteral("px")));
    row(strip, QStringLiteral("高度"), numberRow(stripHeight, QStringLiteral("px")));
    row(strip, QStringLiteral("圆角"), numberRow(stripRadius, QStringLiteral("px")));
    row(strip, QStringLiteral("收起延迟"), numberRow(autoHideDelay, QStringLiteral("毫秒")));
    row(strip, QStringLiteral("允许拖动"), allowDrag);
    appearance->addWidget(advancedBody);
    advancedBody->hide();
    connect(advanced, &QToolButton::toggled, this, [advanced, advancedBody](bool checked) {
        advancedBody->setVisible(checked);
        advanced->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
    });

    auto *about = page(QStringLiteral("关于"));
    auto *identity = section(about, QString());
    auto *version = new QLabel(QStringLiteral("版本 %1").arg(QCoreApplication::applicationVersion()), this);
    version->setObjectName("hintLabel");
    row(identity, QStringLiteral("侧影 Silo"), version, QStringLiteral("轻量截图与剪贴板工具"));
    auto *repo = button(QStringLiteral("GitHub"));
    row(identity, QStringLiteral("项目主页"), repo);
    connect(repo, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(AppSettings::kGitHubUrl)); });
    auto *tips = section(about, QStringLiteral("常用操作"));
    auto keyLabel = [&](const QString &text) {
        auto *label = new QLabel(text, this);
        label->setObjectName("shortcutLabel");
        return label;
    };
    row(tips, QStringLiteral("复制记录"), keyLabel(QStringLiteral("单击")));
    row(tips, QStringLiteral("查看详情"), keyLabel(QStringLiteral("空格")));
    row(tips, QStringLiteral("搜索记录"), keyLabel(QStringLiteral("Ctrl + F")));
    row(tips, QStringLiteral("删除记录"), keyLabel(QStringLiteral("Delete")));
    auto *quit = button(QStringLiteral("退出侧影"));
    quit->setObjectName("exitApplication");
    about->addWidget(quit, 0, Qt::AlignLeft);
    connect(quit, &QPushButton::clicked, this, &SettingsDialog::exitRequested);

    auto *footer = new QFrame(this);
    footer->setObjectName("settingsFooter");
    auto *footerLayout = new QVBoxLayout(footer);
    footerLayout->setContentsMargins(24, 14, 24, 16);
    footerLayout->setSpacing(8);
    error = new QLabel(footer);
    error->setObjectName("errorLabel");
    error->setWordWrap(true);
    error->setTextInteractionFlags(Qt::TextSelectableByMouse);
    error->hide();
    footerLayout->addWidget(error);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch();
    auto *cancel = button(QStringLiteral("取消"));
    applyButton = button(QStringLiteral("应用"));
    auto *ok = button(QStringLiteral("确定"));
    ok->setObjectName("primaryButton");
    ok->setDefault(true);
    for (auto *control : {cancel, applyButton, ok}) {
        control->setFixedSize(84, 36);
        buttons->addWidget(control);
    }
    footerLayout->addLayout(buttons);
    root->addWidget(footer);
    connect(cancel, &QPushButton::clicked, this, &SettingsDialog::reject);
    connect(ok, &QPushButton::clicked, this, &SettingsDialog::accept);
    connect(applyButton, &QPushButton::clicked, this, [this] { apply(); });

    load();
    for (auto *field : findChildren<QComboBox *>()) connect(field, &QComboBox::currentIndexChanged, this, &SettingsDialog::updateDirty);
    for (auto *field : findChildren<QSpinBox *>()) connect(field, &QSpinBox::valueChanged, this, &SettingsDialog::updateDirty);
    for (auto *field : findChildren<QCheckBox *>()) connect(field, &QCheckBox::toggled, this, &SettingsDialog::updateDirty);
    connect(directory, &QLineEdit::textChanged, this, &SettingsDialog::updateDirty);
    for (auto *field : {captureKey, panelKey, applicationsKey}) connect(field, &QKeySequenceEdit::keySequenceChanged, this, &SettingsDialog::updateDirty);
    previewTimer.setSingleShot(true);
    previewTimer.setInterval(80);
    connect(&previewTimer, &QTimer::timeout, this, &SettingsDialog::preview);
    connect(theme, &QComboBox::currentIndexChanged, this, &SettingsDialog::preview);
    connect(width, &QSpinBox::valueChanged, this, [this] { if (!previewTimer.isActive()) previewTimer.start(); });
    updateExample();
    const auto settings = AppSettings::createSettings();
    placeWindow(this, QSize(780, 640), settings.value("windows/settings").toByteArray());
    setMinimumSize(qMin(640, activeWorkArea().width() - 32), qMin(480, activeWorkArea().height() - 32));
    showPage(settings.value("windows/settingsPage", 0).toInt());
    refreshImmediateState();
    updateDirty();
    connect(this, &QDialog::finished, this, [this] {
        auto settings = AppSettings::createSettings();
        settings.setValue("windows/settings", saveGeometry());
        settings.setValue("windows/settingsPage", navigation->currentRow());
    });
}
void SettingsDialog::updateExample() {
    const auto colors = ThemeManager::paletteForMode(theme->currentData().toString());
    if (auto *navDelegate = dynamic_cast<SettingsNavDelegate *>(navigation->itemDelegate())) {
        navDelegate->colors = colors;
        navDelegate->dark = QColor(colors.background).lightnessF() < 0.5;
        navigation->viewport()->update();
    }
    themeExample->setStyleSheet(QStringLiteral("background:%1; color:%2; border:1px solid %3; border-radius:8px; padding:12px;").arg(colors.secondaryBackground, colors.text, colors.border));
    if (auto *quit = findChild<QPushButton *>("exitApplication")) quit->setIcon(tintedIcon("shutdown", colors.text, devicePixelRatioF()));
    ThemeManager::applyNativeFrame(this, colors);
}
void SettingsDialog::preview() {
    previewTimer.stop(); updateExample(); emit appearancePreview(theme->currentData().toString(), width->value());
}
QVariantMap SettingsDialog::draft() const {
    return {{AppSettings::kCaptureHotkey, captureKey->keySequence().toString(QKeySequence::PortableText)},
        {"shortcuts/panel", panelKey->keySequence().toString(QKeySequence::PortableText)},
        {AppSettings::kApplicationsHotkey, applicationsKey->keySequence().toString(QKeySequence::PortableText)}, {"history/mode", mode->currentData()},
        {AppSettings::kSavePath, directory->text()}, {AppSettings::kSaveFormat, format->currentText()},
        {AppSettings::kCaptureDirectToHistory, direct->isChecked()}, {"capture/quickSelection", quick->isChecked()},
        {AppSettings::kHistoryMaxItems, limit->value()}, {"history/retentionDays", retention->currentData()},
        {AppSettings::kThemeMode, theme->currentData()}, {"sidebar/width", width->value()}, {"dock/side", dockSide->currentData()},
        {"dock/autoHide", autoHide->isChecked()}, {AppSettings::kDockStripWidth, stripWidth->value()},
        {AppSettings::kDockStripHeight, stripHeight->value()}, {AppSettings::kDockStripBorderRadius, stripRadius->value()},
        {AppSettings::kAutoDockDelayMs, autoHideDelay->value()}, {AppSettings::kDockStripAllowDrag, allowDrag->isChecked()}, {"autostart", autostart->isChecked()}};
}
void SettingsDialog::load() {
    const auto settings = AppSettings::createSettings();
    captureKey->setKeySequence(QKeySequence(settings.value(AppSettings::kCaptureHotkey, AppSettings::kDefaultCaptureHotkey).toString()));
    panelKey->setKeySequence(QKeySequence(settings.value("shortcuts/panel", "Ctrl+Shift+V").toString()));
    applicationsKey->setKeySequence(QKeySequence(settings.value(AppSettings::kApplicationsHotkey).toString()));
    mode->setCurrentIndex(qMax(0, mode->findData(settings.value("history/mode", "persistent"))));
    directory->setText(settings.value(AppSettings::kSavePath, AppSettings::defaultSavePath()).toString());
    format->setCurrentText(settings.value(AppSettings::kSaveFormat, "PNG").toString());
    direct->setChecked(settings.value(AppSettings::kCaptureDirectToHistory, false).toBool()); quick->setChecked(settings.value("capture/quickSelection", false).toBool());
    limit->setValue(settings.value(AppSettings::kHistoryMaxItems, 30).toInt()); retention->setCurrentIndex(qMax(0, retention->findData(settings.value("history/retentionDays", 0))));
    theme->setCurrentIndex(qMax(0, theme->findData(ThemeManager::themeModeFromSettings()))); width->setValue(settings.value("sidebar/width", 336).toInt());
    dockSide->setCurrentIndex(qMax(0, dockSide->findData(settings.value("dock/side", "right")))); autoHide->setChecked(settings.value("dock/autoHide", true).toBool());
    stripWidth->setValue(settings.value(AppSettings::kDockStripWidth, 6).toInt()); stripHeight->setValue(settings.value(AppSettings::kDockStripHeight, 64).toInt());
    stripRadius->setValue(settings.value(AppSettings::kDockStripBorderRadius, 3).toInt()); autoHideDelay->setValue(settings.value(AppSettings::kAutoDockDelayMs, 650).toInt()); allowDrag->setChecked(settings.value(AppSettings::kDockStripAllowDrag, true).toBool());
#ifdef Q_OS_WIN
    QSettings boot(runRegistry, QSettings::NativeFormat); autostart->setChecked(boot.contains("Silo"));
#else
    autostart->setEnabled(false);
#endif
    baseline = draft();
}
bool SettingsDialog::hasDraft() const { return draft() != baseline; }
void SettingsDialog::updateDirty() { applyButton->setEnabled(hasDraft()); }
void SettingsDialog::setError(const QString &message) {
    error->setText(message);
    error->setVisible(!message.isEmpty());
}
void SettingsDialog::refreshImmediateState() {
    const bool paused = AppSettings::createSettings().value("history/paused", false).toBool();
    pauseState->setText(paused ? QStringLiteral("已暂停") : QStringLiteral("正在记录"));
    pauseButton->setText(paused ? QStringLiteral("继续记录") : QStringLiteral("暂停记录"));
    if (hotkeyStatus) {
        const auto status = hotkeyStatus();
        const bool enabled = status.startsWith(QStringLiteral("截图：")) || status.startsWith(QStringLiteral("当前生效"));
        hotkeySummary->setText(enabled ? QString() : status);
        hotkeySummary->setVisible(!enabled && !status.isEmpty());
    }
}
void SettingsDialog::showPage(int page) { navigation->setCurrentRow(qBound(0, page, 4)); }
void SettingsDialog::externalTheme(const QString &value) {
    baseline[AppSettings::kThemeMode] = value;
    theme->setCurrentIndex(qMax(0, theme->findData(value))); updateDirty();
}
bool SettingsDialog::apply() {
    if (!hasDraft()) return true;
    auto values = draft();
    const auto capture = captureKey->keySequence(); const auto panel = panelKey->keySequence(); const auto applications = applicationsKey->keySequence();
    if (capture.count() != 1) { setError(QStringLiteral("请设置一组区域截图快捷键。")); showPage(1); captureKey->setFocus(); return false; }
    if (panel.count() != 1) { setError(QStringLiteral("请设置一组打开历史记录的快捷键。")); showPage(0); panelKey->setFocus(); return false; }
    if (!applications.isEmpty() && applications.count() != 1) { setError(QStringLiteral("应用快捷键请只设置一组，也可以留空。")); showPage(0); applicationsKey->setFocus(); return false; }
    if (capture == panel || (!applications.isEmpty() && (applications == capture || applications == panel))) {
        setError(QStringLiteral("截图、历史和应用的快捷键不能相同。")); showPage(0);
        if (!applications.isEmpty() && (applications == capture || applications == panel)) applicationsKey->setFocus(); else panelKey->setFocus();
        return false;
    }
    const QString normalizedPath = AppSettings::normalizeSavePath(directory->text());
    if (!QDir(normalizedPath).exists() && !QDir().mkpath(normalizedPath)) { setError(QStringLiteral("无法使用这个文件夹，请选择其他保存位置。")); showPage(1); directory->setFocus(); return false; }
    const bool hotkeysChanged = values[AppSettings::kCaptureHotkey] != baseline[AppSettings::kCaptureHotkey]
        || values["shortcuts/panel"] != baseline["shortcuts/panel"]
        || values[AppSettings::kApplicationsHotkey] != baseline[AppSettings::kApplicationsHotkey];
    bool extendedHotkeys = false, legacyHotkeys = false;
    if (hotkeysChanged && (applyAllHotkeys || applyHotkeys)) {
        QString failure;
        if (applyAllHotkeys) {
            failure = applyAllHotkeys(values[AppSettings::kCaptureHotkey].toString(), values["shortcuts/panel"].toString(), values[AppSettings::kApplicationsHotkey].toString());
            extendedHotkeys = failure.isEmpty();
        } else if (values[AppSettings::kApplicationsHotkey] != baseline[AppSettings::kApplicationsHotkey]) {
            failure = QStringLiteral("暂时无法更改应用快捷键，请重新打开设置。");
        } else {
            failure = applyHotkeys(values[AppSettings::kCaptureHotkey].toString(), values["shortcuts/panel"].toString());
            legacyHotkeys = failure.isEmpty();
        }
        if (!failure.isEmpty()) { setError(failure); showPage(0); applicationsKey->setFocus(); return false; }
    }
    auto settings = AppSettings::createSettings();
    QVariantMap oldValues;
    for (auto it = values.cbegin(); it != values.cend(); ++it) { oldValues[it.key()] = settings.value(it.key()); if (it.key() != "autostart") settings.setValue(it.key(), it.value()); }
    settings.setValue(AppSettings::kSavePath, normalizedPath); settings.sync();
    if (settings.status() != QSettings::NoError) {
        for (auto it = oldValues.cbegin(); it != oldValues.cend(); ++it) { if (it.value().isValid()) settings.setValue(it.key(), it.value()); else settings.remove(it.key()); }
        settings.sync();
        if (extendedHotkeys && finishHotkeyUpdate) finishHotkeyUpdate(false);
        else if (extendedHotkeys) applyAllHotkeys(baseline[AppSettings::kCaptureHotkey].toString(), baseline["shortcuts/panel"].toString(), baseline[AppSettings::kApplicationsHotkey].toString());
        else if (legacyHotkeys) applyHotkeys(baseline[AppSettings::kCaptureHotkey].toString(), baseline["shortcuts/panel"].toString());
        setError(QStringLiteral("设置没有保存成功。修改的内容还在，请稍后重试。")); return false;
    }
    if (extendedHotkeys && finishHotkeyUpdate) finishHotkeyUpdate(true);
#ifdef Q_OS_WIN
    if (autostart->isChecked() != baseline["autostart"].toBool() && qEnvironmentVariableIsEmpty("SILO_DATA_DIR")) {
        QSettings boot(runRegistry, QSettings::NativeFormat);
        if (autostart->isChecked()) boot.setValue("Silo", '"' + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + '"'); else boot.remove("Silo");
        boot.sync();
        if (boot.status() != QSettings::NoError) { setError(QStringLiteral("无法更改开机启动设置，其他修改已保存。")); emit settingsUpdated(); return false; }
    }
#endif
    { QSignalBlocker blocker(directory); directory->setText(normalizedPath); }
    baseline = draft(); setError({}); applyButton->setEnabled(false); emit settingsUpdated(); return true;
}
void SettingsDialog::rollbackPreview() {
    previewTimer.stop();
    const auto settings = AppSettings::createSettings(); emit appearancePreview(ThemeManager::themeModeFromSettings(), settings.value("sidebar/width", 336).toInt());
}
void SettingsDialog::accept() { if (apply()) { rollbackPreview(); QDialog::accept(); } }
void SettingsDialog::reject() { rollbackPreview(); QDialog::reject(); }
void SettingsDialog::closeEvent(QCloseEvent *event) {
    auto settings = AppSettings::createSettings(); settings.setValue("windows/settings", saveGeometry()); settings.setValue("windows/settingsPage", navigation->currentRow()); rollbackPreview(); QDialog::closeEvent(event);
}
