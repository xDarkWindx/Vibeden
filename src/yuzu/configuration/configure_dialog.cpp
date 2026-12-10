// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <QAbstractButton>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "core/core.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/util/vk.h"
#include "ui_configure.h"
#include "yuzu/configuration/configure_applets.h"
#include "yuzu/configuration/configure_audio.h"
#include "yuzu/configuration/configure_cpu.h"
#include "yuzu/configuration/configure_debug_tab.h"
#include "yuzu/configuration/configure_dialog.h"
#include "yuzu/configuration/configure_filesystem.h"
#include "yuzu/configuration/configure_general.h"
#include "yuzu/configuration/configure_graphics.h"
#include "yuzu/configuration/configure_graphics_advanced.h"
#include "yuzu/configuration/configure_graphics_extensions.h"
#include "yuzu/configuration/configure_hotkeys.h"
#include "yuzu/configuration/configure_input.h"
#include "yuzu/configuration/configure_input_player.h"
#include "yuzu/configuration/configure_network.h"
#include "yuzu/configuration/configure_profile_manager.h"
#include "yuzu/configuration/configure_system.h"
#include "yuzu/configuration/configure_ui.h"
#include "yuzu/configuration/configure_web.h"
#include "yuzu/hotkeys.h"
#include "yuzu/util/scroll_page.h"

ConfigureDialog::ConfigureDialog(QWidget* parent, HotkeyRegistry& registry_,
                                 InputCommon::InputSubsystem* input_subsystem,
                                 std::vector<VkDeviceInfo::Record>& vk_device_records,
                                 Core::System& system_,
                                 DesktopTheme::AppearancePicker::Context theme,
                                 bool enable_web_config)
    : QDialog(parent), ui{std::make_unique<Ui::ConfigureDialog>()}, registry(registry_),
      system{system_},
      builder{std::make_unique<ConfigurationShared::Builder>(this, !system_.IsPoweredOn())},
      applets_tab{std::make_unique<ConfigureApplets>(system_, nullptr, *builder, this)},
      audio_tab{std::make_unique<ConfigureAudio>(system_, nullptr, *builder, this)},
      cpu_tab{std::make_unique<ConfigureCpu>(system_, nullptr, *builder, this)},
      debug_tab_tab{std::make_unique<ConfigureDebugTab>(system_, this)},
      filesystem_tab{std::make_unique<ConfigureFilesystem>(this)},
      general_tab{std::make_unique<ConfigureGeneral>(system_, nullptr, *builder, this)},
      graphics_advanced_tab{
          std::make_unique<ConfigureGraphicsAdvanced>(system_, nullptr, *builder, this)},
      graphics_extensions_tab{
          std::make_unique<ConfigureGraphicsExtensions>(system_, nullptr, *builder, this)},
      ui_tab{std::make_unique<ConfigureUi>(system_, std::move(theme), this)},
      graphics_tab{std::make_unique<ConfigureGraphics>(
          system_, vk_device_records, [&]() { graphics_advanced_tab->ExposeComputeOption(); },
          [this](Settings::AspectRatio ratio, Settings::ResolutionSetup setup) {
              ui_tab->UpdateScreenshotInfo(ratio, setup);
          },
          nullptr, *builder, this)},
      hotkeys_tab{std::make_unique<ConfigureHotkeys>(system_.HIDCore(), this)},
      input_tab{std::make_unique<ConfigureInput>(system_, this)},
      network_tab{std::make_unique<ConfigureNetwork>(system_, this)},
      profile_tab{std::make_unique<ConfigureProfileManager>(system_, this)},
      system_tab{std::make_unique<ConfigureSystem>(system_, nullptr, *builder, this)},
      web_tab{std::make_unique<ConfigureWeb>(this)} {
    Settings::SetConfiguringGlobal(true);

    ui->setupUi(this);

    ui->tabWidget->addTab(Util::ScrollPage(applets_tab.get()), tr("Applets"));
    ui->tabWidget->addTab(Util::ScrollPage(audio_tab.get()), tr("Audio"));
    ui->tabWidget->addTab(Util::ScrollPage(cpu_tab.get()), tr("CPU"));
    ui->tabWidget->addTab(Util::ScrollPage(debug_tab_tab.get()), tr("Debug"));
    ui->tabWidget->addTab(Util::ScrollPage(filesystem_tab.get()), tr("Filesystem"));
    ui->tabWidget->addTab(Util::ScrollPage(general_tab.get()), tr("General"));
    ui->tabWidget->addTab(Util::ScrollPage(graphics_tab.get()), tr("Graphics"));
    ui->tabWidget->addTab(Util::ScrollPage(graphics_advanced_tab.get()), tr("GraphicsAdvanced"));
    ui->tabWidget->addTab(Util::ScrollPage(graphics_extensions_tab.get()), tr("GraphicsExtra"));
    ui->tabWidget->addTab(Util::ScrollPage(hotkeys_tab.get()), tr("Hotkeys"));
    ui->tabWidget->addTab(Util::ScrollPage(input_tab.get()), tr("Controls"));
    ui->tabWidget->addTab(Util::ScrollPage(profile_tab.get()), tr("Profiles"));
    ui->tabWidget->addTab(Util::ScrollPage(network_tab.get()), tr("Network"));
    ui->tabWidget->addTab(Util::ScrollPage(system_tab.get()), tr("System"));
    ui->tabWidget->addTab(Util::ScrollPage(ui_tab.get()), tr("Game List"));
    ui->tabWidget->addTab(Util::ScrollPage(web_tab.get()), tr("Web"));

    web_tab->SetWebServiceConfigEnabled(enable_web_config);
    hotkeys_tab->Populate(registry);

    input_tab->Initialize(input_subsystem);

    general_tab->SetResetCallback([&] { this->close(); });

    SetConfiguration();
    PopulateSelectionList();

    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [this](int index) {
        if (index != -1) {
            debug_tab_tab->SetCurrentIndex(0);
        }
    });
    connect(ui_tab.get(), &ConfigureUi::LanguageChanged, this, &ConfigureDialog::OnLanguageChanged);
    connect(general_tab.get(), &ConfigureGeneral::ExternalContentDirsChanged, this,
            &ConfigureDialog::ExternalContentDirsChanged);
    connect(ui->selectorList, &QListWidget::itemSelectionChanged, this,
            &ConfigureDialog::UpdateVisibleTabs);

    if (system.IsPoweredOn()) {
        QPushButton* apply_button = ui->buttonBox->addButton(QDialogButtonBox::Apply);
        connect(apply_button, &QAbstractButton::clicked, this,
                &ConfigureDialog::HandleApplyButtonClicked);
    }

    // Select the first group before sizing. All pages live inside QScrollArea wrappers whose
    // default sizeHint is compact (~256x192), so calling adjustSize() shrinks the dialog far below
    // its designed size; start from a comfortable default and let ClampToScreen cap smaller screens.
    ui->selectorList->setCurrentRow(0);
    resize(size().expandedTo(QSize(960, 700)));
    Util::ClampToScreen(this, parentWidget());

    // Selects the leftmost button on the bottom bar (Cancel as of writing)
    ui->buttonBox->setFocus();
}

ConfigureDialog::~ConfigureDialog() = default;

void ConfigureDialog::SetConfiguration() {}

void ConfigureDialog::ApplyConfiguration() {
    general_tab->ApplyConfiguration();
    ui_tab->ApplyConfiguration();
    system_tab->ApplyConfiguration();
    profile_tab->ApplyConfiguration();
    filesystem_tab->ApplyConfiguration();
    input_tab->ApplyConfiguration();
    hotkeys_tab->ApplyConfiguration(registry);
    cpu_tab->ApplyConfiguration();
    graphics_tab->ApplyConfiguration();
    graphics_advanced_tab->ApplyConfiguration();
    graphics_extensions_tab->ApplyConfiguration();
    audio_tab->ApplyConfiguration();
    debug_tab_tab->ApplyConfiguration();
    web_tab->ApplyConfiguration();
    network_tab->ApplyConfiguration();
    applets_tab->ApplyConfiguration();
    system.ApplySettings();
    Settings::LogSettings();
}

void ConfigureDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QDialog::changeEvent(event);
}

void ConfigureDialog::RetranslateUI() {
    const int old_row = ui->selectorList->currentRow();
    const int old_index = ui->tabWidget->currentIndex();

    ui->retranslateUi(this);

    PopulateSelectionList();
    ui->selectorList->setCurrentRow(old_row);

    UpdateVisibleTabs();
    ui->tabWidget->setCurrentIndex(old_index);
}

void ConfigureDialog::HandleApplyButtonClicked() {
    UISettings::values.configuration_applied = true;
    ApplyConfiguration();
}

Q_DECLARE_METATYPE(QList<QWidget*>);

void ConfigureDialog::PopulateSelectionList() {
    const std::array<std::pair<QString, QList<QWidget*>>, 6> items{
        {{tr("General"),
          {general_tab.get(), hotkeys_tab.get(), ui_tab.get(), web_tab.get(), debug_tab_tab.get()}},
         {tr("System"),
          {system_tab.get(), profile_tab.get(), network_tab.get(), filesystem_tab.get(),
           applets_tab.get()}},
         {tr("CPU"), {cpu_tab.get()}},
         {tr("Graphics"),
          {graphics_tab.get(), graphics_advanced_tab.get(), graphics_extensions_tab.get()}},
         {tr("Audio"), {audio_tab.get()}},
         {tr("Controls"), input_tab->GetSubTabs()}},
    };

    [[maybe_unused]] const QSignalBlocker blocker(ui->selectorList);

    ui->selectorList->clear();
    for (const auto& entry : items) {
        auto* const item = new QListWidgetItem(entry.first);
        item->setData(Qt::UserRole, QVariant::fromValue(entry.second));

        ui->selectorList->addItem(item);
    }
    ApplyCategoryLooks();
}

namespace {

// Whether a settings page shows `query` in a caption the player reads (labels, buttons, groups).
bool PageMatches(const QWidget* page, const QString& query) {
    const auto has = [&](const QString& text) { return text.contains(query, Qt::CaseInsensitive); };
    for (const auto* label : page->findChildren<QLabel*>()) {
        if (has(label->text())) {
            return true;
        }
    }
    for (const auto* button : page->findChildren<QAbstractButton*>()) {
        if (has(button->text())) {
            return true;
        }
    }
    for (const auto* group : page->findChildren<QGroupBox*>()) {
        if (has(group->title())) {
            return true;
        }
    }
    return has(page->accessibleName());
}

} // namespace

void ConfigureDialog::ApplyThemeLook(const DesktopTheme::SettingsLook& look) {
    theme_look = look;
    setProperty("themeSettings", true);

    // The same widgets in a new arrangement: the old layouts go (their widgets stay children of the
    // dialog), so Apply, Cancel and every page keep their connections.
    delete layout();
    auto* shell = new QHBoxLayout(this);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);

    auto* sidebar = new QWidget(this);
    sidebar->setObjectName(QStringLiteral("settingsSidebar"));
    sidebar->setAttribute(Qt::WA_StyledBackground);
    if (look.sidebar_width > 0) {
        sidebar->setFixedWidth(look.sidebar_width);
    }
    auto* side = new QVBoxLayout(sidebar);
    side->setContentsMargins(14, 18, 14, 18);
    side->setSpacing(8);
    if (look.back) {
        auto* back = new QToolButton(sidebar);
        back->setObjectName(QStringLiteral("settingsBack"));
        back->setText(look.back_label);
        back->setIcon(look.back_icon);
        back->setToolButtonStyle(look.back_label.isEmpty() ? Qt::ToolButtonIconOnly
                                 : look.back_icon.isNull() ? Qt::ToolButtonTextOnly
                                                           : Qt::ToolButtonTextBesideIcon);
        back->setToolTip(tr("Apply the changes and close"));
        back->setCursor(Qt::PointingHandCursor);
        connect(back, &QAbstractButton::clicked, this, &QDialog::accept);
        side->addWidget(back, 0, Qt::AlignLeft);
    }
    if (!look.title.isEmpty()) {
        auto* title = new QLabel(look.title, sidebar);
        title->setObjectName(QStringLiteral("settingsTitle"));
        side->addWidget(title);
    }
    if (look.search) {
        theme_search = new QLineEdit(sidebar);
        theme_search->setObjectName(QStringLiteral("settingsSearch"));
        theme_search->setClearButtonEnabled(true);
        theme_search->setPlaceholderText(look.search_placeholder.isEmpty() ? tr("Search settings")
                                                                           : look.search_placeholder);
        if (!look.search_icon.isNull()) {
            theme_search->addAction(look.search_icon, QLineEdit::LeadingPosition);
        }
        connect(theme_search, &QLineEdit::textChanged, this, &ConfigureDialog::ApplySearch);
        side->addWidget(theme_search);
    }
    ui->selectorList->setFrameShape(QFrame::NoFrame);
    ui->selectorList->setMaximumWidth(QWIDGETSIZE_MAX);
    side->addWidget(ui->selectorList, 1);
    ui->label->setWordWrap(true);
    side->addWidget(ui->label);
    shell->addWidget(sidebar);

    auto* main = new QWidget(this);
    main->setObjectName(QStringLiteral("settingsMain"));
    main->setAttribute(Qt::WA_StyledBackground);
    auto* column = new QVBoxLayout(main);
    column->setContentsMargins(40, 22, 40, 20);
    column->setSpacing(14);
    theme_heading = new QLabel(main);
    theme_heading->setObjectName(QStringLiteral("settingsHeading"));
    theme_subtitle = new QLabel(main);
    theme_subtitle->setObjectName(QStringLiteral("settingsSubtitle"));
    theme_subtitle->setWordWrap(true);
    auto* heading = new QVBoxLayout;
    heading->setSpacing(4);
    heading->addWidget(theme_heading);
    heading->addWidget(theme_subtitle);
    column->addLayout(heading);
    column->addWidget(ui->tabWidget, 1);
    column->addWidget(ui->buttonBox);
    shell->addWidget(main, 1);

    connect(ui->selectorList, &QListWidget::currentRowChanged, this,
            &ConfigureDialog::UpdateThemeHeading);
    ApplyCategoryLooks();
    UpdateThemeHeading();

    if (look.cover && parentWidget() != nullptr) {
        // Over the whole main window, as a page of it: no frame, the window's own place and size.
        setWindowFlag(Qt::FramelessWindowHint, true);
        setGeometry(parentWidget()->window()->geometry());
    } else if (look.sidebar_width > 0) {
        resize(size().expandedTo(QSize(look.sidebar_width + 900, 720)));
        Util::ClampToScreen(this, parentWidget());
    }
    LOG_INFO(Frontend, "Settings window: theme look (cover {}, search {})", look.cover, look.search);
}

void ConfigureDialog::ApplyCategoryLooks() {
    if (!theme_look) {
        return;
    }
    // PopulateSelectionList builds the categories in SettingsCategoryIds order.
    for (int row = 0; row < ui->selectorList->count(); ++row) {
        if (row >= static_cast<int>(theme_look->categories.size())) {
            break;
        }
        const auto& category = theme_look->categories[static_cast<std::size_t>(row)];
        auto* item = ui->selectorList->item(row);
        if (!category.label.isEmpty()) {
            item->setText(category.label);
        }
        item->setIcon(category.icon);
    }
}

void ConfigureDialog::UpdateThemeHeading() {
    if (!theme_look || theme_heading == nullptr) {
        return;
    }
    const int row = ui->selectorList->currentRow();
    const auto* item = ui->selectorList->item(row);
    theme_heading->setText(item != nullptr ? item->text() : QString{});
    const bool known = row >= 0 && row < static_cast<int>(theme_look->categories.size());
    const QString subtitle =
        known ? theme_look->categories[static_cast<std::size_t>(row)].subtitle : QString{};
    theme_subtitle->setText(subtitle);
    theme_subtitle->setVisible(!subtitle.isEmpty());
}

void ConfigureDialog::ApplySearch() {
    if (theme_search == nullptr) {
        return;
    }
    const QString query = theme_search->text().trimmed();
    // Categories without a matching page hide; inside the open one, so do the pages.
    int first_shown = -1;
    for (int row = 0; row < ui->selectorList->count(); ++row) {
        auto* item = ui->selectorList->item(row);
        const auto pages = qvariant_cast<QList<QWidget*>>(item->data(Qt::UserRole));
        const bool match = query.isEmpty() || item->text().contains(query, Qt::CaseInsensitive) ||
                           std::ranges::any_of(pages, [&](const QWidget* page) {
                               return PageMatches(page, query);
                           });
        item->setHidden(!match);
        if (match && first_shown == -1) {
            first_shown = row;
        }
    }
    auto* current = ui->selectorList->currentItem();
    if (first_shown != -1 && (current == nullptr || current->isHidden())) {
        ui->selectorList->setCurrentRow(first_shown);
    }
    for (int i = 0; i < ui->tabWidget->count(); ++i) {
        ui->tabWidget->setTabVisible(i, query.isEmpty() || PageMatches(ui->tabWidget->widget(i), query));
    }
}

void ConfigureDialog::OnLanguageChanged(const QString& locale) {
    emit LanguageChanged(locale);
    //  Reloading the game list is needed to force retranslation.
    UISettings::values.is_game_list_reload_pending = true;
    // first apply the configuration, and then restore the display
    ApplyConfiguration();
    RetranslateUI();
    SetConfiguration();
}

void ConfigureDialog::UpdateVisibleTabs() {
    const auto items = ui->selectorList->selectedItems();
    if (items.isEmpty()) {
        return;
    }

    [[maybe_unused]] const QSignalBlocker blocker(ui->tabWidget);

    ui->tabWidget->clear();

    const auto tabs = qvariant_cast<QList<QWidget*>>(items[0]->data(Qt::UserRole));

    for (auto* const tab : tabs) {
        LOG_DEBUG(Frontend, "{}", tab->accessibleName().toStdString());
        ui->tabWidget->addTab(Util::ScrollPage(tab), tab->accessibleName());
    }
    ApplySearch();
}
