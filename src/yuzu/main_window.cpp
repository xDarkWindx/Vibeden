// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Static Qt on macOS doesn't use Vulkan
// Other platforms do, and thus have conflicting VulkanMemoryAllocator symbols
#include "core/launch_params.h"
#if defined(QT_STATICPLUGIN) && !defined(__APPLE__)
#undef VMA_IMPLEMENTATION
#endif

#include <algorithm>
#include <boost/algorithm/string/split.hpp>
#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "frontend_common/settings_generator.h"
#include "render/performance_overlay.h"
#ifdef HAS_RESHADE
#include "configuration/configure_post_processing.h"
#include "video_core/post_processing/fx_preset.h"
#endif
#include "updater/update_dialog.h"

#include "common/fs/ryujinx_compat.h"
#include "main_window.h"
#include "network/network.h"
#include "qt_common/discord/discord.h"
#include "ui_main.h"

// Other Yuzu stuff //
#include "debugger/console.h"
#include "debugger/controller.h"

#include "about_dialog.h"
#include "data_dialog.h"
#include "deps_dialog.h"
#include "install_dialog.h"

#include "bootmanager.h"
#include "loading_screen.h"
#include "qt_common/util/vk.h"
#include "ryujinx_dialog.h"
#include "set_play_time_dialog.h"
#include "util/util.h"
#include "yuzu/game/game_list.h"
#include "yuzu/theme/catalog.h"
#include "yuzu/theme/commands.h"
#include "yuzu/theme/controller_router.h"
#include "yuzu/theme/frame_edges.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/path_util.h"
#include "yuzu/theme/status_bar_gate.h"
#include "yuzu/theme/search_keyboard.h"
#include "yuzu/theme/setting_registry.h"
#include "yuzu/theme/status.h"
#include "yuzu/theme/status_chips.h"
#include "yuzu/theme/status_leaf.h"
#include "yuzu/theme/style_apply.h"
#include "yuzu/game/metadata_dialog.h"
#include "yuzu/theme/theme_host.h"

#include "applets/qt_amiibo_settings.h"
#include "applets/qt_controller.h"
#include "applets/qt_error.h"
#include "applets/qt_profile_select.h"
#include "applets/qt_software_keyboard.h"
#include "applets/qt_web_browser.h"

#include "configuration/configure_dialog.h"
#include "configuration/configure_input.h"
#include "configuration/configure_per_game.h"
#include "configuration/configure_tas.h"

#include "util/clickable_label.h"
#include "util/controller_navigation.h"
#include "util/overlay_dialog.h"

#include "multiplayer/state.h"

// Qt Stuff //
#define QT_NO_OPENGL

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
#include <QStyleHints>
#endif

#include <QActionGroup>
#include <QApplication>
#include <QTabWidget>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputDialog>
#include <QMimeData>
#include <QPalette>
#include <QProgressDialog>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTime>
#include <QtConcurrentRun>

// Qt Common //
#include "qt_common/config/shared_translation.h"
#include "qt_common/config/uisettings.h"

#include "qt_common/abstract/frontend.h"

#include "qt_common/qt_common.h"
#include "qt_common/qt_string_lookup.h"

#include "qt_common/util/content.h"
#include "qt_common/util/fs.h"
#include "qt_common/util/meta.h"
#include "qt_common/util/mod.h"
#include "qt_common/util/path.h"

#include "qt_common/render/emu_thread.h"

// These are wrappers to avoid the calls to CreateDirectory and CreateFile because of the Windows
// defines.
static FileSys::VirtualDir VfsFilesystemCreateDirectoryWrapper(const std::string& path,
                                                               FileSys::OpenMode mode) {
    return QtCommon::vfs->CreateDirectory(path, mode);
}

static FileSys::VirtualFile VfsDirectoryCreateFileWrapper(const FileSys::VirtualDir& dir,
                                                          const std::string& path) {
    return dir->CreateFile(path);
}

// Frontend //
#include "frontend_common/play_time_manager.h"

#ifdef ENABLE_UPDATE_CHECKER
#include "frontend_common/update_checker.h"
#endif

// Common //
#include "common/fs/fs.h"
#include "common/logging.h"
#include "common/memory_detect.h"
#include "common/scm_rev.h"
#include "core/frontend/framebuffer_layout.h"
#include "video_core/shader_build_stats.h"
#include "common/scope_exit.h"
#include "common/string_util.h"
#include "common/thread_budget.h"

#ifdef ARCHITECTURE_x86_64
#include "common/cpu_features.h"
#endif

// Core //
#include "core/frontend/applets/general.h"
#include "core/frontend/applets/mii_edit.h"
#include "core/frontend/applets/software_keyboard.h"

#include "core/hle/kernel/k_process.h"
#include "core/hle/service/acc/profile_manager.h"
#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/am/frontend/applet_web_browser_types.h"

#include "core/file_sys/card_image.h"
#include "core/file_sys/common_funcs.h"
#include "core/file_sys/romfs.h"
#include "core/file_sys/savedata_factory.h"

#include "core/tools/renderdoc.h"

#include "core/perf_stats.h"

#include "core/crypto/key_manager.h"

// Input //
#include "hid_core/frontend/emulated_controller.h"
#include "hid_core/hid_core.h"
#include "input_common/drivers/virtual_amiibo.h"

// Video Core //
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"
#include "video_core/shader_notify.h"

#include <SDL3/SDL.h>

#include <boost/container/flat_set.hpp>

// Platform stuff //
#include <boost/container/flat_set.hpp>

#ifdef __APPLE__
#include <unistd.h> // for chdir
#endif

#ifdef __unix__

#include <csignal>
#include <QSocketNotifier>
#include <sys/socket.h>
#include "qt_common/gui_settings.h"

#endif

#include "qt_common/gamemode.h"

#ifdef _WIN32
#include "common/windows/timer_resolution.h"
#include "core/core_timing.h"

#include <QPlatformSurfaceEvent>
#include <QSettings>
#include <dwmapi.h>
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "Dwmapi.lib")
#endif

static inline void ApplyWindowsTitleBarDarkMode(HWND hwnd, bool enabled) {
    if (!hwnd)
        return;
    BOOL val = enabled ? TRUE : FALSE;
    // 20 = Win11/21H2+
    if (SUCCEEDED(DwmSetWindowAttribute(hwnd, 20, &val, sizeof(val))))
        return;
    // 19 = pre-21H2
    DwmSetWindowAttribute(hwnd, 19, &val, sizeof(val));
}

static inline void ApplyDarkToTopLevel(QWidget* w, bool on) {
    if (!w || !w->isWindow())
        return;
    ApplyWindowsTitleBarDarkMode(reinterpret_cast<HWND>(w->winId()), on);
}

namespace {
struct TitlebarFilter final : QObject {
    bool dark;
    explicit TitlebarFilter(bool is_dark) : QObject(qApp), dark(is_dark) {}

    void setDark(bool is_dark) {
        dark = is_dark;
    }

    void onFocusChanged(QWidget*, QWidget* now) {
        if (now)
            ApplyDarkToTopLevel(now->window(), dark);
    }

    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (auto* w = qobject_cast<QWidget*>(obj)) {
            switch (ev->type()) {
            case QEvent::WinIdChange:
            case QEvent::Show:
            case QEvent::ShowToParent:
            case QEvent::WindowStateChange:
            case QEvent::ZOrderChange:
                ApplyDarkToTopLevel(w, dark);
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(obj, ev);
    }
};

static TitlebarFilter* g_filter = nullptr;
static QMetaObject::Connection g_focusConn;

} // namespace

static void ApplyGlobalDarkTitlebar(bool is_dark) {
    if (!g_filter) {
        g_filter = new TitlebarFilter(is_dark);
        qApp->installEventFilter(g_filter);
        g_focusConn = QObject::connect(qApp, &QApplication::focusChanged, g_filter,
                                       &TitlebarFilter::onFocusChanged);
    } else {
        g_filter->setDark(is_dark);
    }
    for (QWidget* w : QApplication::topLevelWidgets())
        ApplyDarkToTopLevel(w, is_dark);
}

static void RemoveTitlebarFilter() {
    if (!g_filter)
        return;
    qApp->removeEventFilter(g_filter);
    QObject::disconnect(g_focusConn);
    g_filter->deleteLater();
    g_filter = nullptr;
}

#endif

#ifdef YUZU_CRASH_DUMPS
#include "yuzu/breakpad.h"
#endif

using namespace Common::Literals;

#include "qt_common/discord/discord.h"

#ifdef USE_DISCORD_PRESENCE
#include "qt_common/discord/discord_impl.h"
#endif

#ifdef QT_STATICPLUGIN
#include <QtPlugin>

#if defined(_WIN32)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin);
#elif defined(__APPLE__)
Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin)
#endif

#endif

#ifdef _WIN32
#include <windows.h>
extern "C" {
// tells Nvidia and AMD drivers to use the dedicated GPU by default on laptops with switchable
// graphics
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

constexpr int default_mouse_hide_timeout = 2500;
constexpr int default_input_update_timeout = 1;

constexpr size_t CopyBufferSize = 1_MiB;

/**
 * "Callouts" are one-time instructional messages shown to the user. In the config settings, there
 * is a bitfield "callout_flags" options, used to track if a message has already been shown to the
 * user. This is 32-bits - if we have more than 32 callouts, we should retire and recycle old ones.
 */
enum class CalloutFlag : uint32_t {
    DRDDeprecation = 0x2,
};

const int MainWindow::max_recent_files_item;

namespace {

} // namespace

MainWindow::MainWindow(bool has_broken_vulkan)
    : ui{std::make_unique<Ui::MainWindow>()},
      input_subsystem{std::make_shared<InputCommon::InputSubsystem>()}, user_data_migrator{this} {
    QtCommon::Init(this);

    Common::FS::CreateEdenPaths();
    this->config = std::make_unique<QtConfig>();

    Common::Log::Filter filter;
    filter.ParseFilterString(Settings::values.log_filter.GetValue());
    Common::Log::SetGlobalFilter(filter);

    if (user_data_migrator.migrated) {
        // Sort-of hack whereby we only move the old dir if it's a subfolder of the user dir

        using namespace Common::FS;

        static constexpr const std::array<const EdenPath, 4> paths = {
            EdenPath::NANDDir, EdenPath::SDMCDir, EdenPath::DumpDir, EdenPath::LoadDir};

        for (const EdenPath& path : paths) {
            std::string str_path = Common::FS::GetEdenPathString(path);
            if (str_path.starts_with(user_data_migrator.selected_emu.get_user_dir())) {
                boost::replace_all(
                    str_path, user_data_migrator.selected_emu.lower_name().toStdString(), "eden");
                Common::FS::SetEdenPath(path, str_path);
            }
        }
    }

#ifdef __unix__
    SetupSigInterrupts();
#endif

    SetGamemodeEnabled(UISettings::values.enable_gamemode.GetValue());

    UISettings::RestoreWindowState(config);

    LoadTranslation();
    FrontendCommon::GenerateSettings();

    setAcceptDrops(true);
    ui->setupUi(this);
    statusBar()->hide();

    // fallback can only be set once, colorful theme icons are okay on both light/dark
    QIcon::setFallbackThemeName(QStringLiteral("colorful"));
    QIcon::setFallbackSearchPaths(QStringList(QStringLiteral(":/icons")));
    // Until the theme applies its own (and if it never does), the default embedded set.
    DesktopTheme::StyleApplier::ApplyIconSet(DesktopTheme::DefaultIconSet);

    SetDiscordEnabled(UISettings::values.enable_discord_presence.GetValue());
    discord_rpc->Update();

    play_time_manager = std::make_unique<PlayTime::PlayTimeManager>();

    InitializeWidgets();
    InitializeDebugWidgets();
    InitializeRecentFileMenuActions();
    InitializeHotkeys();

    SetDefaultUIGeometry();
    // Before RestoreUIState: it hands the gate the player's status bar choice.
    status_bar_gate = std::make_unique<DesktopTheme::StatusBarGate>(
        ui->action_Show_Status_Bar, statusBar(), [this] { return !game_fullscreen; });
    RestoreUIState();

    ConnectMenuEvents();
    ConnectWidgetEvents();

    QtCommon::SetupHID();
    controller_dialog->refreshConfiguration();

    UpdateWindowTitle();

    show();

#ifdef ENABLE_UPDATE_CHECKER
    if (UISettings::values.check_for_updates) {
        update_future = QtConcurrent::run(
            []() -> std::optional<Common::Net::Release> { return UpdateChecker::GetUpdate(); });
        update_watcher.connect(&update_watcher, &QFutureWatcher<QString>::finished, this,
                               &MainWindow::OnEmulatorUpdateAvailable);
        update_watcher.setFuture(update_future);
    }
#endif

    // Setup content providers.
    QtCommon::SetupContentProviders();

    // Gen keys if necessary
    OnCheckFirmwareDecryption();

#ifdef __unix__
    OnCheckGraphicsBackend();
#endif

    // Check for orphaned profiles and reset profile data if necessary
    QtCommon::Content::FixProfiles();

    if (Settings::values.use_dev_keys.GetValue()) {
        Core::Crypto::KeyManager::Instance().ReloadKeys();
    }
    game_list->PopulateAsync(UISettings::values.game_dirs);

    // The saved list mode picks the initial view (and the variant of a theme without one).
    SetGameListMode(UISettings::values.game_list_mode.GetValue());

    InitializeTheme();

    // make sure menubar has the arrow cursor instead of inheriting from this
    ui->menubar->setCursor(QCursor());
    statusBar()->setCursor(QCursor());

    mouse_hide_timer.setInterval(default_mouse_hide_timeout);
    connect(&mouse_hide_timer, &QTimer::timeout, this, &MainWindow::HideMouseCursor);
    connect(ui->menubar, &QMenuBar::hovered, this, &MainWindow::ShowMouseCursor);

    update_input_timer.setInterval(default_input_update_timeout);
    connect(&update_input_timer, &QTimer::timeout, this, &MainWindow::UpdateInputDrivers);
    update_input_timer.start();

    if (has_broken_vulkan) {
        UISettings::values.has_broken_vulkan = true;

        QMessageBox::warning(this, tr("Broken Vulkan Installation Detected"),
                             tr("Vulkan initialization failed during boot."));
#ifdef HAS_OPENGL
        Settings::values.renderer_backend = Settings::RendererBackend::OpenGL_GLSL;
#else
        Settings::values.renderer_backend = Settings::RendererBackend::Null;
#endif

        UpdateAPIText();
        renderer_status_button->setDisabled(true);
        renderer_status_button->setChecked(false);
    } else {
        VkDeviceInfo::PopulateRecords(vk_device_records, this->window()->windowHandle());
    }
    UpdateVSyncOptions(); // the device list is known now

#if !defined(_WIN32)
    SDL_InitSubSystem(SDL_INIT_VIDEO);

    // Set a screensaver inhibition reason string. Currently passed to DBus by SDL and visible to
    // the user through their desktop environment.
    //: TRANSLATORS: This string is shown to the user to explain why yuzu needs to prevent the
    //: computer from sleeping
    QByteArray wakelock_reason = tr("Running a game").toUtf8();
    SDL_SetHint(SDL_HINT_SCREENSAVER_INHIBIT_ACTIVITY_NAME, wakelock_reason.data());

    // SDL disables the screen saver by default, and setting the hint
    // SDL_HINT_VIDEO_ALLOW_SCREENSAVER doesn't seem to work, so we just enable the screen saver
    // for now.
    SDL_EnableScreenSaver();
#endif

    SetupPrepareForSleep();

    // Some moron added a race condition to the status bar
    // so now we have to make this completely unnecessary call
    // to prevent the UI from blowing up.
    UpdateUITheme();

    if (QStringList args = QApplication::arguments(); args.size() >= 2) {
        QList<QByteArray> qba{};
        for (auto const& e : args)
            qba.push_back(e.toUtf8());
        std::vector<char*> args_cstr{};
        for (auto& e : qba)
            args_cstr.push_back(e.data());

        auto const lp = Core::ParseLaunchParams(*QtCommon::system, args_cstr.size(), args_cstr.data(), nullptr);

        // Override fullscreen setting if gamepath or argument is provided
        if (!lp.filepath.empty() || lp.fullscreen) {
            ui->action_Fullscreen->setChecked(lp.fullscreen);
        }

        if (!lp.filepath.empty()) {
            BootGame(QString::fromStdString(lp.filepath), ApplicationAppletParameters());
        } else if (lp.launch_setup) {
            LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Starter), std::nullopt);
        } else if (lp.launch_qlaunch) {
            LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::QLaunch), std::nullopt);
        } else if (lp.launch_hlaunch) {
            std::filesystem::path const sd_dir =
                Common::FS::GetEdenPathString(Common::FS::EdenPath::SDMCDir);
            auto const hbl_path = (sd_dir / "atmosphere" / "hbl.nsp").string();
            BootGame(
                QString::fromStdString(hbl_path),
                LibraryAppletParameters(0x010000000000100Dull, Service::AM::AppletId::QLaunch));
        }
    }
}

MainWindow::~MainWindow() {
    if (return_filter_alive) {
        return_filter_alive->store(false, std::memory_order_release);
    }
    ClearReturnToFrontendFilters();
    // will get automatically deleted otherwise
    if (render_window->parent() == nullptr) {
        delete render_window;
    }

#ifdef __unix__
    ::close(sig_interrupt_fds[0]);
    ::close(sig_interrupt_fds[1]);
#endif
}

void MainWindow::AmiiboSettingsShowDialog(const Core::Frontend::CabinetParameters& parameters,
                                          std::shared_ptr<Service::NFC::NfcDevice> nfp_device) {
    cabinet_applet =
        new QtAmiiboSettingsDialog(this, parameters, input_subsystem.get(), nfp_device);
    SCOPE_EXIT {
        cabinet_applet->deleteLater();
        cabinet_applet = nullptr;
    };

    cabinet_applet->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowStaysOnTopHint |
                                   Qt::WindowTitleHint | Qt::WindowSystemMenuHint);
    cabinet_applet->setWindowModality(Qt::WindowModal);

    if (cabinet_applet->exec() == QDialog::Rejected) {
        emit AmiiboSettingsFinished(false, {});
        return;
    }

    emit AmiiboSettingsFinished(true, cabinet_applet->GetName());
}

void MainWindow::AmiiboSettingsRequestExit() {
    if (cabinet_applet) {
        cabinet_applet->reject();
    }
}

void MainWindow::ControllerSelectorReconfigureControllers(
    const Core::Frontend::ControllerParameters& parameters) {
    controller_applet =
        new QtControllerSelectorDialog(this, parameters, input_subsystem.get(), *QtCommon::system);
    SCOPE_EXIT {
        controller_applet->deleteLater();
        controller_applet = nullptr;
    };

    controller_applet->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint |
                                      Qt::WindowStaysOnTopHint | Qt::WindowTitleHint |
                                      Qt::WindowSystemMenuHint);
    controller_applet->setWindowModality(Qt::WindowModal);
    bool is_success = controller_applet->exec() != QDialog::Rejected;

    // Don't forget to apply settings.
    QtCommon::system->HIDCore().DisableAllControllerConfiguration();
    QtCommon::system->ApplySettings();
    config->SaveAllValues();

    UpdateStatusButtons();

    emit ControllerSelectorReconfigureFinished(is_success);
}

void MainWindow::ControllerSelectorRequestExit() {
    if (controller_applet) {
        controller_applet->reject();
    }
}

void MainWindow::ProfileSelectorSelectProfile(
    const Core::Frontend::ProfileSelectParameters& parameters) {
    profile_select_applet = new QtProfileSelectionDialog(*QtCommon::system, this, parameters);
    SCOPE_EXIT {
        profile_select_applet->deleteLater();
        profile_select_applet = nullptr;
    };

    profile_select_applet->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint |
                                          Qt::WindowStaysOnTopHint | Qt::WindowTitleHint |
                                          Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
    profile_select_applet->setWindowModality(Qt::WindowModal);
    if (profile_select_applet->exec() == QDialog::Rejected) {
        emit ProfileSelectorFinishedSelection(std::nullopt);
        return;
    }

    const auto uuid = QtCommon::system->GetProfileManager().GetUser(
        static_cast<std::size_t>(profile_select_applet->GetIndex()));
    if (!uuid.has_value()) {
        emit ProfileSelectorFinishedSelection(std::nullopt);
        return;
    }

    emit ProfileSelectorFinishedSelection(uuid);
}

void MainWindow::ProfileSelectorRequestExit() {
    if (profile_select_applet) {
        profile_select_applet->reject();
    }
}

void MainWindow::SoftwareKeyboardInitialize(
    bool is_inline, Core::Frontend::KeyboardInitializeParameters initialize_parameters) {
    if (software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is already initialized!");
        return;
    }

    software_keyboard = new QtSoftwareKeyboardDialog(render_window, *QtCommon::system, is_inline,
                                                     std::move(initialize_parameters));

    if (is_inline) {
        connect(
            software_keyboard, &QtSoftwareKeyboardDialog::SubmitInlineText, this,
            [this](Service::AM::Frontend::SwkbdReplyType reply_type, std::u16string submitted_text,
                   s32 cursor_position) {
                emit SoftwareKeyboardSubmitInlineText(reply_type, submitted_text, cursor_position);
            },
            Qt::QueuedConnection);
    } else {
        connect(
            software_keyboard, &QtSoftwareKeyboardDialog::SubmitNormalText, this,
            [this](Service::AM::Frontend::SwkbdResult result, std::u16string submitted_text,
                   bool confirmed) {
                emit SoftwareKeyboardSubmitNormalText(result, submitted_text, confirmed);
            },
            Qt::QueuedConnection);
    }
}

void MainWindow::SoftwareKeyboardShowNormal() {
    if (!software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is not initialized!");
        return;
    }

    const auto& layout = render_window->GetFramebufferLayout();

    const auto x = layout.screen.left;
    const auto y = layout.screen.top;
    const auto w = layout.screen.GetWidth();
    const auto h = layout.screen.GetHeight();
    const auto scale_ratio = devicePixelRatioF();

    software_keyboard->ShowNormalKeyboard(render_window->mapToGlobal(QPoint(x, y) / scale_ratio),
                                          QSize(w, h) / scale_ratio);
}

void MainWindow::SoftwareKeyboardShowTextCheck(
    Service::AM::Frontend::SwkbdTextCheckResult text_check_result,
    std::u16string text_check_message) {
    if (!software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is not initialized!");
        return;
    }

    software_keyboard->ShowTextCheckDialog(text_check_result, text_check_message);
}

void MainWindow::SoftwareKeyboardShowInline(
    Core::Frontend::InlineAppearParameters appear_parameters) {
    if (!software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is not initialized!");
        return;
    }

    const auto& layout = render_window->GetFramebufferLayout();

    const auto x =
        static_cast<int>(layout.screen.left + (0.5f * layout.screen.GetWidth() *
                                               ((2.0f * appear_parameters.key_top_translate_x) +
                                                (1.0f - appear_parameters.key_top_scale_x))));
    const auto y =
        static_cast<int>(layout.screen.top + (layout.screen.GetHeight() *
                                              ((2.0f * appear_parameters.key_top_translate_y) +
                                               (1.0f - appear_parameters.key_top_scale_y))));
    const auto w = static_cast<int>(layout.screen.GetWidth() * appear_parameters.key_top_scale_x);
    const auto h = static_cast<int>(layout.screen.GetHeight() * appear_parameters.key_top_scale_y);
    const auto scale_ratio = devicePixelRatioF();

    software_keyboard->ShowInlineKeyboard(std::move(appear_parameters),
                                          render_window->mapToGlobal(QPoint(x, y) / scale_ratio),
                                          QSize(w, h) / scale_ratio);
}

void MainWindow::SoftwareKeyboardHideInline() {
    if (!software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is not initialized!");
        return;
    }

    software_keyboard->HideInlineKeyboard();
}

void MainWindow::SoftwareKeyboardInlineTextChanged(
    Core::Frontend::InlineTextParameters text_parameters) {
    if (!software_keyboard) {
        LOG_ERROR(Frontend, "The software keyboard is not initialized!");
        return;
    }

    software_keyboard->InlineTextChanged(std::move(text_parameters));
}

void MainWindow::SoftwareKeyboardExit() {
    if (!software_keyboard) {
        return;
    }

    software_keyboard->ExitKeyboard();

    software_keyboard = nullptr;
}

void MainWindow::WebBrowserOpenWebPage(const std::string& main_url,
                                       const std::string& additional_args, bool is_local) {
#ifdef YUZU_USE_QT_WEB_ENGINE

    // Raw input breaks with the web applet, Disable web applets if enabled
    if (Settings::values.disable_web_applet || Settings::values.enable_raw_input) {
        emit WebBrowserClosed(Service::AM::Frontend::WebExitReason::WindowClosed,
                              "http://localhost/");
        return;
    }

    web_applet = new QtNXWebEngineView(this, *QtCommon::system, input_subsystem.get());

    ui->action_Pause->setEnabled(false);
    ui->action_Restart->setEnabled(false);
    ui->action_Stop->setEnabled(false);

    {
        QProgressDialog loading_progress(this);
        loading_progress.setLabelText(tr("Loading Web Applet..."));
        loading_progress.setRange(0, 3);
        loading_progress.setValue(0);

        if (is_local && !Common::FS::Exists(main_url)) {
            loading_progress.show();

            auto future = QtConcurrent::run([this] { emit WebBrowserExtractOfflineRomFS(); });

            while (!future.isFinished()) {
                QCoreApplication::processEvents();

                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }

        loading_progress.setValue(1);

        if (is_local) {
            web_applet->LoadLocalWebPage(main_url, additional_args);
        } else {
            web_applet->LoadExternalWebPage(main_url, additional_args);
        }

        if (render_window->IsLoadingComplete()) {
            render_window->hide();
        }

        const auto& layout = render_window->GetFramebufferLayout();
        const auto scale_ratio = devicePixelRatioF();
        web_applet->resize(layout.screen.GetWidth() / scale_ratio,
                           layout.screen.GetHeight() / scale_ratio);
        const int menu_height = menuBar()->isVisible() ? menuBar()->height() : 0;
        web_applet->move(layout.screen.left / scale_ratio,
                         (layout.screen.top / scale_ratio) + menu_height);
        web_applet->setZoomFactor(static_cast<qreal>(layout.screen.GetWidth() / scale_ratio) /
                                  static_cast<qreal>(Layout::ScreenUndocked::Width));

        web_applet->setFocus();
        web_applet->show();

        loading_progress.setValue(2);

        QCoreApplication::processEvents();

        loading_progress.setValue(3);
    }

    bool exit_check = false;

    // TODO (Morph): Remove this
    QAction* exit_action = new QAction(tr("Disable Web Applet"), this);
    connect(exit_action, &QAction::triggered, this, [this] {
        const auto result = QMessageBox::warning(
            this, tr("Disable Web Applet"),
            tr("Disabling the web applet can lead to undefined behavior and should only be used "
               "with Super Mario 3D All-Stars. Are you sure you want to disable the web "
               "applet?\n(This can be re-enabled in the Debug settings.)"),
            QMessageBox::Yes | QMessageBox::No);
        if (result == QMessageBox::Yes) {
            Settings::values.disable_web_applet = true;
            web_applet->SetFinished(true);
        }
    });
    ui->menubar->addAction(exit_action);

    while (!web_applet->IsFinished()) {
        QCoreApplication::processEvents();

        if (!exit_check) {
            web_applet->page()->runJavaScript(
                QStringLiteral("end_applet;"), [&](const QVariant& variant) {
                    exit_check = false;
                    if (variant.toBool()) {
                        web_applet->SetFinished(true);
                        web_applet->SetExitReason(
                            Service::AM::Frontend::WebExitReason::EndButtonPressed);
                    }
                });

            exit_check = true;
        }

        if (web_applet->GetCurrentURL().contains(QStringLiteral("localhost"))) {
            if (!web_applet->IsFinished()) {
                web_applet->SetFinished(true);
                web_applet->SetExitReason(Service::AM::Frontend::WebExitReason::CallbackURL);
            }

            web_applet->SetLastURL(web_applet->GetCurrentURL().toStdString());
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    const auto exit_reason = web_applet->GetExitReason();
    const auto last_url = web_applet->GetLastURL();

    web_applet->hide();

    render_window->setFocus();

    if (render_window->IsLoadingComplete()) {
        render_window->show();
    }

    ui->action_Pause->setEnabled(true);
    ui->action_Restart->setEnabled(true);
    ui->action_Stop->setEnabled(true);

    ui->menubar->removeAction(exit_action);

    QCoreApplication::processEvents();

    emit WebBrowserClosed(exit_reason, last_url);

#else

    // Utilize the same fallback as the default web browser applet.
    emit WebBrowserClosed(Service::AM::Frontend::WebExitReason::WindowClosed, "http://localhost/");

#endif
}

void MainWindow::WebBrowserRequestExit() {
#ifdef YUZU_USE_QT_WEB_ENGINE
    if (web_applet) {
        web_applet->SetExitReason(Service::AM::Frontend::WebExitReason::ExitRequested);
        web_applet->SetFinished(true);
    }
#endif
}

QWidget* MainWindow::LibrarySurface() const {
    return theme_host != nullptr ? theme_host->HostWidget() : static_cast<QWidget*>(game_list);
}

void MainWindow::InitializeThemeSettings() {
    // The settings a theme can show (8.20 item 1): the same reads and write paths as the status bar
    // buttons, and the scope the option itself reports.
    theme_settings = new DesktopTheme::SettingRegistry(this);
    DesktopTheme::SettingEntry aa{.id = "video.antialiasing", .label = tr("Anti-aliasing")};
    for (const auto& [mode, text] : ConfigurationShared::anti_aliasing_texts_map) {
        aa.options.push_back({static_cast<int>(mode), tr(text.toUtf8().constData())});
    }
    aa.read = [] { return static_cast<int>(Settings::values.anti_aliasing.GetValue()); };
    aa.write = [this](int mode) { SetAntiAliasing(static_cast<Settings::AntiAliasing>(mode)); };
    aa.per_game = [] { return !Settings::values.anti_aliasing.UsingGlobal(); };
    theme_settings->Register(std::move(aa));
    DesktopTheme::SettingEntry volume{.id = "audio.volume", .label = tr("Volume"), .minimum = 0,
                                      .maximum = 200, .step = 1, .page_step = 5};
    volume.read = [] { return static_cast<int>(Settings::values.volume.GetValue()); };
    volume.write = [this](int percent) { SetVolume(percent); };
    volume.per_game = [] { return !Settings::values.volume.UsingGlobal(); };
    theme_settings->Register(std::move(volume));
    // The modes depend on the Vulkan devices, read later in the constructor: off until
    // UpdateVSyncOptions gives the list.
    DesktopTheme::SettingEntry vsync{.id = "video.vsync", .label = tr("VSync"), .available = false,
                                     .reason = tr("Reading the Vulkan devices")};
    vsync.value_text = [](int mode) {
        if (mode < 0 || mode > static_cast<int>(Settings::VSyncMode::FifoRelaxed)) {
            return QString{}; // not a mode at all: the registry shows the number
        }
        return VkDeviceInfo::TranslateVSyncMode(VSyncSettingToMode(static_cast<Settings::VSyncMode>(mode)),
                                                Settings::values.renderer_backend.GetValue());
    };
    vsync.read = [] { return static_cast<int>(Settings::values.vsync_mode.GetValue()); };
    vsync.write = [this](int mode) { SetVSyncMode(static_cast<Settings::VSyncMode>(mode)); };
    vsync.per_game = [] { return !Settings::values.vsync_mode.UsingGlobal(); };
    theme_settings->Register(std::move(vsync));
}

void MainWindow::UpdateVSyncOptions() {
    if (theme_settings == nullptr) {
        return;
    }
    const auto offer = VkDeviceInfo::OfferVSyncModes(Settings::values.renderer_backend.GetValue(),
                                                     Settings::values.vulkan_device.GetValue(),
                                                     vk_device_records);
    // The registry holds Settings::VSyncMode values, what read and write use (8.22, review [D] 2).
    std::vector<DesktopTheme::SettingOption> options;
    options.reserve(offer.modes.size());
    for (const auto& [present_mode, text] : offer.modes) {
        options.push_back({static_cast<int>(PresentModeToSetting(present_mode)), text});
    }
    theme_settings->SetOptions("video.vsync", std::move(options), offer.reason.isEmpty(), offer.reason);
    theme_settings->NotifyChanged("video.vsync");
}

void MainWindow::InitializeTheme() {
    // Window commands and the game list's own actions: one QAction per format command, bound once.
    theme_commands = new DesktopTheme::CommandRegistry(this);
    theme_commands->Bind("open-file", ui->action_Load_File);
    theme_commands->Bind("settings", ui->action_Configure);
    theme_commands->Bind("play", game_list->PlayAction());
    theme_commands->Bind("properties", game_list->PropertiesAction());
    theme_commands->Bind("add-directory", game_list->AddDirectoryAction());
    // Emulation commands: the window's own actions, so a theme button follows their enabled state.
    theme_commands->Bind("fullscreen", ui->action_Fullscreen);
    theme_commands->Bind("restart", ui->action_Restart);
    theme_commands->Bind("stop", ui->action_Stop);
    theme_commands->Bind("pause-toggle", ui->action_Pause);
    theme_commands->Bind("screenshot", ui->action_Capture_Screenshot);
    // The speed limit and the mute only have hotkeys and status bar buttons: one action each, running
    // the same code as the hotkey, checked while the limit is on and while the audio is muted.
    speed_toggle_action = new QAction(tr("Speed limit"), this);
    speed_toggle_action->setCheckable(true);
    speed_toggle_action->setChecked(Settings::values.use_speed_limit.GetValue());
    connect(speed_toggle_action, &QAction::triggered, this, [this] {
        Settings::ToggleStandardMode();
        SetFPSSuffix();
    });
    theme_commands->Bind("speed-toggle", speed_toggle_action);
    mute_toggle_action = new QAction(tr("Mute"), this);
    mute_toggle_action->setCheckable(true);
    mute_toggle_action->setChecked(Settings::values.audio_muted.GetValue());
    connect(mute_toggle_action, &QAction::triggered, this, &MainWindow::OnMute);
    theme_commands->Bind("mute-toggle", mute_toggle_action);
    toggle_menu_bar_action = new QAction(tr("Show Menu Bar"), this);
    toggle_menu_bar_action->setCheckable(true);
    toggle_menu_bar_action->setChecked(true);
    toggle_menu_bar_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
    toggle_menu_bar_action->setShortcutContext(Qt::WindowShortcut);
    addAction(toggle_menu_bar_action);
    connect(toggle_menu_bar_action, &QAction::triggered, this, [this](bool visible) {
        menuBar()->setVisible(visible);
    });
    theme_commands->Bind("toggle-menu-bar", toggle_menu_bar_action);
    // The library's commands (sort, platform, card size, the game's menu) are GameList's.
    theme_commands->Bind("game-menu", game_list->GameMenuAction());
    theme_commands->Bind("sort-default", game_list->SortAction(LibrarySort::Source));
    theme_commands->Bind("sort-title", game_list->SortAction(LibrarySort::Title));
    theme_commands->Bind("sort-playtime", game_list->SortAction(LibrarySort::PlayTime));
    theme_commands->Bind("platform-all", game_list->PlatformAction(LibraryPlatform::All));
    theme_commands->Bind("platform-switch2", game_list->PlatformAction(LibraryPlatform::Switch2));
    theme_commands->Bind("platform-switch1", game_list->PlatformAction(LibraryPlatform::Switch1));
    theme_commands->Bind("card-size-small", game_list->CardSizeAction(0));
    theme_commands->Bind("card-size-medium", game_list->CardSizeAction(1));
    theme_commands->Bind("card-size-large", game_list->CardSizeAction(2));
    // A frameless window's own buttons; maximize is checked while the window is maximized.
    const auto window_action = [this](const QString& text, auto slot) {
        auto* action = new QAction(text, this);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };
    theme_commands->Bind("window-minimize", window_action(tr("Minimize"), [this] { showMinimized(); }));
    window_maximize_action = window_action(tr("Maximize"), [this] {
        isMaximized() ? showNormal() : showMaximized();
    });
    window_maximize_action->setCheckable(true);
    theme_commands->Bind("window-maximize", window_maximize_action);
    theme_commands->Bind("window-close", window_action(tr("Close"), [this] { close(); }));
    // The window's own menus, for a theme that hides the menu bar and puts menu buttons in its top bar.
    const std::pair<const char*, QMenu*> menus[] = {
        {"menu-file", ui->menu_File},   {"menu-emulation", ui->menu_Emulation},
        {"menu-view", ui->menu_View},   {"menu-tools", ui->menu_Tools},
        {"menu-multiplayer", ui->menu_Multiplayer}, {"menu-help", ui->menu_Help},
    };
    for (const auto& [id, menu] : menus) {
        auto* action = new QAction(menu->title().remove(QLatin1Char('&')), this);
        action->setMenu(menu);
        connect(action, &QAction::triggered, this, [menu] {
            menu->popup(QCursor::pos());
        });
        theme_commands->Bind(id, action);
    }
    // Browser-style bare Alt tap toggles the menu bar when a theme hides it (or after Ctrl+M).
    struct AltMenuBarFilter final : QObject {
        QPointer<QWidget> window;
        std::function<bool()> can_toggle;
        std::function<void()> on_toggle;
        bool armed = false;

        AltMenuBarFilter(QWidget* window_, std::function<bool()> can_toggle_,
                         std::function<void()> on_toggle_, QObject* parent)
            : QObject(parent), window(window_), can_toggle(std::move(can_toggle_)),
              on_toggle(std::move(on_toggle_)) {}

        bool eventFilter(QObject* obj, QEvent* event) override {
            const auto* w = qobject_cast<QWidget*>(obj);
            if (w == nullptr) {
                return QObject::eventFilter(obj, event);
            }
            switch (event->type()) {
            case QEvent::KeyPress: {
                const auto* key = static_cast<QKeyEvent*>(event);
                if (key->key() == Qt::Key_Alt && !key->isAutoRepeat() &&
                    (key->modifiers() & ~Qt::AltModifier) == Qt::NoModifier) {
                    armed = w->window() == window && window->isActiveWindow() &&
                            QApplication::activePopupWidget() == nullptr && can_toggle();
                } else {
                    armed = false;
                }
                break;
            }
            case QEvent::KeyRelease: {
                const auto* key = static_cast<QKeyEvent*>(event);
                if (key->key() == Qt::Key_Alt && armed) {
                    armed = false;
                    if (w->window() == window && window->isActiveWindow() && can_toggle()) {
                        on_toggle();
                        return true;
                    }
                }
                break;
            }
            case QEvent::MouseButtonPress:
            case QEvent::WindowDeactivate:
                armed = false;
                break;
            default:
                break;
            }
            return QObject::eventFilter(obj, event);
        }
    };
    auto* alt_menu_filter = new AltMenuBarFilter(
        this,
        [this] {
            return !game_fullscreen && toggle_menu_bar_action != nullptr &&
                   ((theme_host != nullptr && !theme_host->NativeMenuBar()) ||
                    !menuBar()->isVisible());
        },
        [this] { toggle_menu_bar_action->trigger(); }, this);
    qApp->installEventFilter(alt_menu_filter);
    // Per-title art (cover, screenshot, logo) is read from <config>/media/<ID>/.
    game_list->SetMediaDirectory(Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "media");
    ApplyImageSourceOrder();
    // The search field shows the filter command's shortcut, which the hotkey settings may change.
    game_list->SetSearchShortcutAction(ui->action_Show_Filter_Bar);
    // The structural sheet goes under every theme; no style sheet per style is loaded.
    QFile structure_file(QStringLiteral(":/themes/structure.qss"));
    QString structure;
    if (structure_file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        structure = QString::fromUtf8(structure_file.readAll());
    } else {
        LOG_ERROR(Frontend, "The structural style sheet is missing from the resources");
    }
    qApp->setStyleSheet({});
    setStyleSheet({});
    style_applier = std::make_unique<DesktopTheme::StyleApplier>(
        [this](std::optional<bool> dark) {
#ifdef _WIN32
            // Without a package style the window follows the active colors (the system's).
            RemoveTitlebarFilter();
            ApplyGlobalDarkTitlebar(dark.value_or(style_applier->IsDark()));
#else
            Q_UNUSED(dark);
            Q_UNUSED(this);
#endif
        },
        nullptr, std::move(structure));
    InitializeThemeSettings();
    theme_host = new DesktopTheme::ThemeHost(*game_list, *ui->horizontalLayout, *theme_commands,
                                             style_applier.get(), theme_settings, this);
    // Applying a previewed choice saves both layers together.
    connect(theme_host, &DesktopTheme::ThemeHost::Committed, this,
            [this](const DesktopTheme::ThemeChoice& choice) {
                UISettings::values.appearance_choice = DesktopTheme::FormatChoice(choice);
                theme_recovery_note.clear();
            });
    // A new composition takes the running game (and the embedded overlay) before the old one goes.
    connect(
        theme_host, &DesktopTheme::ThemeHost::CompositionSwapped, this,
        [this] {
            PlaceGameSurface(theme_host->GameRunning());
            status_bar_gate->SetThemeAllows(theme_host->NativeStatusBar());
            const bool show_menu = theme_host->NativeMenuBar();
            menuBar()->setVisible(show_menu);
            ApplyThemeFrame();
            if (toggle_menu_bar_action != nullptr) {
                toggle_menu_bar_action->setChecked(show_menu);
            }
        },
        Qt::DirectConnection);
    connect(theme_host, &DesktopTheme::ThemeHost::VariantApplyFailed, this,
            [this](const DesktopTheme::ApplyProblem& problem) {
                QMessageBox::warning(
                    this, tr("Theme"),
                    tr("The theme \"%1\" could not be applied (%2): %3")
                        .arg(QString::fromStdString(problem.package),
                             QString::fromStdString(problem.json_path),
                             QString::fromStdString(problem.message)));
            });
    ValidateOverlayPlayerSettings();
    {
        // Panel states: what can be read is kept, the rest is logged and written back formatted.
        std::vector<std::string> problems;
        auto& setting = UISettings::values.theme_panel_states;
        auto states = DesktopTheme::ParsePanelStates(setting.GetValue(), problems);
        for (const auto& problem : problems) {
            LOG_WARNING(Frontend, "{}", problem);
        }
        if (!problems.empty()) {
            setting = DesktopTheme::FormatPanelStates(states);
        }
        theme_host->SetPanelStates(std::move(states));
    }
    connect(theme_host, &DesktopTheme::ThemeHost::PanelStatesChanged, this, [this] {
        UISettings::values.theme_panel_states =
            DesktopTheme::FormatPanelStates(theme_host->GetPanelStates());
    });
    ApplyTheme(true);
    // Without a game the status bar timer is off; the clock and the controller still change.
    connect(&theme_status_timer, &QTimer::timeout, this, [this] {
        if (!emulation_running) {
            PublishThemeStatus(nullptr, 0);
        }
    });
    theme_status_timer.start(500);

    // Controller buttons go to the widget that has the focus (a dialog, an open menu, the library).
    DesktopTheme::ControllerRouter::Env env;
    env.game_owns_input = [this] {
        return emulation_running &&
               frontend_return.State() != DesktopTheme::FrontendReturnState::InFrontendMenu;
    };
    env.fallback = [this]() -> QWidget* { return game_list->CurrentView(); };
    env.regions = [this] { return theme_host->FocusRegions(); };
    env.open_search = [this] {
        auto* search = game_list->SearchPart();
        if (search == nullptr) {
            return;
        }
        QPointer<QWidget> return_focus = QApplication::focusWidget();
        const bool opened_transient = game_list->ShowTransientSearch();
        auto* edit = search->findChild<QLineEdit*>();
        if (edit == nullptr) {
            if (opened_transient) {
                game_list->HideTransientSearch();
            }
            return;
        }
        auto* keyboard = new DesktopTheme::SearchKeyboard(
            edit, return_focus, [this] { return game_list->CurrentView(); },
            [this, opened_transient] {
                if (opened_transient) {
                    game_list->HideTransientSearch();
                }
            },
            this);
        keyboard->setAttribute(Qt::WA_DeleteOnClose);
        keyboard->open();
    };
    env.open_context_menu = [this] { game_list->OpenCurrentContextMenu(); };
    env.open_filter_menu = [this] { theme_host->ShowFilterMenu(); };
    env.open_main_menu = [this] { theme_host->ShowMainMenu(); };
    controller_router = new DesktopTheme::ControllerRouter(this, std::move(env), this);
    connect(game_list->Controller(), &ControllerNavigation::PadButtonChanged, controller_router,
            &DesktopTheme::ControllerRouter::Press);
    // Hint bars show what this router would do with the buttons, in every composition.
    theme_host->SetControllerRouter(controller_router);
}

// The saved list mode as the name ChoiceForMode takes (a variant of that name, when the package has it).
static const char* GameListModeName() {
    switch (UISettings::values.game_list_mode.GetValue()) {
    case Settings::GameListMode::GridView:
        return "grid";
    case Settings::GameListMode::CarouselView:
        return "carousel";
    case Settings::GameListMode::TreeView:
        break;
    }
    return "tree";
}

DesktopTheme::ThemeChoice MainWindow::ReadThemeChoice(bool allow_layer_recovery) const {
    if (!allow_layer_recovery) {
        return theme_host->Current();
    }
    DesktopTheme::ThemeChoice choice;
    // Once: the old Qt style key leaves the ini on the next save (QtConfig::SaveUIValues), so its
    // colors are folded into the choice here or the drop is logged (DesktopTheme::MigrateAppearance).
    if (auto& legacy = UISettings::values.legacy_theme; !legacy.empty()) {
        const auto migration = DesktopTheme::MigrateAppearance(
            UISettings::values.appearance_choice.GetValue(), legacy);
        UISettings::values.appearance_choice = migration.choice_text;
        if (migration.warning) {
            LOG_WARNING(Frontend, "{}", migration.log);
        } else {
            LOG_INFO(Frontend, "{}", migration.log);
        }
        legacy.clear();
    }
    auto saved = DesktopTheme::ParseChoice(UISettings::values.appearance_choice.GetValue());
    if (auto* error = std::get_if<DesktopTheme::ChoiceError>(&saved)) {
        LOG_ERROR(Frontend, "Saved appearance ignored, using Classic: {}", error->message);
    } else {
        choice = std::get<DesktopTheme::ThemeChoice>(saved);
        if (UISettings::values.appearance_choice.GetValue().starts_with("v2|")) {
            LOG_INFO(Frontend, "Appearance preference v2 read with the overlay theme '{}'; the next "
                               "theme change saves it as v3",
                     choice.overlay_id);
        }
    }
    return DesktopTheme::ChoiceForMode(choice, GameListModeName(), theme_host->Packages());
}

void MainWindow::ApplyTheme(bool reload_catalog, bool allow_layer_recovery) {
    std::optional<DesktopTheme::Catalog> reloaded_catalog;
    std::map<std::string, std::filesystem::path> external_roots;
    std::vector<DesktopTheme::PackageProblem> skipped;
    if (reload_catalog) {
        // Every shipped package, Classic first (the fallback of each layer), from the resources.
        std::vector<DesktopTheme::BuiltinSource> builtins;
        for (const auto id : DesktopTheme::BuiltinIds) {
            QFile file(QStringLiteral(":/themes/%1/theme.json")
                           .arg(QLatin1String(id.data(), static_cast<qsizetype>(id.size()))));
            const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
            builtins.push_back({std::string(id), bytes.toStdString()});
        }
        auto image_validator = +[](const std::filesystem::path& path, std::string& error) {
            return !DesktopTheme::ReadPackageImage(path, error).isNull();
        };
        // 8.12: the player's themes/ folder first, then the packages shipped next to the executable.
        const auto shipped_dir =
            DesktopTheme::PathFromUtf8(QCoreApplication::applicationDirPath().toStdString()) / "themes";
        auto catalog = DesktopTheme::BuildCatalog(
            builtins, Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "themes", shipped_dir,
            image_validator);
        for (const auto& over : catalog.overrides) {
            LOG_INFO(Frontend, "Theme package '{}' from {} overrides the shipped one at {}", over.id,
                     Common::FS::PathToUTF8String(over.player_manifest),
                     Common::FS::PathToUTF8String(over.shipped_manifest));
        }
        if (catalog.missing_shipped_dir) {
            LOG_ERROR(Frontend, "Shipped themes folder {} is missing: the themes the build copies next to "
                                "the executable are not listed (rebuild, or copy dist/themes there)",
                      Common::FS::PathToUTF8String(*catalog.missing_shipped_dir));
        }
        if (catalog.builtin_error) {
            LOG_ERROR(Frontend, "Built-in theme '{}' is invalid: {} {}", DesktopTheme::BuiltinIds[0],
                      catalog.builtin_error->path, catalog.builtin_error->message);
        }
        for (const auto& problem : catalog.problems) {
            LOG_WARNING(Frontend, "Theme package '{}' skipped: {} {} ({})", problem.package,
                        problem.json_path, problem.message, Common::FS::PathToUTF8String(problem.file));
        }
        for (const auto& cw : catalog.warnings) {
            LOG_WARNING(Frontend, "Theme package '{}' ({}) {} clamped {} -> {}: {}", cw.package,
                        Common::FS::PathToUTF8String(cw.file), cw.warning.json_path,
                        cw.warning.raw_value, cw.warning.used_value, cw.warning.message);
        }
        for (const auto* entries : {&catalog.shipped, &catalog.externals}) {
            for (const auto& entry : *entries) {
                // A package folder may be a link: say which folder was listed and where its files are
                // read from.
                LOG_INFO(Frontend, "Theme package '{}' listed at {}, root {}", entry.manifest.id,
                         Common::FS::PathToUTF8String(entry.listed_dir),
                         Common::FS::PathToUTF8String(entry.root));
                external_roots.emplace(entry.manifest.id, entry.root);
            }
        }
        skipped = catalog.problems;
        if (allow_layer_recovery) {
            auto resources = DesktopTheme::ResourceIndex(catalog);
            theme_host->SetPackages(std::move(catalog.manifests), std::move(resources),
                                    std::move(catalog.warning_counts));
            theme_external_roots = std::move(external_roots);
        } else {
            reloaded_catalog = std::move(catalog);
        }
    }

    const auto choice = ReadThemeChoice(allow_layer_recovery);

    const QSize ui_size = ui->centralwidget->size();
    const QSize library_size = game_list->size().isEmpty() ? ui_size : game_list->size();
    std::optional<DesktopTheme::ApplyProblem> problem;
    if (reloaded_catalog) {
        auto resources = DesktopTheme::ResourceIndex(*reloaded_catalog);
        problem = theme_host->ReloadTransactional(
            std::move(reloaded_catalog->manifests), std::move(resources),
            std::move(reloaded_catalog->warning_counts), choice, ui_size, library_size);
        if (!problem) {
            theme_external_roots = std::move(external_roots);
        }
    } else if (allow_layer_recovery) {
        problem = theme_host->ApplyWithLayerRecovery(choice, ui_size, library_size);
        theme_recovery_note.clear();
        if (const auto& recovery = theme_host->LayerRecovery()) {
            theme_recovery_note = DesktopTheme::AppearancePicker::LayerRecoveryNote(*recovery, skipped);
            LOG_WARNING(Frontend, "{}", theme_recovery_note.toStdString());
        }
    } else {
        problem = theme_host->Apply(choice, ui_size, library_size);
    }
    if (problem) {
        // Opening fallback keeps direct GameList; reload/switch preserves the active composition.
        LOG_ERROR(Frontend, "Theme '{}' not applied: {} {}", problem->package, problem->json_path,
                  problem->message);
        QMessageBox::warning(
            this, tr("Theme"),
            tr("The theme \"%1\" could not be applied (%2): %3")
                .arg(QString::fromStdString(problem->package),
                     QString::fromStdString(problem->json_path),
                     QString::fromStdString(problem->message)));
        // The overlay layer does not depend on the window's composition: it follows the catalog.
        RefreshOverlayTheme();
        return;
    }
    LOG_INFO(Frontend, "Theme applied: ui={}/{} library={}/{}", choice.ui_id, choice.ui_variant,
             choice.library_id, choice.library_variant);
    RefreshOverlayTheme();
}

void MainWindow::RefreshOverlayTheme() {
    auto choice = theme_host->Current();
    auto resolved = DesktopTheme::ResolveOverlayChoice(theme_host->Packages(), choice);
    if (const auto* problem = std::get_if<DesktopTheme::OverlayResolveError>(&resolved)) {
        LOG_WARNING(Frontend, "Overlay theme '{}' not applied ({} {}); using '{}'", problem->package,
                    problem->json_path, problem->message, DesktopTheme::DefaultOverlayPackage);
        choice.overlay_id = std::string(DesktopTheme::DefaultOverlayPackage);
        choice.overlay_variant.clear();
        choice.overlay_options.clear();
        // Not announced: the saved choice stays, as for the other layers' opening recovery.
        theme_host->SetOverlay(choice, false);
        resolved = DesktopTheme::ResolveOverlayChoice(theme_host->Packages(), choice);
    }
    if (const auto* problem = std::get_if<DesktopTheme::OverlayResolveError>(&resolved)) {
        LOG_ERROR(Frontend, "Built-in overlay theme '{}' is invalid ({} {}); the overlay shows every block",
                  problem->package, problem->json_path, problem->message);
        overlay_settings = DesktopTheme::FallbackOverlaySettings();
    } else {
        overlay_settings = std::get<DesktopTheme::OverlaySettings>(resolved);
    }
    LOG_INFO(Frontend, "Overlay theme: {}/{} ({} blocks)", theme_host->Current().overlay_id,
             theme_host->Current().overlay_variant, overlay_settings.blocks.size());
    PushOverlayTheme();
}

void MainWindow::PushOverlayTheme() {
    const std::string& package = theme_host->Current().overlay_id;
    // Already validated at start (ValidateOverlayPlayerSettings) and only written back formatted.
    std::vector<std::string> problems;
    const auto hidden =
        DesktopTheme::ParseOverlayHiddenBlocks(UISettings::values.overlay_hidden_blocks.GetValue(), problems);
    const auto positions =
        DesktopTheme::ParseOverlayPositions(UISettings::values.overlay_positions.GetValue(), problems);
    for (const auto& problem : problems) {
        LOG_WARNING(Frontend, "{}", problem);
    }
    if (perf_overlay != nullptr) {
        const auto hidden_it = hidden.find(package);
        const auto position_it = positions.find(package);
        perf_overlay->SetTheme(overlay_settings,
                               hidden_it != hidden.end() ? hidden_it->second
                                                         : std::vector<DesktopTheme::OverlayBlock>{},
                               position_it != positions.end() ? position_it->second
                                                              : DesktopTheme::OverlayPlayerPosition{});
    }
    if (policies_overlay != nullptr) {
        policies_overlay->SetStyle(overlay_settings.style);
    }
}

void MainWindow::ValidateOverlayPlayerSettings() {
    std::vector<std::string> problems;
    auto& hidden_setting = UISettings::values.overlay_hidden_blocks;
    auto& positions_setting = UISettings::values.overlay_positions;
    const auto hidden = DesktopTheme::ParseOverlayHiddenBlocks(hidden_setting.GetValue(), problems);
    const auto positions = DesktopTheme::ParseOverlayPositions(positions_setting.GetValue(), problems);
    if (problems.empty()) {
        return;
    }
    for (const auto& problem : problems) {
        LOG_WARNING(Frontend, "{}", problem);
    }
    hidden_setting = DesktopTheme::FormatOverlayHiddenBlocks(hidden);
    positions_setting = DesktopTheme::FormatOverlayPositions(positions);
}

void MainWindow::OnReloadTheme() {
    ApplyTheme(true, false);
}

void MainWindow::InitializeWidgets() {
    render_window = new GRenderWindow(this, input_subsystem);
    render_window->hide();

    game_list = new GameList(QtCommon::vfs, QtCommon::provider.get(), *play_time_manager,
                             *QtCommon::system, this);
    ui->horizontalLayout->addWidget(game_list);

    game_list_placeholder = new GameListPlaceholder(this);
    ui->horizontalLayout->addWidget(game_list_placeholder);
    game_list_placeholder->setVisible(false);

    loading_screen = new LoadingScreen(this);
    loading_screen->hide();
    ui->horizontalLayout->addWidget(loading_screen);
    game_surface = std::make_unique<DesktopTheme::GameSurfaceHost>(
        *render_window, *ui->horizontalLayout, std::vector<QWidget*>{loading_screen});
    connect(loading_screen, &LoadingScreen::Hidden, this, [&] {
        loading_screen->Clear();
        if (emulation_running) {
            render_window->show();
            render_window->setFocus();
        }
    });

    multiplayer_state = new MultiplayerState(this, game_list->GetModel(), ui->action_Leave_Room,
                                             ui->action_Show_Room, *QtCommon::system);
    multiplayer_state->setVisible(false);

    // Create status bar
    message_label = new QLabel();
    // Configured separately for left alignment
    message_label->setFrameStyle(QFrame::NoFrame);
    message_label->setContentsMargins(4, 0, 4, 0);
    message_label->setAlignment(Qt::AlignLeft);
    statusBar()->addPermanentWidget(message_label, 1);

    shader_building_label = new QLabel();
    shader_building_label->setToolTip(tr("The amount of shaders currently being built"));
    res_scale_label = new QLabel();
    res_scale_label->setToolTip(tr("The current selected resolution scaling multiplier."));
    emu_speed_label = new QLabel();
    emu_speed_label->setToolTip(
        tr("Current emulation speed. Values higher or lower than 100% "
           "indicate emulation is running faster or slower than a Switch."));
    game_fps_label = new QLabel();
    game_fps_label->setToolTip(tr("How many frames per second the game is currently displaying. "
                                  "This will vary from game to game and scene to scene."));
    emu_frametime_label = new QLabel();
    emu_frametime_label->setToolTip(
        tr("Time taken to emulate a Switch frame, not counting framelimiting or v-sync. For "
           "full-speed emulation this should be at most 16.67 ms."));

    for (auto& label : {shader_building_label, res_scale_label, emu_speed_label, game_fps_label,
                        emu_frametime_label}) {
        label->setVisible(false);
        label->setFrameStyle(QFrame::NoFrame);
        label->setContentsMargins(4, 0, 4, 0);
        statusBar()->addPermanentWidget(label);
    }

    firmware_label = new QLabel();
    firmware_label->setObjectName(QStringLiteral("FirmwareLabel"));
    firmware_label->setVisible(false);
    firmware_label->setContentsMargins(4, 0, 4, 0);
    firmware_label->setFocusPolicy(Qt::NoFocus);
    statusBar()->addPermanentWidget(firmware_label);

    statusBar()->addPermanentWidget(multiplayer_state->GetStatusText(), 0);
    statusBar()->addPermanentWidget(multiplayer_state->GetStatusIcon(), 0);

    tas_label = new QLabel();
    tas_label->setObjectName(QStringLiteral("TASlabel"));
    tas_label->setFocusPolicy(Qt::NoFocus);
    statusBar()->insertPermanentWidget(0, tas_label);

    volume_popup = new QWidget(this);
    volume_popup->setWindowFlags(Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::Popup);
    volume_popup->setLayout(new QVBoxLayout());
    volume_popup->setMinimumWidth(200);

    volume_slider = new QSlider(Qt::Horizontal);
    volume_slider->setObjectName(QStringLiteral("volume_slider"));
    volume_slider->setMaximum(200);
    volume_slider->setPageStep(5);
    volume_popup->layout()->addWidget(volume_slider);

    volume_button = new VolumeButton();
    volume_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("volume"));
    volume_button->setObjectName(QStringLiteral("TogglableStatusBarButton"));
    volume_button->setFocusPolicy(Qt::NoFocus);
    volume_button->setCheckable(true);
    UpdateVolumeUI();
    // UpdateVolumeUI puts values on the slider with its signals blocked, so this is the player's move.
    connect(volume_slider, &QSlider::valueChanged, this, &MainWindow::SetVolume);
    connect(volume_button, &QPushButton::clicked, this, [&] {
        UpdateVolumeUI();
        volume_popup->setVisible(!volume_popup->isVisible());
        QRect rect = volume_button->geometry();
        QPoint bottomLeft = statusBar()->mapToGlobal(rect.topLeft());
        bottomLeft.setY(bottomLeft.y() - volume_popup->geometry().height());
        volume_popup->setGeometry(QRect(bottomLeft, QSize(rect.width(), rect.height())));
    });
    volume_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(volume_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;
                context_menu.addAction(
                    Settings::values.audio_muted ? tr("Unmute") : tr("Mute"), [this] {
                        Settings::values.audio_muted = !Settings::values.audio_muted;
                        UpdateVolumeUI();
                    });

                context_menu.addAction(tr("Reset Volume"), [this] { SetVolume(100); });

                context_menu.exec(volume_button->mapToGlobal(menu_location));
                volume_button->repaint();
            });
    connect(volume_button, &VolumeButton::VolumeRequested, this, &MainWindow::SetVolume);

    statusBar()->insertPermanentWidget(0, volume_button);

#ifdef HAS_RESHADE
    post_shader_status_button = new QPushButton();
    post_shader_status_button->setObjectName(QStringLiteral("TogglableStatusBarButton"));
    post_shader_status_button->setFocusPolicy(Qt::NoFocus);
    post_shader_status_button->setCheckable(true);
    connect(post_shader_status_button, &QPushButton::clicked, this, [this] {
        const bool enabled = Settings::values.post_shader_enabled.GetValue();
        Settings::values.post_shader_enabled.SetValue(!enabled);
        UpdatePostShaderText();
    });
    UpdatePostShaderText();
    post_shader_status_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(post_shader_status_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;

                for (auto const& preset : VideoCore::GetFxPresetCatalog()) {
                    context_menu.addAction(QString::fromStdString(preset.name),
                                           [this, name = preset.name] {
                                               VideoCore::ApplyFxPreset(name);
                                               Settings::values.post_shader_enabled.SetValue(true);
                                               UpdatePostShaderText();
                                           });
                }

                context_menu.addSeparator();
                context_menu.addAction(tr("Configure Effects..."), this,
                                       &MainWindow::OnPostProcessingShaders);

                context_menu.exec(post_shader_status_button->mapToGlobal(menu_location));
                post_shader_status_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, post_shader_status_button);
#endif

    // setup AA button
    aa_status_button = new QPushButton();
    aa_status_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("aa"));
    aa_status_button->setObjectName(QStringLiteral("TogglableStatusBarButton"));
    aa_status_button->setFocusPolicy(Qt::NoFocus);
    connect(aa_status_button, &QPushButton::clicked, [&] {
        auto aa_mode = Settings::values.anti_aliasing.GetValue();
        aa_mode = Settings::AntiAliasing(u32(aa_mode) + 1);
        if (u32(aa_mode) > u32(Settings::EnumMetadata<Settings::AntiAliasing>::GetLast()))
            aa_mode = Settings::EnumMetadata<Settings::AntiAliasing>::GetFirst();
        SetAntiAliasing(aa_mode);
    });
    UpdateAAText();
    aa_status_button->setCheckable(true);
    aa_status_button->setChecked(true);
    aa_status_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(aa_status_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;
                for (auto const& aa_text_pair : ConfigurationShared::anti_aliasing_texts_map) {
                    context_menu.addAction(aa_text_pair.second, [this, aa_text_pair] {
                        SetAntiAliasing(aa_text_pair.first);
                    });
                }
                context_menu.exec(aa_status_button->mapToGlobal(menu_location));
                aa_status_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, aa_status_button);

    // Setup Filter button
    filter_status_button = new QPushButton();
    filter_status_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("filter"));
    filter_status_button->setObjectName(QStringLiteral("TogglableStatusBarButton"));
    filter_status_button->setFocusPolicy(Qt::NoFocus);
    connect(filter_status_button, &QPushButton::clicked, this, &MainWindow::OnToggleAdaptingFilter);
    UpdateFilterText();
    filter_status_button->setCheckable(true);
    filter_status_button->setChecked(true);
    filter_status_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(filter_status_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;
                for (auto const& filter_text_pair : ConfigurationShared::scaling_filter_texts_map) {
                    context_menu.addAction(filter_text_pair.second, [this, filter_text_pair] {
                        Settings::values.scaling_filter.SetValue(filter_text_pair.first);
                        UpdateFilterText();
                    });
                }
                context_menu.exec(filter_status_button->mapToGlobal(menu_location));
                filter_status_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, filter_status_button);

    // Setup Dock button
    dock_status_button = new QPushButton();
    dock_status_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("dock-mode"));
    dock_status_button->setObjectName(QStringLiteral("DockingStatusBarButton"));
    dock_status_button->setFocusPolicy(Qt::NoFocus);
    connect(dock_status_button, &QPushButton::clicked, this, &MainWindow::OnToggleDockedMode);
    dock_status_button->setCheckable(true);
    UpdateDockedButton();
    dock_status_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(dock_status_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;

                for (auto const& pair : ConfigurationShared::use_docked_mode_texts_map) {
                    context_menu.addAction(pair.second, [this, &pair] {
                        if (pair.first != Settings::values.use_docked_mode.GetValue()) {
                            OnToggleDockedMode();
                        }
                    });
                }
                context_menu.exec(dock_status_button->mapToGlobal(menu_location));
                dock_status_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, dock_status_button);

    // Setup GPU Accuracy button
    gpu_accuracy_button = new QPushButton();
    gpu_accuracy_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("gpu-accuracy"));
    gpu_accuracy_button->setObjectName(QStringLiteral("GPUStatusBarButton"));
    gpu_accuracy_button->setCheckable(true);
    gpu_accuracy_button->setFocusPolicy(Qt::NoFocus);
    connect(gpu_accuracy_button, &QPushButton::clicked, this, &MainWindow::OnToggleGpuAccuracy);
    UpdateGPUAccuracyButton();
    gpu_accuracy_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(gpu_accuracy_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;

                for (auto const& gpu_accuracy_pair : ConfigurationShared::gpu_accuracy_texts_map) {
                    context_menu.addAction(gpu_accuracy_pair.second, [this, gpu_accuracy_pair] {
                        Settings::values.gpu_accuracy.SetValue(gpu_accuracy_pair.first);
                        UpdateGPUAccuracyButton();
                    });
                }
                context_menu.exec(gpu_accuracy_button->mapToGlobal(menu_location));
                gpu_accuracy_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, gpu_accuracy_button);

    // Setup Renderer API button
    renderer_status_button = new QPushButton();
    renderer_status_button->setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("renderer"));
    renderer_status_button->setObjectName(QStringLiteral("RendererStatusBarButton"));
    renderer_status_button->setCheckable(true);
    renderer_status_button->setFocusPolicy(Qt::NoFocus);
    connect(renderer_status_button, &QPushButton::clicked, this, &MainWindow::OnToggleGraphicsAPI);
    UpdateAPIText();
    renderer_status_button->setCheckable(true);
    renderer_status_button->setChecked(Settings::values.renderer_backend.GetValue() ==
                                       Settings::RendererBackend::Vulkan);
    renderer_status_button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(renderer_status_button, &QPushButton::customContextMenuRequested,
            [this](const QPoint& menu_location) {
                QMenu context_menu;

                for (auto const& renderer_backend_pair :
                     ConfigurationShared::renderer_backend_texts_map) {
                    if (renderer_backend_pair.first == Settings::RendererBackend::Null) {
                        continue;
                    }
                    context_menu.addAction(
                        renderer_backend_pair.second, [this, renderer_backend_pair] {
                            Settings::values.renderer_backend.SetValue(renderer_backend_pair.first);
                            UpdateAPIText();
                        });
                }
                context_menu.exec(renderer_status_button->mapToGlobal(menu_location));
                renderer_status_button->repaint();
            });
    statusBar()->insertPermanentWidget(0, renderer_status_button);

    // Setup Refresh Button
    refresh_button = new QPushButton();
    refresh_button->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    refresh_button->setObjectName(QStringLiteral("RefreshButton"));
    refresh_button->setFocusPolicy(Qt::NoFocus);
    connect(refresh_button, &QPushButton::clicked, this, &MainWindow::OnGameListRefresh);

    statusBar()->insertPermanentWidget(0, refresh_button);

    statusBar()->setVisible(true);
    setStyleSheet(QStringLiteral("QStatusBar::item{border: none;}"));
}

void MainWindow::InitializeDebugWidgets() {
    QMenu* debug_menu = ui->menu_View_Debugging;

    controller_dialog = new ControllerDialog(QtCommon::system->HIDCore(), input_subsystem, this);
    controller_dialog->hide();
    debug_menu->addAction(controller_dialog->toggleViewAction());
}

void MainWindow::InitializeRecentFileMenuActions() {
    for (int i = 0; i < max_recent_files_item; ++i) {
        actions_recent_files[i] = new QAction(this);
        actions_recent_files[i]->setVisible(false);
        connect(actions_recent_files[i], &QAction::triggered, this, &MainWindow::OnMenuRecentFile);

        ui->menu_recent_files->addAction(actions_recent_files[i]);
    }
    ui->menu_recent_files->addSeparator();
    QAction* action_clear_recent_files = new QAction(this);
    action_clear_recent_files->setText(tr("&Clear Recent Files"));
    connect(action_clear_recent_files, &QAction::triggered, this, [this] {
        UISettings::values.recent_files.clear();
        UpdateRecentFiles();
    });
    ui->menu_recent_files->addAction(action_clear_recent_files);

    UpdateRecentFiles();
}

void MainWindow::LinkActionShortcut(QAction* action, const QString& action_name,
                                    const bool tas_allowed) {
    static const auto main_window = std::string("Main Window");
    action->setShortcut(hotkey_registry.GetKeySequence(main_window, action_name.toStdString()));
    action->setShortcutContext(
        hotkey_registry.GetShortcutContext(main_window, action_name.toStdString()));
    action->setAutoRepeat(false);

    this->addAction(action);

    auto* controller =
        QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Player1);
    const auto* controller_hotkey =
        hotkey_registry.GetControllerHotkey(main_window, action_name.toStdString(), controller);
    connect(
        controller_hotkey, &ControllerShortcut::Activated, this,
        [action, tas_allowed, this] {
            auto [tas_status, current_tas_frame, total_tas_frames] =
                input_subsystem->GetTas()->GetStatus();
            if (tas_allowed || tas_status == InputCommon::TasInput::TasState::Stopped) {
                action->trigger();
            }
        },
        Qt::QueuedConnection);
}

void MainWindow::InitializeHotkeys() {
    hotkey_registry.LoadHotkeys();

    LinkActionShortcut(ui->action_Load_File, QStringLiteral("Load File"));
    LinkActionShortcut(ui->action_Load_Amiibo, QStringLiteral("Load/Remove Amiibo"));
    LinkActionShortcut(ui->action_Exit, QStringLiteral("Exit Eden"));
    LinkActionShortcut(ui->action_Restart, QStringLiteral("Restart Emulation"));
    LinkActionShortcut(ui->action_Pause, QStringLiteral("Continue/Pause Emulation"));
    LinkActionShortcut(ui->action_Stop, QStringLiteral("Stop Emulation"));
    LinkActionShortcut(ui->action_Show_Filter_Bar, QStringLiteral("Toggle Filter Bar"));
    LinkActionShortcut(ui->action_Show_Status_Bar, QStringLiteral("Toggle Status Bar"));
    LinkActionShortcut(ui->action_Show_Performance_Overlay,
                       QStringLiteral("Toggle Performance Overlay"));
    LinkActionShortcut(ui->action_Fullscreen, QStringLiteral("Fullscreen"));
    LinkActionShortcut(ui->action_Capture_Screenshot, QStringLiteral("Capture Screenshot"));
    LinkActionShortcut(ui->action_TAS_Start, QStringLiteral("TAS Start/Stop"), true);
    LinkActionShortcut(ui->action_TAS_Record, QStringLiteral("TAS Record"), true);
    LinkActionShortcut(ui->action_TAS_Reset, QStringLiteral("TAS Reset"), true);
    LinkActionShortcut(ui->action_View_Lobby, QStringLiteral("Browse Public Game Lobby"));
    LinkActionShortcut(ui->action_Start_Room, QStringLiteral("Create Room"));
    LinkActionShortcut(ui->action_Connect_To_Room, QStringLiteral("Direct Connect to Room"));
    LinkActionShortcut(ui->action_Show_Room, QStringLiteral("Show Current Room"));
    LinkActionShortcut(ui->action_Leave_Room, QStringLiteral("Leave Room"));
    LinkActionShortcut(ui->action_Configure, QStringLiteral("Configure"));
    LinkActionShortcut(ui->action_Configure_Current_Game, QStringLiteral("Configure Current Game"));

    static const QString main_window = QStringLiteral("Main Window");
    const auto connect_shortcut = [&]<typename Fn>(const QString& action_name, const Fn& function) {
        const auto* hotkey =
            hotkey_registry.GetHotkey(main_window.toStdString(), action_name.toStdString(), this);
        auto* controller =
            QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Player1);
        const auto* controller_hotkey = hotkey_registry.GetControllerHotkey(
            main_window.toStdString(), action_name.toStdString(), controller);
        connect(hotkey, &QShortcut::activated, this, function);
        connect(controller_hotkey, &ControllerShortcut::Activated, this, function,
                Qt::QueuedConnection);
    };

    connect_shortcut(QStringLiteral("Exit Fullscreen"), [&] {
        if (emulation_running && ui->action_Fullscreen->isChecked()) {
            ui->action_Fullscreen->setChecked(false);
            ToggleFullscreen();
        }
    });
    connect_shortcut(QStringLiteral("Change Adapting Filter"), &MainWindow::OnToggleAdaptingFilter);
    connect_shortcut(QStringLiteral("Change Docked Mode"), &MainWindow::OnToggleDockedMode);
    connect_shortcut(QStringLiteral("Change GPU Mode"), &MainWindow::OnToggleGpuAccuracy);
    connect_shortcut(QStringLiteral("Audio Mute/Unmute"), &MainWindow::OnMute);
    connect_shortcut(QStringLiteral("Audio Volume Down"), &MainWindow::OnDecreaseVolume);
    connect_shortcut(QStringLiteral("Audio Volume Up"), &MainWindow::OnIncreaseVolume);

    connect_shortcut(QStringLiteral("Toggle Framerate Limit"), [this] {
        Settings::ToggleStandardMode();
        SetFPSSuffix();
    });

    const auto* return_hotkey =
        hotkey_registry.GetHotkey(main_window.toStdString(), "Return to Frontend", this);
    connect(return_hotkey, &QShortcut::activated, this, [this] {
        if (frontend_return.State() == DesktopTheme::FrontendReturnState::InFrontendMenu) {
            LeaveFrontendMenu(true);
        } else {
            EnterFrontendMenu(frontend_return.SessionGen());
        }
    });
    if (emulation_running) {
        ConfigureReturnToFrontendFilters();
    }

    connect_shortcut(QStringLiteral("Toggle Turbo Speed"), [this] {
        Settings::ToggleTurboMode();
        SetFPSSuffix();
    });

    connect_shortcut(QStringLiteral("Toggle Slow Speed"), [this] {
        Settings::ToggleSlowMode();
        SetFPSSuffix();
    });

    connect_shortcut(QStringLiteral("Toggle Renderdoc Capture"), [] {
        if (Settings::values.enable_renderdoc_hotkey) {
            QtCommon::system->GetRenderdocAPI().ToggleCapture();
        }
    });
    connect_shortcut(QStringLiteral("Toggle Mouse Panning"), [&] {
        Settings::values.mouse_panning = !Settings::values.mouse_panning;
        if (Settings::values.mouse_panning) {
            render_window->installEventFilter(render_window);
            render_window->setAttribute(Qt::WA_Hover, true);
        }
    });
}

void MainWindow::SetDefaultUIGeometry() {
    // geometry: 53% of the window contents are in the upper screen half, 47% in the lower half
    const QRect screenRect = QGuiApplication::primaryScreen()->availableGeometry();

    const int w = screenRect.width() * 3 / 4;
    const int h = screenRect.height() * 3 / 4;
    const int x = screenRect.x() + (screenRect.width() - w) / 2;
    const int y = screenRect.y() + (screenRect.height() - h) * 47 / 100;

    setGeometry(x, y, w, h);
}

void MainWindow::RestoreUIState() {
    setWindowFlags(windowFlags() & ~Qt::FramelessWindowHint);
    restoreGeometry(UISettings::values.geometry);
    // Work-around because the games list isn't supposed to be full screen
    if (isFullScreen()) {
        showNormal();
    }
    restoreState(UISettings::values.state);
    render_window->setWindowFlags(render_window->windowFlags() & ~Qt::FramelessWindowHint);
    render_window->restoreGeometry(UISettings::values.renderwindow_geometry);

    game_list->LoadInterfaceLayout();

    ui->action_Single_Window_Mode->setChecked(UISettings::values.single_window_mode.GetValue());
    ToggleWindowMode();

    ui->action_Fullscreen->setChecked(UISettings::values.fullscreen.GetValue());

    ui->action_Enable_Overlay_Applet->setChecked(Settings::values.enable_overlay.GetValue());

    ui->action_Show_Filter_Bar->setChecked(UISettings::values.show_filter_bar.GetValue());
    game_list->SetFilterVisible(ui->action_Show_Filter_Bar->isChecked());

    // Through the gate: an interface with its own status bar keeps the window's hidden (8.6 item 4).
    status_bar_gate->SetPlayerChoice(UISettings::values.show_status_bar.GetValue());

    ui->action_Show_Performance_Overlay->setChecked(
        UISettings::values.show_perf_overlay.GetValue());
    if (perf_overlay != nullptr && perf_overlay->isWindow())
        perf_overlay->setVisible(ui->action_Show_Performance_Overlay->isChecked());
    ui->action_Show_Policies_Overlay->setChecked(
        UISettings::values.show_policies_overlay.GetValue());
    if (policies_overlay)
        policies_overlay->setVisible(ui->action_Show_Policies_Overlay->isChecked());
    Debugger::ToggleConsole();
}

void MainWindow::OnAppFocusStateChanged(Qt::ApplicationState state) {
    if (state != Qt::ApplicationHidden && state != Qt::ApplicationInactive &&
        state != Qt::ApplicationActive) {
        LOG_DEBUG(Frontend, "ApplicationState unusual flag: {} ", state);
    }
    if (!emulation_running) {
        return;
    }
    if (UISettings::values.pause_when_in_background) {
        if ((state & (Qt::ApplicationHidden | Qt::ApplicationInactive)) &&
            frontend_return.ShouldAutoPause(QtCommon::emu_thread->IsRunning())) {
            auto_paused = true;
            OnPauseGame();
        } else if ((state & Qt::ApplicationActive) &&
                   frontend_return.ShouldAutoResume(QtCommon::emu_thread->IsRunning(),
                                                    auto_paused)) {
            auto_paused = false;
            OnStartGame();
        }
    }
    if (UISettings::values.mute_when_in_background) {
        if (!Settings::values.audio_muted &&
            (state & (Qt::ApplicationHidden | Qt::ApplicationInactive))) {
            Settings::values.audio_muted = true;
            auto_muted = true;
        } else if (auto_muted && (state & Qt::ApplicationActive)) {
            Settings::values.audio_muted = false;
            auto_muted = false;
        }
        UpdateVolumeUI();
    }
}

void MainWindow::ConnectWidgetEvents() {
    connect(game_list, &GameList::BootGame, this, &MainWindow::BootGameFromList);
    connect(game_list, &GameList::OpenDirectory, this, &MainWindow::OnGameListOpenDirectory);
    connect(game_list, &GameList::OpenFolderRequested, this, &MainWindow::OnGameListOpenFolder);
    connect(game_list, &GameList::OpenTransferableShaderCacheRequested, this,
            [this](u64 program_id) { QtCommon::Path::OpenShaderCache(program_id, this); });
    connect(game_list, &GameList::RemoveInstalledEntryRequested, this,
            &MainWindow::OnGameListRemoveInstalledEntry);
    connect(game_list, &GameList::RemoveFileRequested, this, &MainWindow::OnGameListRemoveFile);
    connect(game_list, &GameList::RemovePlayTimeRequested, this,
            &MainWindow::OnGameListRemovePlayTimeData);
    connect(game_list, &GameList::SetPlayTimeRequested, this, &MainWindow::OnGameListSetPlayTime);
    connect(game_list, &GameList::DumpRomFSRequested, this, &MainWindow::OnGameListDumpRomFS);
    connect(game_list, &GameList::VerifyIntegrityRequested, this,
            &MainWindow::OnGameListVerifyIntegrity);
    connect(game_list, &GameList::CopyTIDRequested, this, &MainWindow::OnGameListCopyTID);
    connect(game_list, &GameList::CreateShortcut, this, &MainWindow::OnGameListCreateShortcut);
    connect(game_list, &GameList::AddDirectory, this, &MainWindow::OnGameListAddDirectory);
    connect(game_list_placeholder, &GameListPlaceholder::AddDirectory, this,
            &MainWindow::OnGameListAddDirectory);
    connect(game_list, &GameList::ShowList, this, &MainWindow::OnGameListShowList);
    connect(game_list, &GameList::PopulatingCompleted,
            [this] { multiplayer_state->UpdateGameList(game_list->GetModel()); });
    connect(game_list, &GameList::SaveConfig, this, &MainWindow::OnSaveConfig);

    connect(game_list, &GameList::OpenPerGameGeneralRequested, this,
            &MainWindow::OnGameListOpenPerGameProperties);
    connect(game_list, &GameList::EditMetadataRequested, this,
            &MainWindow::OnGameListEditMetadata);
    connect(game_list, &GameList::LinkToRyujinxRequested, this, &MainWindow::OnLinkToRyujinx);

    connect(this, &MainWindow::UpdateInstallProgress, this, &MainWindow::IncrementInstallProgress);

    // Software Keyboard Applet
    connect(this, &MainWindow::EmulationStarting, this, &MainWindow::SoftwareKeyboardExit);
    connect(this, &MainWindow::EmulationStopping, this, &MainWindow::SoftwareKeyboardExit);

    connect(&status_bar_update_timer, &QTimer::timeout, this, &MainWindow::UpdateStatusBar);

    connect(this, &MainWindow::UpdateThemedIcons, multiplayer_state,
            &MultiplayerState::UpdateThemedIcons);
}

void MainWindow::ConnectMenuEvents() {
    const auto connect_menu = [&]<typename Fn>(QAction* action, const Fn& event_fn) {
        connect(action, &QAction::triggered, this, event_fn);
        // Add actions to this window so that hiding menus in fullscreen won't disable them
        addAction(action);
        // Add actions to the render window so that they work outside of single window mode
        render_window->addAction(action);
    };

    // File
    connect_menu(ui->action_Load_File, &MainWindow::OnMenuLoadFile);
    connect_menu(ui->action_Load_Folder, &MainWindow::OnMenuLoadFolder);
    connect_menu(ui->action_Reload_Theme, &MainWindow::OnReloadTheme);
    connect_menu(ui->action_Install_File_NAND, &MainWindow::OnMenuInstallToNAND);
    connect_menu(ui->action_Exit, &QMainWindow::close);
    connect_menu(ui->action_Load_Amiibo, &MainWindow::OnLoadAmiibo);

    // Emulation
    connect_menu(ui->action_Pause, &MainWindow::OnPauseContinueGame);
    connect_menu(ui->action_Stop, &MainWindow::OnStopGame);
    connect_menu(ui->action_Open_Mods_Page, &MainWindow::OnOpenModsPage);
    connect_menu(ui->action_Open_UserHandbook, &MainWindow::OnOpenUserHandbook);
    connect_menu(ui->action_Restart, &MainWindow::OnRestartGame);
    connect_menu(ui->action_Configure, &MainWindow::OnConfigure);
    connect_menu(ui->action_Configure_Current_Game, &MainWindow::OnConfigurePerGame);

    // View
    connect_menu(ui->action_Fullscreen, &MainWindow::ToggleFullscreen);
    connect_menu(ui->action_Single_Window_Mode, &MainWindow::ToggleWindowMode);
    connect_menu(ui->action_Show_Filter_Bar, &MainWindow::OnToggleFilterBar);
    connect_menu(ui->action_Show_Status_Bar, &MainWindow::OnToggleStatusBar);
    connect_menu(ui->action_Show_Performance_Overlay, &MainWindow::OnTogglePerfOverlay);
    connect_menu(ui->action_Show_Policies_Overlay, &MainWindow::OnTogglePoliciesOverlay);
#ifdef HAS_RESHADE
    connect_menu(ui->action_Post_Processing_Shaders, &MainWindow::OnPostProcessingShaders);
#else
    ui->action_Post_Processing_Shaders->setVisible(false);
#endif

    connect_menu(ui->action_Reset_Window_Size_720, &MainWindow::ResetWindowSize720);
    connect_menu(ui->action_Reset_Window_Size_900, &MainWindow::ResetWindowSize900);
    connect_menu(ui->action_Reset_Window_Size_1080, &MainWindow::ResetWindowSize1080);
    ui->menu_Reset_Window_Size->addActions({ui->action_Reset_Window_Size_720,
                                            ui->action_Reset_Window_Size_900,
                                            ui->action_Reset_Window_Size_1080});

    connect(ui->menu_View_Themes, &QMenu::aboutToShow, this, &MainWindow::PopulateThemesMenu);
    CheckIconSize();

    // Multiplayer
    connect(ui->action_View_Lobby, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnViewLobby);
    connect(ui->action_Start_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnCreateRoom);
    connect(ui->action_Leave_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnCloseRoom);
    connect(ui->action_Connect_To_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnDirectConnectToRoom);
    connect(ui->action_Show_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnOpenNetworkRoom);
    connect(multiplayer_state, &MultiplayerState::SaveConfig, this, &MainWindow::OnSaveConfig);

    // Tools
    connect_menu(ui->action_Launch_PhotoViewer, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::PhotoViewer), std::nullopt);
    });
    connect_menu(ui->action_Launch_MiiEdit, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::MiiEdit), std::nullopt);
    });
    connect_menu(ui->action_Launch_Controller, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Controller), std::nullopt);
    });
    connect_menu(ui->action_Launch_QLaunch, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::QLaunch), std::nullopt);
    });
    // Tools (cabinet)
    connect_menu(ui->action_Launch_Cabinet_Nickname_Owner, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Cabinet),
                             {Service::NFP::CabinetMode::StartNicknameAndOwnerSettings});
    });
    connect_menu(ui->action_Launch_Cabinet_Eraser, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Cabinet),
                             {Service::NFP::CabinetMode::StartGameDataEraser});
    });
    connect_menu(ui->action_Launch_Cabinet_Restorer, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Cabinet),
                             {Service::NFP::CabinetMode::StartRestorer});
    });
    connect_menu(ui->action_Launch_Cabinet_Formatter, [this] {
        LaunchFirmwareApplet(u64(Service::AM::AppletProgramId::Cabinet),
                             {Service::NFP::CabinetMode::StartFormatter});
    });

    connect_menu(ui->action_Desktop, &MainWindow::OnCreateHomeMenuDesktopShortcut);
    connect_menu(ui->action_Application_Menu, &MainWindow::OnCreateHomeMenuApplicationMenuShortcut);
    connect_menu(ui->action_Capture_Screenshot, &MainWindow::OnCaptureScreenshot);

    // TAS
    connect_menu(ui->action_TAS_Start, &MainWindow::OnTasStartStop);
    connect_menu(ui->action_TAS_Record, &MainWindow::OnTasRecord);
    connect_menu(ui->action_TAS_Reset, &MainWindow::OnTasReset);
    connect_menu(ui->action_Configure_Tas, &MainWindow::OnConfigureTas);

    // Help
    connect_menu(ui->action_Root_Data_Folder, &MainWindow::OnOpenRootDataFolder);
    connect_menu(ui->action_NAND_Folder, &MainWindow::OnOpenNANDFolder);
    connect_menu(ui->action_SDMC_Folder, &MainWindow::OnOpenSDMCFolder);
    connect_menu(ui->action_Mod_Folder, &MainWindow::OnOpenModFolder);
    connect_menu(ui->action_Log_Folder, &MainWindow::OnOpenLogFolder);

    connect_menu(ui->action_Verify_installed_contents, &MainWindow::OnVerifyInstalledContents);
    connect_menu(ui->action_Firmware_From_Folder, &MainWindow::OnInstallFirmware);
    connect_menu(ui->action_Firmware_From_ZIP, &MainWindow::OnInstallFirmwareFromZIP);
    connect_menu(ui->action_Install_Keys, &MainWindow::OnInstallDecryptionKeys);
    connect_menu(ui->action_About, &MainWindow::OnAbout);
    connect_menu(ui->action_Eden_Dependencies, &MainWindow::OnEdenDependencies);
    connect_menu(ui->action_Data_Manager, &MainWindow::OnDataDialog);
}

void MainWindow::UpdateMenuState() {
    const bool is_paused = QtCommon::emu_thread == nullptr || !QtCommon::emu_thread->IsRunning();
    const bool is_firmware_available = CheckFirmwarePresence();

    const std::array running_actions{
        ui->action_Stop,
        ui->action_Restart,
        ui->action_Configure_Current_Game,
        ui->action_Load_Amiibo,
        ui->action_Pause,
    };

    const std::array applet_actions{
        ui->action_Launch_PhotoViewer,       ui->action_Launch_Cabinet_Nickname_Owner,
        ui->action_Launch_Cabinet_Eraser,    ui->action_Launch_Cabinet_Restorer,
        ui->action_Launch_Cabinet_Formatter, ui->action_Launch_MiiEdit,
        ui->action_Launch_QLaunch,           ui->action_Launch_Controller};

    for (QAction* action : running_actions) {
        action->setEnabled(emulation_running);
    }

    ui->action_Firmware_From_Folder->setEnabled(!emulation_running);
    ui->action_Firmware_From_ZIP->setEnabled(!emulation_running);
    ui->action_Install_Keys->setEnabled(!emulation_running);

    for (QAction* action : applet_actions) {
        action->setEnabled(is_firmware_available && !emulation_running);
    }

    ui->action_Capture_Screenshot->setEnabled(emulation_running && !is_paused);

    if (emulation_running && is_paused) {
        ui->action_Pause->setText(tr("&Continue"));
    } else {
        ui->action_Pause->setText(tr("&Pause"));
    }

    multiplayer_state->UpdateNotificationStatus();
}

void MainWindow::SetupPrepareForSleep() {
#ifdef __unix__
    if (auto bus = QDBusConnection::systemBus(); bus.isConnected()) {
        // See https://github.com/ConsoleKit2/ConsoleKit2/issues/150
#ifdef __linux__
        const auto dbus_logind_service = QStringLiteral("org.freedesktop.login1");
        const auto dbus_logind_path = QStringLiteral("/org/freedesktop/login1");
        const auto dbus_logind_manager_if = QStringLiteral("org.freedesktop.login1.Manager");
        // const auto dbus_logind_session_if = QStringLiteral("org.freedesktop.login1.Session");
#else
        const auto dbus_logind_service = QStringLiteral("org.freedesktop.ConsoleKit");
        const auto dbus_logind_path = QStringLiteral("/org/freedesktop/ConsoleKit/Manager");
        const auto dbus_logind_manager_if = QStringLiteral("org.freedesktop.ConsoleKit.Manager");
        // const auto dbus_logind_session_if = QStringLiteral("org.freedesktop.ConsoleKit.Session");
#endif
        const bool success = bus.connect(dbus_logind_service, dbus_logind_path,
                                         dbus_logind_manager_if, QStringLiteral("PrepareForSleep"),
                                         QStringLiteral("b"), this, SLOT(OnPrepareForSleep(bool)));
        if (!success)
            LOG_WARNING(Frontend, "Couldn't register PrepareForSleep signal");
    } else {
        LOG_WARNING(Frontend, "QDBusConnection system bus is not connected");
    }
#endif // __unix__
}

void MainWindow::OnPrepareForSleep(bool prepare_sleep) {
    if (QtCommon::emu_thread == nullptr)
        return;

    if (prepare_sleep) {
        if (frontend_return.ShouldAutoPause(QtCommon::emu_thread->IsRunning())) {
            auto_paused = true;
            OnPauseGame();
        }
    } else {
        if (frontend_return.ShouldAutoResume(QtCommon::emu_thread->IsRunning(), auto_paused)) {
            auto_paused = false;
            OnStartGame();
        }
    }
}

#ifdef __unix__
std::array<int, 3> MainWindow::sig_interrupt_fds{0, 0, 0};

void MainWindow::SetupSigInterrupts() {
    if (sig_interrupt_fds[2] == 1) {
        return;
    }
    socketpair(AF_UNIX, SOCK_STREAM, 0, sig_interrupt_fds.data());
    sig_interrupt_fds[2] = 1;

    struct sigaction sa;
    sa.sa_handler = &MainWindow::HandleSigInterrupt;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    sig_interrupt_notifier = new QSocketNotifier(sig_interrupt_fds[1], QSocketNotifier::Read, this);
    connect(sig_interrupt_notifier, &QSocketNotifier::activated, this,
            &MainWindow::OnSigInterruptNotifierActivated);
    connect(this, &MainWindow::SigInterrupt, this, &MainWindow::close);
}

void MainWindow::HandleSigInterrupt(int sig) {
    if (sig == SIGINT) {
        _exit(1);
    }

    // Calling into Qt directly from a signal handler is not safe,
    // so wake up a QSocketNotifier with this hacky write call instead.
    char a = 1;
    int ret = write(sig_interrupt_fds[0], &a, sizeof(a));
    (void)ret;
}

void MainWindow::OnSigInterruptNotifierActivated() {
    sig_interrupt_notifier->setEnabled(false);

    char a;
    int ret = read(sig_interrupt_fds[1], &a, sizeof(a));
    (void)ret;

    sig_interrupt_notifier->setEnabled(true);

    emit SigInterrupt();
}
#endif // __unix__

void MainWindow::PreventOSSleep() {
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
#else
    SDL_DisableScreenSaver();
#endif
}

void MainWindow::AllowOSSleep() {
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS);
#else
    SDL_EnableScreenSaver();
#endif
}

bool MainWindow::LoadROM(const QString& filename, Service::AM::FrontendAppletParameters params) {
    // Shutdown previous session if the emu thread is still active...
    if (QtCommon::emu_thread != nullptr)
        ShutdownGame();

    if (!render_window->InitRenderTarget())
        return false;

    QtCommon::system->SetFilesystem(QtCommon::vfs);

    if (params.launch_type == Service::AM::LaunchType::FrontendInitiated)
        QtCommon::system->GetUserChannel().clear();

    QtCommon::system->SetFrontendAppletSet({
        std::make_unique<QtAmiiboSettings>(*this), // Amiibo Settings
        (Settings::values.controller_applet_mode.GetValue() == Settings::AppletMode::Disabled)
            ? nullptr
            : std::make_unique<QtControllerSelector>(*this), // Controller Selector
        std::make_unique<QtErrorDisplay>(*this),             // Error Display
        nullptr,                                             // Mii Editor
        nullptr,                                             // Parental Controls
        nullptr,                                             // Photo Viewer
        std::make_unique<QtProfileSelector>(*this),          // Profile Selector
        std::make_unique<QtSoftwareKeyboard>(*this),         // Software Keyboard
        std::make_unique<QtWebBrowser>(*this),               // Web Browser
        nullptr,                                             // Net Connect
    });

    /** firmware check */

    if (!QtCommon::Content::CheckGameFirmware(params.program_id))
        return false;

    /** Exec */
    const Core::SystemResultStatus result{
        QtCommon::system->Load(*render_window, filename.toStdString(), params)};

    const auto drd_callout = (UISettings::values.callout_flags.GetValue() &
                              static_cast<u32>(CalloutFlag::DRDDeprecation)) == 0;

    if (result == Core::SystemResultStatus::Success &&
        QtCommon::system->GetAppLoader().GetFileType() ==
            Loader::FileType::DeconstructedRomDirectory &&
        drd_callout) {
        UISettings::values.callout_flags = UISettings::values.callout_flags.GetValue() |
                                           static_cast<u32>(CalloutFlag::DRDDeprecation);
        QMessageBox::warning(
            this, tr("Warning: Outdated Game Format"),
            tr("You are using the deconstructed ROM directory format for this game, which is an "
               "outdated format that has been superseded by others such as NCA, NAX, XCI, or "
               "NSP. Deconstructed ROM directories lack icons, metadata, and update "
               "support.<br>For an explanation of the various Switch formats Vibeden supports, "
               "out our user handbook. This message will not be shown again."));
    }

    if (result != Core::SystemResultStatus::Success) {
        switch (result) {
        case Core::SystemResultStatus::ErrorGetLoader:
            LOG_CRITICAL(Frontend, "Failed to obtain loader for {}!", filename.toStdString());
            QMessageBox::critical(this, tr("Error while loading ROM!"),
                                  tr("The ROM format is not supported."));
            break;
        case Core::SystemResultStatus::ErrorVideoCore:
            QMessageBox::critical(
                this, tr("An error occurred initializing the video core."),
                tr("This is usually caused by outdated GPU drivers. "
                   "Please see the log for more details. See: "
                   "<a href='https://git.eden-emu.dev/eden-emu/eden/src/branch/master/docs/user/HowToAccessLogs.md'>"
                   "How to access log files</a>."));
            break;
        default:
            if (result > Core::SystemResultStatus::ErrorLoader) {
                const u16 loader_id = static_cast<u16>(Core::SystemResultStatus::ErrorLoader);
                const u16 error_id = static_cast<u16>(result) - loader_id;
                const std::string error_code = fmt::format("({:04X}-{:04X})", loader_id, error_id);
                LOG_CRITICAL(Frontend, "Failed to load ROM! {}", error_code);

                const auto title =
                    tr("Error while loading ROM! %1", "%1 signifies a numeric error code.")
                        .arg(QString::fromStdString(error_code));
                const auto description =
                    tr("%1<br>Please redump your files or ask on Discord/Stoat for help.",
                       "%1 signifies an error string.")
                        .arg(QString::fromStdString(
                            GetResultStatusString(static_cast<Loader::ResultStatus>(error_id))));

                QMessageBox::critical(this, title, description);
            } else {
                QMessageBox::critical(
                    this, tr("Error while loading ROM!"),
                    tr("An unknown error occurred. Please see the log for more details."));
            }
            break;
        }
        return false;
    }
    current_game_path = filename;

    return true;
}

bool MainWindow::SelectAndSetCurrentUser(
    const Core::Frontend::ProfileSelectParameters& parameters) {
    QtProfileSelectionDialog dialog(*QtCommon::system, this, parameters);
    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
    dialog.setWindowModality(Qt::WindowModal);

    if (dialog.exec() == QDialog::Rejected) {
        return false;
    }

    Settings::values.current_user = dialog.GetIndex();
    return true;
}

void MainWindow::BootGame(const QString& filename, Service::AM::FrontendAppletParameters params,
                          StartGameType type) {
    LOG_INFO(Frontend, "Vibeden starting...");

    // Design 6: the library stops animating and fetching media before the expensive load. Every
    // return before the game runs (user selection cancelled, LoadROM failed) restores it here;
    // a game that ran restores it in OnEmulationStopped. Both sides are idempotent.
    game_list->SuspendForGame();
    if (controller_router != nullptr) {
        controller_router->StopRepeat();
    }
    // 6b: the focus goes back here when a game that ran in the theme's game surface stops.
    game_surface->RememberTrigger(QApplication::focusWidget());
    SCOPE_EXIT {
        if (!emulation_running) {
            game_list->ResumeAfterGame();
            // A cancelled or failed boot gives the surface back exactly as a stop does.
            PlaceGameSurface(false);
            game_surface->RestoreTrigger();
        }
    };

    if (params.program_id == 0 ||
        params.program_id > static_cast<u64>(Service::AM::AppletProgramId::MaxProgramId)) {
        StoreRecentFile(filename); // Put the filename on top of the list
    }

    // Save configurations
    UpdateUISettings();
    game_list->SaveInterfaceLayout();
    config->SaveAllValues();

    u64 title_id{0};

    last_filename_booted = filename;

    QtCommon::Content::configureFilesystemProvider(filename.toStdString());
    const auto v_file = Core::GetGameFileFromPath(QtCommon::vfs, filename.toUtf8().constData());
    const auto loader =
        Loader::GetLoader(*QtCommon::system, v_file, params.program_id, params.program_index);

    if (loader != nullptr && loader->ReadProgramId(title_id) == Loader::ResultStatus::Success &&
        type == StartGameType::Normal) {
        // Load per game settings
        const auto file_path =
            std::filesystem::path{Common::U16StringFromBuffer(filename.utf16(), filename.size())};
        const auto config_file_name = title_id == 0
                                          ? Common::FS::PathToUTF8String(file_path.filename())
                                          : fmt::format("{:016X}", title_id);
        QtConfig per_game_config(config_file_name, Config::ConfigType::PerGameConfig);
        QtCommon::system->HIDCore().ReloadInputDevices();
        QtCommon::system->ApplySettings();
    }

    Settings::LogSettings();

    if (UISettings::values.select_user_on_boot && !user_flag_cmd_line) {
        const Core::Frontend::ProfileSelectParameters parameters{
            .mode = Service::AM::Frontend::UiMode::UserSelector,
            .invalid_uid_list = {},
            .display_options = {},
            .purpose = Service::AM::Frontend::UserSelectionPurpose::General,
        };
        if (SelectAndSetCurrentUser(parameters) == false) {
            return;
        }
    }

    // If the user specifies -u (successfully) on the cmd line, don't prompt for a user on first
    // game startup only. If the user stops emulation and starts a new one, go back to the expected
    // behavior of asking.
    user_flag_cmd_line = false;

    if (!LoadROM(filename, params)) {
        return;
    }

    QtCommon::system->SetShuttingDown(false);
    game_list->setDisabled(true);

    // Create and start the emulation thread
    QtCommon::emu_thread = std::make_unique<EmuThread>();
    emit EmulationStarting();
    QtCommon::emu_thread->start();

    // Register an ExecuteProgram callback such that Core can execute a sub-program
    QtCommon::system->RegisterExecuteProgramCallback(
        [this](std::size_t program_index_) { render_window->ExecuteProgram(program_index_); });

    QtCommon::system->RegisterExitCallback([this] {
        QtCommon::emu_thread->ForceStop();
        render_window->Exit();
    });

    QtCommon::system->RegisterApplicationChangedCallback([this](u64 changed_program_id) {
        if (QtCommon::emu_thread)
            QtCommon::emu_thread->RequestDiskShaderCacheReload(changed_program_id);

        QMetaObject::invokeMethod(
            this, [this, changed_program_id] { this->OnApplicationChanged(changed_program_id); },
            Qt::QueuedConnection);
    });

    connect(render_window, &GRenderWindow::Closed, this, &MainWindow::OnStopGame);
    connect(render_window, &GRenderWindow::MouseActivity, this, &MainWindow::OnMouseActivity);

    connect(QtCommon::emu_thread.get(), &EmuThread::LoadProgress, loading_screen,
            &LoadingScreen::OnLoadProgress, Qt::QueuedConnection);
    // The shader light's `cache` state: while the disk cache builds, and for a moment after.
    connect(
        QtCommon::emu_thread.get(), &EmuThread::LoadProgress, this,
        [this](VideoCore::LoadCallbackStage stage, std::size_t value, std::size_t) {
            if (stage == VideoCore::LoadCallbackStage::Build) {
                shader_cache_loading = true;
                shader_cache_loaded = value;
            } else if (stage == VideoCore::LoadCallbackStage::Complete && shader_cache_loading) {
                shader_cache_loading = false;
                shader_cache_finished_ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
            }
        },
        Qt::QueuedConnection);

    connect(
        QtCommon::emu_thread.get(), &EmuThread::ShaderCacheReloadStarted, this,
        [this] {
            loading_screen->Prepare(QtCommon::system->GetAppLoader());
            loading_screen->show();
            render_window->hide();
        },
        Qt::QueuedConnection);

    connect(
        QtCommon::emu_thread.get(), &EmuThread::ShaderCacheReloadFinished, this,
        [this] {
            loading_screen->OnLoadComplete();
        },
        Qt::QueuedConnection);

    // Update the GUI
    UpdateStatusButtons();
    frontend_return.BeginSession();
    ClearReturnToFrontendFilters();
    ConfigureReturnToFrontendFilters();
    // In the single window the game takes the theme's game surface, or the whole window without one.
    PlaceGameSurface(true);
    if (ui->action_Single_Window_Mode->isChecked()) {
        game_list_placeholder->hide();
    }
    status_bar_update_timer.start(500);
    renderer_status_button->setDisabled(true);
    refresh_button->setDisabled(true);
    SetFPSSuffix();

    if (UISettings::values.hide_mouse || Settings::values.mouse_panning) {
        render_window->installEventFilter(render_window);
        render_window->setAttribute(Qt::WA_Hover, true);
    }

    if (UISettings::values.hide_mouse) {
        mouse_hide_timer.start();
    }

    render_window->InitializeCamera();

    std::string title_name;
    std::string title_version;
    const auto res = QtCommon::system->GetGameName(title_name);

    const auto metadata = [title_id] {
        const FileSys::PatchManager pm(title_id, QtCommon::system->GetFileSystemController(),
                                       QtCommon::system->GetContentProvider());
        return pm.GetControlMetadata();
    }();
    if (metadata.first != nullptr) {
        title_version = metadata.first->GetVersionString();
        title_name = metadata.first->GetApplicationName();
    }
    if (res != Loader::ResultStatus::Success || title_name.empty()) {
        title_name = Common::FS::PathToUTF8String(
            std::filesystem::path{Common::U16StringFromBuffer(filename.utf16(), filename.size())}
                .filename());
    }
    const bool is_64bit = QtCommon::system->Kernel().ApplicationProcess()->Is64Bit();
    const auto instruction_set_suffix = is_64bit ? tr("(64-bit)") : tr("(32-bit)");
    title_name = tr("%1 %2", "%1 is the title name. %2 indicates if the title is 64-bit or 32-bit")
                     .arg(QString::fromStdString(title_name), instruction_set_suffix)
                     .toStdString();
    LOG_INFO(Frontend, "Booting game: {:016X} | {} | {}", title_id, title_name, title_version);
    const auto gpu_vendor = QtCommon::system->GPU().Renderer().GetDeviceVendor();
    UpdateWindowTitle(title_name, title_version, gpu_vendor);
    theme_game_title = QString::fromStdString(title_name);
    theme_game_started = std::chrono::steady_clock::now();

    loading_screen->Prepare(QtCommon::system->GetAppLoader());
    loading_screen->show();

    emulation_running = true;
    if (ui->action_Fullscreen->isChecked()) {
        ShowFullscreen();
    }
    OnStartGame();
}

void MainWindow::BootGameFromList(const QString& filename, u64 program_id,
                                  StartGameType with_config) {
    auto params = ApplicationAppletParameters();
    params.program_id = program_id;
    BootGame(filename, params, with_config);
    if (!emulation_running) {
        game_list->RestoreAfterLaunch();
    }
}

bool MainWindow::OnShutdownBegin() {
    if (!emulation_running) {
        return false;
    }

    if (ui->action_Fullscreen->isChecked()) {
        HideFullscreen();
    }

    AllowOSSleep();

    // Disable unlimited frame rate and turbo/slow modes
    Settings::values.use_speed_limit.SetValue(true);
    Settings::values.current_speed_mode = Settings::SpeedMode::Standard;

    if (QtCommon::system->IsShuttingDown()) {
        return false;
    }

    if (perf_overlay) {
        perf_overlay->hide();
        perf_overlay->deleteLater();
        perf_overlay = nullptr;
    }
    if (policies_overlay) {
        policies_overlay->hide();
        policies_overlay->deleteLater();
        policies_overlay = nullptr;
    }

    frontend_return.BeginStopping();
    ++frontend_return_menu_gen;
    if (frontend_return_menu) {
        frontend_return_menu->close();
        frontend_return_menu.clear();
    }
    QtCommon::system->SetShuttingDown(true);
    discord_rpc->Pause();

    RequestGameExit();
    QtCommon::emu_thread->disconnect();
    QtCommon::emu_thread->SetRunning(true);

    connect(QtCommon::emu_thread.get(), &QThread::finished, this, &MainWindow::OnEmulationStopped);
    emit EmulationStopping();

    int shutdown_time = 1000;

    if (QtCommon::system->DebuggerEnabled()) {
        shutdown_time = 0;
    } else if (QtCommon::system->GetExitLocked()) {
        shutdown_time = 5000;
    }

    shutdown_timer.setSingleShot(true);
    shutdown_timer.start(shutdown_time);
    connect(&shutdown_timer, &QTimer::timeout, this, &MainWindow::OnEmulationStopTimeExpired);

    // Disable everything to prevent anything from being triggered here
    ui->action_Pause->setEnabled(false);
    ui->action_Restart->setEnabled(false);
    ui->action_Stop->setEnabled(false);

    return true;
}

void MainWindow::OnShutdownBeginDialog() {
    shutdown_dialog =
        new OverlayDialog(this, *QtCommon::system, QString{}, tr("Closing software..."), QString{},
                          QString{}, Qt::AlignHCenter | Qt::AlignVCenter);
    shutdown_dialog->open();
}

void MainWindow::OnEmulationStopTimeExpired() {
    if (QtCommon::emu_thread) {
        QtCommon::emu_thread->ForceStop();
    }
}

void MainWindow::OnEmulationStopped() {
    shutdown_timer.stop();
    if (QtCommon::emu_thread) {
        QtCommon::emu_thread->disconnect();
        QtCommon::emu_thread->wait();
        QtCommon::emu_thread.reset();
    }

    if (shutdown_dialog) {
        shutdown_dialog->deleteLater();
        shutdown_dialog = nullptr;
    }

    emulation_running = false;
    ApplyThemeFrame();
    if (frontend_return_menu) {
        frontend_return_menu->close();
        frontend_return_menu.clear();
    }
    frontend_return.EndSession();
    const u64 next_gen = frontend_return.SessionGen();
    if (QtCommon::system) {
        for (const auto id : {Core::HID::NpadIdType::Player1, Core::HID::NpadIdType::Handheld}) {
            if (auto* ctrl = QtCommon::system->HIDCore().GetEmulatedController(id)) {
                ctrl->ReturnFilter().ClearCallback();
                ctrl->ReturnFilter().SetSessionGeneration(next_gen);
            }
        }
    }

    discord_rpc->Update();
    Common::FeralGamemode::Stop();

    // The emulation is stopped, so closing the window or not does not matter anymore
    disconnect(render_window, &GRenderWindow::Closed, this, &MainWindow::OnStopGame);
    theme_game_title.clear();
    shader_cache_loading = false;
    shader_cache_finished_ns.reset();

    // Update the GUI
    UpdateMenuState();

    render_window->hide();
    loading_screen->hide();
    loading_screen->Clear();
    PlaceGameSurface(false);
    OnGameListShowList(!game_list->IsEmpty());
    game_list->ResumeAfterGame();
    game_list->RestoreAfterLaunch();
    tas_label->clear();
    input_subsystem->GetTas()->Stop();
    OnTasStateChanged();
    render_window->FinalizeCamera();

    QtCommon::system->GetFrontendAppletHolder().SetCurrentAppletId(Service::AM::AppletId::None);

    // Enable all controllers
    QtCommon::system->HIDCore().SetSupportedStyleTag({Core::HID::NpadStyleSet::All});

    render_window->removeEventFilter(render_window);
    render_window->setAttribute(Qt::WA_Hover, false);

    UpdateWindowTitle();

    // Disable status bar updates
    status_bar_update_timer.stop();
    shader_building_label->setVisible(false);
    res_scale_label->setVisible(false);
    emu_speed_label->setVisible(false);
    game_fps_label->setVisible(false);
    emu_frametime_label->setVisible(false);
    renderer_status_button->setEnabled(!UISettings::values.has_broken_vulkan);
    refresh_button->setEnabled(true);

    if (!firmware_label->text().isEmpty()) {
        firmware_label->setVisible(true);
    }

    current_game_path.clear();

    // When closing the game, destroy the GLWindow to clear the context after the game is closed
    render_window->ReleaseRenderTarget();

    // Enable game list
    game_list->setEnabled(true);
    game_surface->RestoreTrigger();

    Settings::RestoreGlobalState(QtCommon::system->IsPoweredOn());
    QtCommon::system->HIDCore().ReloadInputDevices();
    UpdateStatusButtons();
}

void MainWindow::ShutdownGame() {
    if (!emulation_running) {
        return;
    }

    // TODO(crueter): make this common as well (frontend_common?)
    play_time_manager->Stop();
    OnShutdownBegin();
    OnEmulationStopTimeExpired();
    OnEmulationStopped();
}

void MainWindow::StoreRecentFile(const QString& filename) {
    UISettings::values.recent_files.prepend(filename);
    UISettings::values.recent_files.removeDuplicates();
    while (UISettings::values.recent_files.size() > max_recent_files_item) {
        UISettings::values.recent_files.removeLast();
    }

    UpdateRecentFiles();
}

void MainWindow::UpdateRecentFiles() {
    const int num_recent_files =
        (std::min)(static_cast<int>(UISettings::values.recent_files.size()), max_recent_files_item);

    for (int i = 0; i < num_recent_files; i++) {
        const QString text = QStringLiteral("&%1. %2").arg(i + 1).arg(
            QFileInfo(UISettings::values.recent_files[i]).fileName());
        actions_recent_files[i]->setText(text);
        actions_recent_files[i]->setData(UISettings::values.recent_files[i]);
        actions_recent_files[i]->setToolTip(UISettings::values.recent_files[i]);
        actions_recent_files[i]->setVisible(true);
    }

    for (int j = num_recent_files; j < max_recent_files_item; ++j) {
        actions_recent_files[j]->setVisible(false);
    }

    // Enable the recent files menu if the list isn't empty
    ui->menu_recent_files->setEnabled(num_recent_files != 0);
}

// TODO(crueter): Common profile selector
void MainWindow::OnGameListOpenFolder(u64 program_id, GameListOpenTarget target,
                                      const std::string& game_path) {
    std::filesystem::path path;
    QString open_target;

    const auto [user_save_size, device_save_size] = [&game_path, &program_id] {
        const FileSys::PatchManager pm{program_id, QtCommon::system->GetFileSystemController(),
                                       QtCommon::system->GetContentProvider()};
        const auto control = pm.GetControlMetadata().first;
        if (control != nullptr) {
            return std::make_pair(control->GetDefaultNormalSaveSize(),
                                  control->GetDeviceSaveDataSize());
        } else {
            const auto file = Core::GetGameFileFromPath(QtCommon::vfs, game_path);
            const auto loader = Loader::GetLoader(*QtCommon::system, file);

            FileSys::NACP nacp{};
            loader->ReadControlData(nacp);
            return std::make_pair(nacp.GetDefaultNormalSaveSize(), nacp.GetDeviceSaveDataSize());
        }
    }();

    const bool has_user_save{user_save_size > 0};
    const bool has_device_save{device_save_size > 0};

    ASSERT_MSG(has_user_save != has_device_save, "Game uses both user and device savedata?");

    switch (target) {
    case GameListOpenTarget::SaveData: {
        open_target = tr("Save Data");
        const auto save_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir);
        auto vfs_save_dir = QtCommon::vfs->OpenDirectory(Common::FS::PathToUTF8String(save_dir),
                                                         FileSys::OpenMode::Read);

        if (has_user_save) {
            // User save data
            const auto user_id = GetProfileID();
            assert(user_id);

            const auto user_save_data_path = FileSys::SaveDataFactory::GetFullPath(
                {}, vfs_save_dir, FileSys::SaveDataSpaceId::User, FileSys::SaveDataType::Account,
                program_id, user_id->AsU128(), 0);

            path = Common::FS::ConcatPathSafe(save_dir, user_save_data_path);
        } else {
            // Device save data
            const auto device_save_data_path = FileSys::SaveDataFactory::GetFullPath(
                {}, vfs_save_dir, FileSys::SaveDataSpaceId::User, FileSys::SaveDataType::Account,
                program_id, {}, 0);

            path = Common::FS::ConcatPathSafe(save_dir, device_save_data_path);
        }

        if (!Common::FS::CreateDirs(path)) {
            LOG_ERROR(Frontend, "Unable to create the directories for save data");
        }

        break;
    }
    case GameListOpenTarget::ModData: {
        open_target = tr("Mod Data");
        path = Common::FS::GetEdenPath(Common::FS::EdenPath::LoadDir) /
               fmt::format("{:016X}", program_id);
        break;
    }
    default:
        UNIMPLEMENTED();
        break;
    }

    const QString qpath = QString::fromStdString(Common::FS::PathToUTF8String(path));
    const QDir dir(qpath);
    if (!dir.exists()) {
        QMessageBox::warning(this, tr("Error Opening %1 Folder").arg(open_target),
                             tr("Folder does not exist!"));
        return;
    }
    LOG_INFO(Frontend, "Opening {} path for program_id={:016x}", open_target.toStdString(),
             program_id);
    QDesktopServices::openUrl(QUrl::fromLocalFile(qpath));
}

static bool RomFSRawCopy(size_t total_size, size_t& read_size, QProgressDialog& dialog,
                         const FileSys::VirtualDir& src, const FileSys::VirtualDir& dest,
                         bool full) {
    if (src == nullptr || dest == nullptr || !src->IsReadable() || !dest->IsWritable())
        return false;
    if (dialog.wasCanceled())
        return false;

    std::vector<u8> buffer(CopyBufferSize);
    auto last_timestamp = std::chrono::steady_clock::now();

    const auto QtRawCopy = [&](const FileSys::VirtualFile& src_file,
                               const FileSys::VirtualFile& dest_file) {
        if (src_file == nullptr || dest_file == nullptr) {
            return false;
        }
        if (!dest_file->Resize(src_file->GetSize())) {
            return false;
        }

        for (std::size_t i = 0; i < src_file->GetSize(); i += buffer.size()) {
            if (dialog.wasCanceled()) {
                dest_file->Resize(0);
                return false;
            }

            using namespace std::literals::chrono_literals;
            const auto new_timestamp = std::chrono::steady_clock::now();

            if ((new_timestamp - last_timestamp) > 33ms) {
                last_timestamp = new_timestamp;
                dialog.setValue(
                    static_cast<int>((std::min)(read_size, total_size) * 100 / total_size));
                QCoreApplication::processEvents();
            }

            const auto read = src_file->Read(buffer.data(), buffer.size(), i);
            dest_file->Write(buffer.data(), read, i);

            read_size += read;
        }

        return true;
    };

    if (full) {
        for (const auto& file : src->GetFiles()) {
            const auto out = VfsDirectoryCreateFileWrapper(dest, file->GetName());
            if (!QtRawCopy(file, out))
                return false;
        }
    }

    for (const auto& dir : src->GetSubdirectories()) {
        const auto out = dest->CreateSubdirectory(dir->GetName());
        if (!RomFSRawCopy(total_size, read_size, dialog, dir, out, full))
            return false;
    }

    return true;
}

// TODO(crueter): All this can be transfered to qt_common
// Aldoe I need to decide re: message boxes for QML
// translations_common? strings_common? qt_strings? who knows
void MainWindow::OnGameListRemoveInstalledEntry(u64 program_id,
                                                QtCommon::Game::InstalledEntryType type) {
    const QString entry_question = [type] {
        switch (type) {
        case QtCommon::Game::InstalledEntryType::Game:
            return tr("Remove Installed Game Contents?");
        case QtCommon::Game::InstalledEntryType::Update:
            return tr("Remove Installed Game Update?");
        case QtCommon::Game::InstalledEntryType::AddOnContent:
            return tr("Remove Installed Game DLC?");
        default:
            return QStringLiteral("Remove Installed Game <Invalid Type>?");
        }
    }();

    if (!question(this, tr("Remove Entry"), entry_question, QMessageBox::Yes | QMessageBox::No,
                  QMessageBox::No)) {
        return;
    }

    // TODO(crueter): move this to QtCommon (populate async?)
    switch (type) {
    case QtCommon::Game::InstalledEntryType::Game:
        QtCommon::Game::RemoveBaseContent(program_id, type);
        [[fallthrough]];
    case QtCommon::Game::InstalledEntryType::Update:
        QtCommon::Game::RemoveUpdateContent(program_id, type);
        if (type != QtCommon::Game::InstalledEntryType::Game) {
            break;
        }
        [[fallthrough]];
    case QtCommon::Game::InstalledEntryType::AddOnContent:
        QtCommon::Game::RemoveAddOnContent(program_id, type);
        break;
    }
    Common::FS::RemoveDirRecursively(Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) /
                                     "game_list");
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

void MainWindow::OnGameListRemoveFile(u64 program_id, QtCommon::Game::GameListRemoveTarget target,
                                      const std::string& game_path) {
    const QString question = [target] {
        switch (target) {
        case QtCommon::Game::GameListRemoveTarget::GlShaderCache:
            return tr("Delete OpenGL Transferable Shader Cache?");
        case QtCommon::Game::GameListRemoveTarget::VkShaderCache:
            return tr("Delete Vulkan Transferable Shader Cache?");
        case QtCommon::Game::GameListRemoveTarget::AllShaderCache:
            return tr("Delete All Transferable Shader Caches?");
        case QtCommon::Game::GameListRemoveTarget::CustomConfiguration:
            return tr("Remove Custom Game Configuration?");
        case QtCommon::Game::GameListRemoveTarget::CacheStorage:
            return tr("Remove Cache Storage?");
        default:
            return QString{};
        }
    }();

    if (!MainWindow::question(this, tr("Remove File"), question, QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No)) {
        return;
    }

    switch (target) {
    case QtCommon::Game::GameListRemoveTarget::VkShaderCache:
        QtCommon::Game::RemoveVulkanDriverPipelineCache(program_id);
        [[fallthrough]];
    case QtCommon::Game::GameListRemoveTarget::GlShaderCache:
        QtCommon::Game::RemoveTransferableShaderCache(program_id, target);
        break;
    case QtCommon::Game::GameListRemoveTarget::AllShaderCache:
        QtCommon::Game::RemoveAllTransferableShaderCaches(program_id);
        break;
    case QtCommon::Game::GameListRemoveTarget::CustomConfiguration:
        QtCommon::Game::RemoveCustomConfiguration(program_id, game_path);
        break;
    case QtCommon::Game::GameListRemoveTarget::CacheStorage:
        QtCommon::Game::RemoveCacheStorage(program_id);
        break;
    }
}

void MainWindow::OnGameListSetPlayTime(u64 program_id) {
    const u64 current_play_time = play_time_manager->GetPlayTime(program_id);

    SetPlayTimeDialog dialog(this, current_play_time);

    if (dialog.exec() == QDialog::Accepted) {
        const u64 total_seconds = dialog.GetTotalSeconds();
        play_time_manager->SetPlayTime(program_id, total_seconds);
        game_list->PopulateAsync(UISettings::values.game_dirs);
    }
}

void MainWindow::OnGameListRemovePlayTimeData(u64 program_id) {
    if (QMessageBox::question(this, tr("Remove Play Time Data"), tr("Reset play time?"),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    play_time_manager->ResetProgramPlayTime(program_id);
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

void MainWindow::OnGameListDumpRomFS(u64 program_id, const std::string& game_path,
                                     DumpRomFSTarget target) {
    const auto failed = [this] {
        QMessageBox::warning(this, tr("RomFS Extraction Failed!"),
                             tr("There was an error copying the RomFS files or the user "
                                "cancelled the operation."));
    };

    const auto loader = Loader::GetLoader(
        *QtCommon::system, QtCommon::vfs->OpenFile(game_path, FileSys::OpenMode::Read));
    if (loader == nullptr) {
        failed();
        return;
    }

    FileSys::VirtualFile packed_update_raw{};
    loader->ReadUpdateRaw(packed_update_raw);

    const auto& installed = QtCommon::system->GetContentProvider();

    u64 title_id{};
    u8 raw_type{};
    if (!SelectRomFSDumpTarget(installed, program_id, &title_id, &raw_type)) {
        failed();
        return;
    }

    const auto type = static_cast<FileSys::ContentRecordType>(raw_type);
    const auto base_nca = installed.GetEntry(title_id, type);
    if (!base_nca) {
        failed();
        return;
    }

    const FileSys::NCA update_nca{packed_update_raw, nullptr};
    if (type != FileSys::ContentRecordType::Program ||
        update_nca.GetStatus() != Loader::ResultStatus::ErrorMissingBKTRBaseRomFS ||
        update_nca.GetTitleId() != FileSys::GetUpdateTitleID(title_id)) {
        packed_update_raw = {};
    }

    const auto base_romfs = base_nca->GetRomFS();
    const auto dump_dir =
        target == DumpRomFSTarget::Normal
            ? Common::FS::GetEdenPath(Common::FS::EdenPath::DumpDir)
            : Common::FS::GetEdenPath(Common::FS::EdenPath::SDMCDir) / "atmosphere" / "contents";
    const auto romfs_dir = fmt::format("{:016X}/romfs", title_id);

    const auto path = Common::FS::PathToUTF8String(dump_dir / romfs_dir);

    const FileSys::PatchManager pm{title_id, QtCommon::system->GetFileSystemController(),
                                   installed};
    auto romfs = pm.PatchRomFS(base_nca.get(), base_romfs, type, packed_update_raw, false);

    const auto out = VfsFilesystemCreateDirectoryWrapper(path, FileSys::OpenMode::ReadWrite);

    if (out == nullptr) {
        failed();
        QtCommon::vfs->DeleteDirectory(path);
        return;
    }

    bool ok = false;
    const QStringList selections{tr("Full"), tr("Skeleton")};
    const auto res = QInputDialog::getItem(
        this, tr("Select RomFS Dump Mode"),
        tr("Please select the how you would like the RomFS dumped.<br>Full will copy all of the "
           "files into the new directory while <br>skeleton will only create the directory "
           "structure."),
        selections, 0, false, &ok);
    if (!ok) {
        failed();
        QtCommon::vfs->DeleteDirectory(path);
        return;
    }

    const auto extracted = FileSys::ExtractRomFS(romfs);
    if (extracted == nullptr) {
        failed();
        return;
    }

    const auto full = res == selections.constFirst();

    // The expected required space is the size of the RomFS + 1 GiB
    const auto minimum_free_space = romfs->GetSize() + 0x40000000;

    if (full && Common::FS::GetFreeSpaceSize(path) < minimum_free_space) {
        QMessageBox::warning(this, tr("RomFS Extraction Failed!"),
                             tr("There is not enough free space at %1 to extract the RomFS. Please "
                                "free up space or select a different dump directory at "
                                "Emulation > Configure > System > Filesystem > Dump Root")
                                 .arg(QString::fromStdString(path)));
        return;
    }

    QProgressDialog progress(tr("Extracting RomFS..."), tr("Cancel"), 0, 100, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(100);
    progress.setAutoClose(false);
    progress.setAutoReset(false);

    size_t read_size = 0;

    if (RomFSRawCopy(romfs->GetSize(), read_size, progress, extracted, out, full)) {
        progress.close();
        QMessageBox::information(this, tr("RomFS Extraction Succeeded!"),
                                 tr("The operation completed successfully."));
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(path)));
    } else {
        progress.close();
        failed();
        QtCommon::vfs->DeleteDirectory(path);
    }
}

// END
void MainWindow::OnGameListVerifyIntegrity(const std::string& game_path) {
    QtCommon::Content::VerifyGameContents(game_path);
}

void MainWindow::OnGameListCopyTID(u64 program_id) {
    QClipboard* clipboard = QGuiApplication::clipboard();
    clipboard->setText(QString::fromStdString(fmt::format("{:016X}", program_id)));
}

void MainWindow::OnGameListCreateShortcut(u64 program_id, const std::string& game_path,
                                          const QtCommon::Game::ShortcutTarget target) {
    // Create shortcu
    std::string arguments = fmt::format("-g \"{:s}\"", game_path);

    QtCommon::Game::CreateShortcut(game_path, program_id, "", target, arguments, true);
}

void MainWindow::OnGameListOpenDirectory(const QString& directory) {
    // TODO(crueter): QtCommon
    std::filesystem::path fs_path;
    if (directory == QStringLiteral("SDMC")) {
        fs_path =
            Common::FS::GetEdenPath(Common::FS::EdenPath::SDMCDir) / "Nintendo/Contents/registered";
    } else if (directory == QStringLiteral("UserNAND")) {
        fs_path =
            Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) / "user/Contents/registered";
    } else if (directory == QStringLiteral("SysNAND")) {
        fs_path =
            Common::FS::GetEdenPath(Common::FS::EdenPath::NANDDir) / "system/Contents/registered";
    } else {
        fs_path = directory.toStdString();
    }

    const auto qt_path = QString::fromStdString(Common::FS::PathToUTF8String(fs_path));

    if (!Common::FS::IsDir(fs_path)) {
        QMessageBox::critical(this, tr("Error Opening %1").arg(qt_path),
                              tr("Folder does not exist!"));
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(qt_path));
}

void MainWindow::OnGameListAddDirectory() {
    const QString dir_path = QFileDialog::getExistingDirectory(this, tr("Select Directory"));
    if (dir_path.isEmpty()) {
        return;
    }

    UISettings::GameDir game_dir{dir_path.toStdString(), false, true};
    if (!UISettings::values.game_dirs.contains(game_dir)) {
        UISettings::values.game_dirs.append(game_dir);
        game_list->PopulateAsync(UISettings::values.game_dirs);
    } else {
        LOG_WARNING(Frontend, "Selected directory is already in the game list");
    }

    OnSaveConfig();
}

void MainWindow::OnGameListShowList(bool show) {
    if (emulation_running && ui->action_Single_Window_Mode->isChecked())
        return;
    LibrarySurface()->setVisible(show);
    game_list_placeholder->setVisible(!show);
};

void MainWindow::OnGameListEditMetadata(const std::string& file, u64 program_id) {
    const auto config_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir);
    MetadataDialog dialog(file, program_id, config_dir, config_dir / "media", this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    // The model has no per-entry refresh: a "this ID" edit can change several entries, so the
    // whole list is rescanned (the worker reads the metadata files on every entry it builds).
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

void MainWindow::OnGameListOpenPerGameProperties(const std::string& file, u64 program_id) {
    const auto v_file = Core::GetGameFileFromPath(QtCommon::vfs, file);
    if (!v_file) {
        QMessageBox::information(this, tr("Properties"),
                                 tr("The game properties could not be loaded."));
        return;
    }

    // The catalog already identifies the configuration, even if the loader is unavailable.
    u64 title_id = program_id;
    if (title_id == 0) {
        const auto loader = Loader::GetLoader(*QtCommon::system, v_file);
        u64 loaded_id{};
        if (loader && loader->ReadProgramId(loaded_id) == Loader::ResultStatus::Success) {
            title_id = loaded_id;
        }
    }

    OpenPerGameConfiguration(title_id, file);
}

void MainWindow::OnLinkToRyujinx(const u64& program_id) {
    namespace fs = std::filesystem;

    fs::path ryu_dir;

    // find an existing Ryujinx linked path in config.ini; if it exists, use it as a "hint"
    // If it's not defined in config.ini, use default
    const fs::path existing_path =
        UISettings::values.ryujinx_link_paths
            .value(program_id, QDir(Common::FS::GetLegacyPath(Common::FS::RyujinxDir)))
            .filesystemAbsolutePath();

    // this function also prompts the user to manually specify a portable location
    ryu_dir = QtCommon::FS::GetRyujinxSavePath(existing_path, program_id);

    if (ryu_dir.empty())
        return;

    const std::string user_id = GetProfileIDString();
    if (user_id.empty())
        return;

    const std::string hex_program = fmt::format("{:016X}", program_id);

    const fs::path eden_dir = FrontendCommon::DataManager::GetDataDir(
                                  FrontendCommon::DataManager::DataDir::Saves, user_id) /
                              hex_program;

    // CheckUnlink basically just checks to see if one or both are linked, and prompts the user to
    // unlink if this is the case.
    // If it returns false, neither dir is linked so it's fine to continue
    if (!QtCommon::FS::CheckUnlink(eden_dir, ryu_dir)) {
        RyujinxDialog dialog(eden_dir, ryu_dir, this);
        if (dialog.exec() == QDialog::Accepted) {
            UISettings::values.ryujinx_link_paths.insert(
                program_id,
                QString::fromStdString(Common::FS::GetRyuPathFromSavePath(ryu_dir).string()));
        }
    } else {
        UISettings::values.ryujinx_link_paths.remove(program_id);
    }

    config->SaveAllValues();
}

void MainWindow::OnMenuLoadFile() {
    if (is_load_file_select_active) {
        return;
    }

    is_load_file_select_active = true;
    const QString extensions =
        QStringLiteral("*.")
            .append(QtCommon::supported_file_extensions.join(QStringLiteral(" *.")))
            .append(QStringLiteral(" main"));
    const QString file_filter = tr("Switch Executable (%1);;All Files (*.*)",
                                   "%1 is an identifier for the Switch executable file extensions.")
                                    .arg(extensions);
    const QString filename = QFileDialog::getOpenFileName(
        this, tr("Load File"), QString::fromStdString(UISettings::values.roms_path), file_filter);
    is_load_file_select_active = false;

    if (filename.isEmpty()) {
        return;
    }

    UISettings::values.roms_path = QFileInfo(filename).path().toStdString();
    BootGame(filename, ApplicationAppletParameters());
}

void MainWindow::OnMenuLoadFolder() {
    const QString dir_path =
        QFileDialog::getExistingDirectory(this, tr("Open Extracted ROM Directory"));

    if (dir_path.isNull()) {
        return;
    }

    const QDir dir{dir_path};
    const QStringList matching_main = dir.entryList({QStringLiteral("main")}, QDir::Files);
    if (matching_main.size() == 1) {
        BootGame(dir.path() + QDir::separator() + matching_main[0], ApplicationAppletParameters());
    } else {
        QMessageBox::warning(this, tr("Invalid Directory Selected"),
                             tr("The directory you have selected does not contain a 'main' file."));
    }
}

void MainWindow::IncrementInstallProgress() {
    install_progress->setValue(install_progress->value() + 1);
}

void MainWindow::OnMenuInstallToNAND() {
    const QString file_filter =
        tr("Installable Switch File (*.nca *.nsp *.nsz *.xci *.xcz);;Nintendo Content Archive "
           "(*.nca);;Nintendo Submission Package (*.nsp *.nsz);;NX Cartridge "
           "Image (*.xci *.xcz)");

    QStringList filenames = QFileDialog::getOpenFileNames(
        this, tr("Install Files"), QString::fromStdString(UISettings::values.roms_path),
        file_filter);

    if (filenames.isEmpty()) {
        return;
    }

    InstallDialog installDialog(this, filenames);
    if (installDialog.exec() == QDialog::Rejected) {
        return;
    }

    const QStringList files = installDialog.GetFiles();

    if (files.isEmpty()) {
        return;
    }

    // Save folder location of the first selected file
    UISettings::values.roms_path = QFileInfo(filenames[0]).path().toStdString();

    int remaining = filenames.size();

    // This would only overflow above 2^51 bytes (2.252 PB)
    int total_size = 0;
    for (const QString& file : files) {
        total_size += static_cast<int>(QFile(file).size() / CopyBufferSize);
    }
    if (total_size < 0) {
        LOG_CRITICAL(Frontend, "Attempting to install too many files, aborting.");
        return;
    }

    QStringList new_files{};         // Newly installed files that do not yet exist in the NAND
    QStringList overwritten_files{}; // Files that overwrote those existing in the NAND
    QStringList failed_files{};      // Files that failed to install due to errors
    bool detected_base_install{};    // Whether a base game was attempted to be installed

    ui->action_Install_File_NAND->setEnabled(false);

    install_progress = new QProgressDialog(QString{}, tr("Cancel"), 0, total_size, this);
    install_progress->setWindowFlags(windowFlags() & ~Qt::WindowMaximizeButtonHint);
    install_progress->setAttribute(Qt::WA_DeleteOnClose, true);
    install_progress->setFixedWidth(installDialog.GetMinimumWidth() + 40);
    install_progress->show();

    for (const QString& file : files) {
        install_progress->setWindowTitle(tr("%n file(s) remaining", "", remaining));
        install_progress->setLabelText(
            tr("Installing file \"%1\"...").arg(QFileInfo(file).fileName()));

        QFuture<ContentManager::InstallResult> future;
        ContentManager::InstallResult result;

        if (file.endsWith(QStringLiteral("nsp"), Qt::CaseInsensitive) ||
            file.endsWith(QStringLiteral("nsz"), Qt::CaseInsensitive) ||
            file.endsWith(QStringLiteral("xci"), Qt::CaseInsensitive) ||
            file.endsWith(QStringLiteral("xcz"), Qt::CaseInsensitive)) {
            const auto progress_callback = [this](size_t size, size_t progress) {
                emit UpdateInstallProgress();
                if (install_progress->wasCanceled()) {
                    return true;
                }
                return false;
            };
            future = QtConcurrent::run([&file, progress_callback] {
                return ContentManager::InstallNSP(*QtCommon::system, *QtCommon::vfs,
                                                  file.toStdString(), progress_callback);
            });

            while (!future.isFinished()) {
                QCoreApplication::processEvents();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }

            result = future.result();

        } else {
            result = InstallNCA(file);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));

        switch (result) {
        case ContentManager::InstallResult::Success:
            new_files.append(QFileInfo(file).fileName());
            break;
        case ContentManager::InstallResult::Overwrite:
            overwritten_files.append(QFileInfo(file).fileName());
            break;
        case ContentManager::InstallResult::Failure:
            failed_files.append(QFileInfo(file).fileName());
            break;
        case ContentManager::InstallResult::BaseInstallAttempted:
            failed_files.append(QFileInfo(file).fileName());
            detected_base_install = true;
            break;
        }

        --remaining;
    }

    install_progress->close();

    if (detected_base_install) {
        QMessageBox::warning(
            this, tr("Install Results"),
            tr("To avoid possible conflicts, we discourage users from installing base games to the "
               "NAND.\nPlease, only use this feature to install updates and DLC."));
    }

    const QString install_results =
        (new_files.isEmpty() ? QString{}
                             : tr("%n file(s) were newly installed\n", "", new_files.size())) +
        (overwritten_files.isEmpty()
             ? QString{}
             : tr("%n file(s) were overwritten\n", "", overwritten_files.size())) +
        (failed_files.isEmpty() ? QString{}
                                : tr("%n file(s) failed to install\n", "", failed_files.size()));

    QMessageBox::information(this, tr("Install Results"), install_results);
    Common::FS::RemoveDirRecursively(Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) /
                                     "game_list");
    game_list->PopulateAsync(UISettings::values.game_dirs);
    ui->action_Install_File_NAND->setEnabled(true);
}

ContentManager::InstallResult MainWindow::InstallNCA(const QString& filename) {
    const QStringList tt_options{tr("System Application"),
                                 tr("System Archive"),
                                 tr("System Application Update"),
                                 tr("Firmware Package (Type A)"),
                                 tr("Firmware Package (Type B)"),
                                 tr("Game"),
                                 tr("Game Update"),
                                 tr("Game DLC"),
                                 tr("Delta Title")};
    bool ok;
    const auto item = QInputDialog::getItem(
        this, tr("Select NCA Install Type..."),
        tr("Please select the type of title you would like to install this NCA as:\n(In "
           "most instances, the default 'Game' is fine.)"),
        tt_options, 5, false, &ok);

    auto index = tt_options.indexOf(item);
    if (!ok || index == -1) {
        QMessageBox::warning(this, tr("Failed to Install"),
                             tr("The title type you selected for the NCA is invalid."));
        return ContentManager::InstallResult::Failure;
    }

    // If index is equal to or past Game, add the jump in TitleType.
    if (index >= 5) {
        index += static_cast<size_t>(FileSys::TitleType::Application) -
                 static_cast<size_t>(FileSys::TitleType::FirmwarePackageB);
    }

    const bool is_application = index >= static_cast<s32>(FileSys::TitleType::Application);
    const auto& fs_controller = QtCommon::system->GetFileSystemController();
    auto* registered_cache = is_application ? fs_controller.GetUserNANDContents()
                                            : fs_controller.GetSystemNANDContents();

    const auto progress_callback = [this](size_t size, size_t progress) {
        emit UpdateInstallProgress();
        if (install_progress->wasCanceled()) {
            return true;
        }
        return false;
    };
    return ContentManager::InstallNCA(*QtCommon::vfs, filename.toStdString(), *registered_cache,
                                      static_cast<FileSys::TitleType>(index), progress_callback);
}

void MainWindow::OnMenuRecentFile() {
    QAction* action = qobject_cast<QAction*>(sender());
    assert(action);

    const QString filename = action->data().toString();
    if (QFileInfo::exists(filename)) {
        BootGame(filename, ApplicationAppletParameters());
    } else {
        // Display an error message and remove the file from the list.
        QMessageBox::information(this, tr("File not found"),
                                 tr("File \"%1\" not found").arg(filename));

        UISettings::values.recent_files.removeOne(filename);
        UpdateRecentFiles();
    }
}

void MainWindow::OnStartGame() {
    PreventOSSleep();

    QtCommon::emu_thread->SetRunning(true);

    UpdateMenuState();
    OnTasStateChanged();

    play_time_manager->SetProgramId(QtCommon::system->GetApplicationProcessProgramID());
    play_time_manager->Start();

    discord_rpc->Update();
    Common::FeralGamemode::Start();
}

void MainWindow::OnRestartGame() {
    if (!QtCommon::system->IsPoweredOn()) {
        return;
    }

    if (ConfirmShutdownGame()) {
        // Make a copy since ShutdownGame edits game_path
        const auto current_game = QString(current_game_path);
        ShutdownGame();
        BootGame(current_game, ApplicationAppletParameters());
    }
}

void MainWindow::OnPauseGame() {
    QtCommon::emu_thread->SetRunning(false);
    play_time_manager->Stop();
    UpdateMenuState();
    AllowOSSleep();
    Common::FeralGamemode::Stop();
}

void MainWindow::OnPauseContinueGame() {
    if (frontend_return.State() == DesktopTheme::FrontendReturnState::InFrontendMenu) {
        LeaveFrontendMenu(true);
        return;
    }
    if (emulation_running && frontend_return.AllowsPauseToggle()) {
        if (QtCommon::emu_thread->IsRunning()) {
            OnPauseGame();
        } else {
            OnStartGame();
        }
    }
}

void MainWindow::ConfigureReturnToFrontendFilters() {
    if (!QtCommon::system) {
        return;
    }
    const u64 gen = frontend_return.SessionGen();
    const auto alive = return_filter_alive;
    const QPointer<MainWindow> self(this);
    for (const auto id : {Core::HID::NpadIdType::Player1, Core::HID::NpadIdType::Handheld}) {
        auto* controller = QtCommon::system->HIDCore().GetEmulatedController(id);
        if (controller == nullptr) {
            continue;
        }
        const auto* shortcut =
            hotkey_registry.GetControllerHotkey("Main Window", "Return to Frontend", controller);
        const auto seq = shortcut != nullptr ? shortcut->ButtonSequence() : ControllerButtonSequence{};
        controller->ReturnFilter().Configure(
            {.npad = seq.npad.raw, .home = seq.home.raw, .capture = seq.capture.raw}, gen,
            [self, alive](u64 event_gen) {
                if (!alive || !alive->load(std::memory_order_acquire)) {
                    return;
                }
                if (auto* app = QCoreApplication::instance()) {
                    QMetaObject::invokeMethod(
                        app,
                        [self, alive, event_gen] {
                            if (alive->load(std::memory_order_acquire) && self) {
                                self->EnterFrontendMenu(event_gen);
                            }
                        },
                        Qt::QueuedConnection);
                }
            });
    }
}

void MainWindow::ClearReturnToFrontendFilters() {
    if (!QtCommon::system) {
        return;
    }
    for (const auto id : {Core::HID::NpadIdType::Player1, Core::HID::NpadIdType::Handheld}) {
        if (auto* ctrl = QtCommon::system->HIDCore().GetEmulatedController(id)) {
            ctrl->ReturnFilter().ClearCallback();
        }
    }
}

void MainWindow::EnterFrontendMenu(u64 session_gen) {
    if (!emulation_running || !QtCommon::emu_thread) {
        return;
    }
    if (!frontend_return.TryEnterMenu(session_gen, QtCommon::emu_thread->IsRunning(),
                                      ui->action_Fullscreen->isChecked(),
                                      ui->action_Single_Window_Mode->isChecked())) {
        return;
    }
    if (QtCommon::system) {
        for (const auto id : {Core::HID::NpadIdType::Player1, Core::HID::NpadIdType::Handheld}) {
            if (auto* ctrl = QtCommon::system->HIDCore().GetEmulatedController(id)) {
                ctrl->ReturnFilter().LockForMenu();
            }
        }
    }
    if (controller_router != nullptr) {
        controller_router->StopRepeat();
    }
    if (frontend_return.PausedByReturn()) {
        OnPauseGame();
    }
    if (frontend_return.WasFullscreen()) {
        ui->action_Fullscreen->setChecked(false);
        ToggleFullscreen();
    }
    if (!frontend_return.SingleWindow()) {
        show();
        raise();
    }
    activateWindow();
    ShowFrontendReturnMenu();
}

void MainWindow::ShowFrontendReturnMenu() {
    if (frontend_return.State() != DesktopTheme::FrontendReturnState::InFrontendMenu) {
        return;
    }
    if (frontend_return_menu) {
        ++frontend_return_menu_gen;
        frontend_return_menu->close();
    }
    const u64 menu_gen = ++frontend_return_menu_gen;
    const u64 session_gen = frontend_return.SessionGen();
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("frontendReturnMenu"));
    frontend_return_menu = menu;

    auto handled = std::make_shared<bool>(false);

    menu->addAction(tr("Continue"), this, [this, handled] {
        *handled = true;
        LeaveFrontendMenu(true);
    });
    menu->addAction(tr("Settings"), this, [this, handled] {
        *handled = true;
        OnConfigure();
        if (frontend_return.State() == DesktopTheme::FrontendReturnState::InFrontendMenu) {
            ShowFrontendReturnMenu();
        }
    });
    menu->addAction(tr("Stop Game"), this, [this, handled] {
        *handled = true;
        OnStopGame();
        if (emulation_running &&
            frontend_return.State() == DesktopTheme::FrontendReturnState::InFrontendMenu) {
            ShowFrontendReturnMenu();
        }
    });
    connect(menu, &QMenu::aboutToHide, this, [this, handled, menu_gen, session_gen] {
        QTimer::singleShot(0, this, [this, handled, menu_gen, session_gen] {
            if (*handled || session_gen != frontend_return.SessionGen() ||
                menu_gen != frontend_return_menu_gen ||
                frontend_return.State() != DesktopTheme::FrontendReturnState::InFrontendMenu ||
                QApplication::activeModalWidget() != nullptr) {
                return;
            }
            LeaveFrontendMenu(true);
        });
    });

    menu->popup(mapToGlobal(rect().center()));
    menu->setFocus();
}

void MainWindow::LeaveFrontendMenu(bool resume) {
    const auto leave = frontend_return.LeaveMenu(resume);
    if (!leave.transitioned) {
        return;
    }
    ++frontend_return_menu_gen;
    if (frontend_return_menu) {
        frontend_return_menu->close();
        frontend_return_menu.clear();
    }
    if (leave.restore_fullscreen && emulation_running && !ui->action_Fullscreen->isChecked()) {
        ui->action_Fullscreen->setChecked(true);
        ToggleFullscreen();
    }
    if (render_window != nullptr) {
        render_window->activateWindow();
        render_window->setFocus();
    }
    if (QtCommon::system) {
        for (const auto id : {Core::HID::NpadIdType::Player1, Core::HID::NpadIdType::Handheld}) {
            if (auto* ctrl = QtCommon::system->HIDCore().GetEmulatedController(id)) {
                ctrl->ReturnFilter().ArmReleaseGuard();
            }
        }
    }
    if (leave.should_resume && emulation_running && QtCommon::emu_thread &&
        !QtCommon::emu_thread->IsRunning()) {
        OnStartGame();
    }
}

void MainWindow::OnStopGame() {
    if (ConfirmShutdownGame()) {
        play_time_manager->Stop();
        // Update game list to show new play time
        game_list->PopulateAsync(UISettings::values.game_dirs);
        if (OnShutdownBegin()) {
            OnShutdownBeginDialog();
        } else {
            OnEmulationStopped();
        }
    }
}

bool MainWindow::ConfirmShutdownGame() {
    if (UISettings::values.confirm_before_stopping.GetValue() == ConfirmStop::Ask_Always) {
        if (QtCommon::system->GetExitLocked()) {
            if (!ConfirmForceLockedExit()) {
                return false;
            }
        } else {
            if (!ConfirmChangeGame()) {
                return false;
            }
        }
    } else {
        if (UISettings::values.confirm_before_stopping.GetValue() ==
                ConfirmStop::Ask_Based_On_Game &&
            QtCommon::system->GetExitLocked()) {
            if (!ConfirmForceLockedExit()) {
                return false;
            }
        }
    }
    return true;
}

void MainWindow::OnLoadComplete() {
    loading_screen->OnLoadComplete();

    perf_overlay = new PerformanceOverlay(this, render_window);

    connect(perf_overlay, &PerformanceOverlay::closed, perf_overlay, [this]() {
        if (perf_overlay != nullptr && perf_overlay->isWindow()) {
            ui->action_Show_Performance_Overlay->setChecked(false);
        }
    });
    // A drop keeps the offset for the active overlay package (overlay_positions).
    connect(perf_overlay, &PerformanceOverlay::dragged, this, [this](QPoint offset) {
        std::vector<std::string> problems;
        auto positions = DesktopTheme::ParseOverlayPositions(
            UISettings::values.overlay_positions.GetValue(), problems);
        auto& position = positions[theme_host->Current().overlay_id];
        position.offset = DesktopTheme::OverlayPoint{offset.x(), offset.y()};
        UISettings::values.overlay_positions = DesktopTheme::FormatOverlayPositions(positions);
    });

    policies_overlay = new PoliciesOverlay(this, render_window);
    // Styled before they show, so the first frame already has the theme.
    PushOverlayTheme();
    PlacePerformanceOverlay();
    policies_overlay->setVisible(ui->action_Show_Policies_Overlay->isChecked());
}

void MainWindow::OnExecuteProgram(std::size_t program_index) {
    const u64 previous_program_id = QtCommon::system->GetApplicationProcessProgramID();

    const auto current_path =
        QString::fromStdString(QtCommon::system->GetCurrentApplicationFilePath());

    LOG_INFO(Frontend, "ExecuteProgram requested, program_index={} previous_program_id={:016X}",
             program_index, previous_program_id);

    ShutdownGame();

    auto params = ApplicationAppletParameters();
    params.program_index = static_cast<s32>(program_index);
    params.launch_type = Service::AM::LaunchType::ApplicationInitiated;

    if (previous_program_id > static_cast<u64>(Service::AM::AppletProgramId::MaxProgramId)) {
        params.previous_program_index =
            static_cast<s32>(previous_program_id - FileSys::GetBaseTitleID(previous_program_id));
        params.program_id = previous_program_id;
    }

    const auto filename = current_path.isEmpty() ? last_filename_booted : current_path;

    LOG_DEBUG(Frontend, "ExecuteProgram booting from path: {}", filename.toStdString());

    BootGame(filename, params);
}

void MainWindow::OnExit() {
    ShutdownGame();
}

void MainWindow::OnSaveConfig() {
    QtCommon::system->ApplySettings();
    config->SaveAllValues();
}

void MainWindow::ErrorDisplayDisplayError(QString error_code, QString error_text) {
    error_applet = new OverlayDialog(render_window, *QtCommon::system, error_code, error_text,
                                     QString{}, tr("OK"), Qt::AlignLeft | Qt::AlignVCenter);
    SCOPE_EXIT {
        error_applet->deleteLater();
        error_applet = nullptr;
    };
    error_applet->exec();

    emit ErrorDisplayFinished();
}

void MainWindow::ErrorDisplayRequestExit() {
    if (error_applet) {
        error_applet->reject();
    }
}

void MainWindow::OnMenuReportCompatibility() {
    QtCommon::Frontend::Critical(
        tr("Function Disabled"),
        tr("Compatibility list reporting is currently disabled. Check back later!"));

    // #if defined(ARCHITECTURE_x86_64) && !defined(__APPLE__)
    //     const auto& caps = g_cpu_caps;
    //     const bool has_fma = caps.fma;
    //     const auto processor_count = std::thread::hardware_concurrency();
    //     const bool has_4threads = processor_count == 0 || processor_count >= 4;
    //     const bool has_8gb_ram = Common::GetMemInfo().TotalPhysicalMemory >= 8_GiB;
    //     const bool has_broken_vulkan = UISettings::values.has_broken_vulkan;

    //     if (!has_fma || !has_4threads || !has_8gb_ram || has_broken_vulkan) {
    //         QMessageBox::critical(this, tr("Hardware requirements not met"),
    //                               tr("Your system does not meet the recommended hardware
    //                               requirements. "
    //                                  "Compatibility reporting has been disabled."));
    //         return;
    //     }

    //     if (!Settings::values.eden_token.GetValue().empty() &&
    //         !Settings::values.eden_username.GetValue().empty()) {
    //     } else {
    //         QMessageBox::critical(
    //             this, tr("Missing yuzu Account"),
    //             tr("In order to submit a game compatibility test case, you must set up your web
    //             token "
    //                "and "
    //                "username.<br><br/>To link your eden account, go to Emulation &gt;
    //                Configuration "
    //                "&gt; "
    //                "Web."));
    //     }
    // #else
    //     QMessageBox::critical(this, tr("Hardware requirements not met"),
    //                           tr("Your system does not meet the recommended hardware
    //                           requirements. "
    //                              "Compatibility reporting has been disabled."));
    // #endif
}

void MainWindow::OpenURL(const QUrl& url) {
    const bool open = QDesktopServices::openUrl(url);
    if (!open) {
        QMessageBox::warning(this, tr("Error opening URL"),
                             tr("Unable to open the URL \"%1\".").arg(url.toString()));
    }
}

void MainWindow::OnOpenModsPage() {
    OpenURL(QUrl(QStringLiteral("https://github.com/eden-emulator/yuzu-mod-archive")));
}

void MainWindow::OnOpenUserHandbook() {
    OpenURL(QUrl(QStringLiteral("https://git.eden-emu.dev/eden-emu/eden/src/branch/master/docs/user/README.md")));
}

void MainWindow::ToggleFullscreen() {
    if (!emulation_running) {
        return;
    }
    if (ui->action_Fullscreen->isChecked()) {
        ShowFullscreen();
    } else {
        HideFullscreen();
    }
}

// We're going to return the screen that the given window has the most pixels on
static QScreen* GuessCurrentScreen(QWidget* window) {
    const QList<QScreen*> screens = QGuiApplication::screens();
    return *std::max_element(
        screens.cbegin(), screens.cend(), [window](const QScreen* left, const QScreen* right) {
            const QSize left_size = left->geometry().intersected(window->geometry()).size();
            const QSize right_size = right->geometry().intersected(window->geometry()).size();
            return (left_size.height() * left_size.width()) <
                   (right_size.height() * right_size.width());
        });
}

bool MainWindow::UsingExclusiveFullscreen() {
    return Settings::values.fullscreen_mode.GetValue() == Settings::FullscreenMode::Exclusive ||
           QGuiApplication::platformName() == QStringLiteral("wayland") ||
           QGuiApplication::platformName() == QStringLiteral("wayland-egl");
}

void MainWindow::ShowFullscreen() {
    const auto show_fullscreen = [this](QWidget* window) {
        if (UsingExclusiveFullscreen()) {
            window->showFullScreen();
            return;
        }
        window->hide();
        window->setWindowFlags(window->windowFlags() | Qt::FramelessWindowHint);
        const auto screen_geometry = GuessCurrentScreen(window)->geometry();
        window->setGeometry(screen_geometry.x(), screen_geometry.y(), screen_geometry.width(),
                            screen_geometry.height() + 1);
        window->raise();
        window->showNormal();
    };

    game_fullscreen = true;
    if (ui->action_Single_Window_Mode->isChecked()) {
        UISettings::values.geometry = saveGeometry();
        // Only the game in fullscreen: it leaves the theme's game surface and the composition hides.
        PlaceGameSurface(emulation_running);

        ui->menubar->hide();
        statusBar()->hide();

        show_fullscreen(this);
        const auto sync_fullscreen = [this](const char* phase) {
            if (!game_fullscreen || !ui->action_Single_Window_Mode->isChecked()) {
                return;
            }
            if (QLayout* layout = ui->centralwidget->layout()) {
                layout->activate();
            }
            if (render_window != nullptr) {
                render_window->OnFramebufferSizeChanged();
                const QRect rw = render_window->QWidget::geometry();
                const auto fb = render_window->GetFramebufferLayout();
                LOG_INFO(Frontend,
                         "Fullscreen {} geometry: window={}x{}+{}+{}, render={}x{}+{}+{}, "
                         "fb={}x{} screen={},{}-{},{}",
                         phase, width(), height(), x(), y(), rw.width(), rw.height(), rw.x(),
                         rw.y(), fb.width, fb.height, fb.screen.left, fb.screen.top,
                         fb.screen.right, fb.screen.bottom);
            }
            PlacePerformanceOverlay();
        };
        sync_fullscreen("immediate");
        QTimer::singleShot(0, this, [sync_fullscreen] { sync_fullscreen("settled"); });
    } else {
        UISettings::values.renderwindow_geometry = render_window->saveGeometry();
        show_fullscreen(render_window);
        PlacePerformanceOverlay();
    }
}

void MainWindow::HideFullscreen() {
    game_fullscreen = false;
    if (ui->action_Single_Window_Mode->isChecked()) {
        if (UsingExclusiveFullscreen()) {
            showNormal();
            restoreGeometry(UISettings::values.geometry);
        } else {
            hide();
            setWindowFlags(windowFlags() & ~Qt::FramelessWindowHint);
            restoreGeometry(UISettings::values.geometry);
            raise();
            show();
        }

        const bool show_status = (status_bar_gate == nullptr || !status_bar_gate->HiddenByTheme()) &&
                                 ui->action_Show_Status_Bar->isChecked();
        statusBar()->setVisible(show_status);
        const bool show_menu = toggle_menu_bar_action != nullptr
                                   ? toggle_menu_bar_action->isChecked()
                                   : (theme_host != nullptr ? theme_host->NativeMenuBar() : true);
        ui->menubar->setVisible(show_menu);
        // The composition comes back at the window's restored geometry, the game in its surface.
        PlaceGameSurface(emulation_running);
        const auto sync_windowed = [this] {
            if (game_fullscreen || !ui->action_Single_Window_Mode->isChecked()) {
                return;
            }
            if (QLayout* layout = ui->centralwidget->layout()) {
                layout->activate();
            }
            if (render_window != nullptr) {
                render_window->OnFramebufferSizeChanged();
            }
            PlacePerformanceOverlay();
        };
        sync_windowed();
        QTimer::singleShot(0, this, sync_windowed);
    } else {
        if (UsingExclusiveFullscreen()) {
            render_window->showNormal();
            render_window->restoreGeometry(UISettings::values.renderwindow_geometry);
        } else {
            render_window->hide();
            render_window->setWindowFlags(render_window->windowFlags() & ~Qt::FramelessWindowHint);
            render_window->restoreGeometry(UISettings::values.renderwindow_geometry);
            render_window->raise();
            render_window->show();
        }
        PlacePerformanceOverlay();
    }
}

void MainWindow::ToggleWindowMode() {
    if (ui->action_Single_Window_Mode->isChecked()) {
        // Render in the main window...
        render_window->BackupGeometry();
        // The main layout, or the theme's game surface while a game runs (the composition hides
        // without one).
        PlaceGameSurface(emulation_running);
        render_window->setFocusPolicy(Qt::StrongFocus);
        if (emulation_running) {
            render_window->setVisible(true);
            render_window->setFocus();
        }

    } else {
        // Render in a separate window...
        PlaceGameSurface(emulation_running); // its own window
        render_window->setFocusPolicy(Qt::NoFocus);
        if (emulation_running) {
            render_window->setVisible(true);
            render_window->RestoreGeometry();
            LibrarySurface()->show();
        }
    }
}

void MainWindow::PlaceGameSurface(bool running) {
    if (!game_surface) {
        return;
    }
    QWidget* slot = theme_host != nullptr ? theme_host->GameSlot() : nullptr;
    game_surface_state = {ui->action_Single_Window_Mode->isChecked(), running, game_fullscreen,
                          slot != nullptr};
    if (theme_host != nullptr) {
        theme_host->SetGameRunning(running);
    }
    const auto plan = DesktopTheme::PlanGameSurface(game_surface_state);
    if (game_surface->Apply(plan, slot, LibrarySurface()) > 0) {
        LOG_INFO(Frontend, "Game surface: {} (single window {}, running {}, fullscreen {})",
                 plan.game == DesktopTheme::GameHome::Slot         ? "theme slot"
                 : plan.game == DesktopTheme::GameHome::MainLayout ? "main window"
                                                                   : "own window",
                 game_surface_state.single_window, running, game_fullscreen);
    }
    PlacePerformanceOverlay();
}

void MainWindow::PlacePerformanceOverlay() {
    if (perf_overlay == nullptr) {
        return;
    }
    QWidget* slot = theme_host != nullptr ? theme_host->OverlaySlot() : nullptr;
    // Embedded only while the composition shows; fullscreen and a hidden composition float it again.
    const bool shown = DesktopTheme::PlanGameSurface(game_surface_state).composition !=
                       DesktopTheme::CompositionAction::Hide;
    QWidget* target = shown ? slot : nullptr;
    if (DesktopTheme::PlaceOverlay(*perf_overlay, target, *this, PerformanceOverlay::FloatingFlags())) {
        LOG_INFO(Frontend, "Performance overlay: {}", target != nullptr ? "theme slot" : "floating");
        perf_overlay->Placed();
    } else if (target == nullptr) {
        perf_overlay->Placed();
    }
    // Docked skin overlays stay visible inside their panel; Ctrl+V toggles only the floating overlay
    // so hiding it in fullscreen never leaves the skin's monitor panel blank.
    perf_overlay->setVisible(target != nullptr || ui->action_Show_Performance_Overlay->isChecked());
}

void MainWindow::ResetWindowSize(u32 width, u32 height) {
    const auto aspect_ratio = Layout::EmulationAspectRatio(Settings::values.aspect_ratio.GetValue(),
                                                           float(height) / width);
    if (!ui->action_Single_Window_Mode->isChecked()) {
        render_window->resize(height / aspect_ratio, height);
    } else {
        const bool show_status_bar = ui->action_Show_Status_Bar->isChecked();
        const auto status_bar_height = show_status_bar ? statusBar()->height() : 0;
        const auto menu_bar_height = menuBar()->isVisible() ? menuBar()->height() : 0;
        resize(height / aspect_ratio, height + menu_bar_height + status_bar_height);
    }
}

void MainWindow::ResetWindowSize720() {
    ResetWindowSize(Layout::ScreenUndocked::Width, Layout::ScreenUndocked::Height);
}

void MainWindow::ResetWindowSize900() {
    ResetWindowSize(1600U, 900U);
}

void MainWindow::ResetWindowSize1080() {
    ResetWindowSize(Layout::ScreenDocked::Width, Layout::ScreenDocked::Height);
}

void MainWindow::SetGameListMode(Settings::GameListMode mode) {
    UISettings::values.game_list_mode = mode;
    CheckIconSize();
    if (theme_host != nullptr) {
        // The saved mode picks the collection view of a theme without a saved variant.
        ApplyTheme(false);
    } else {
        game_list->ResetViewMode();
    }
}

void MainWindow::CheckIconSize() {
    // In grid and carousel views without names an entry with no icon shows nothing, so the size
    // "None" (0) falls back to the standard 64.
    if (UISettings::values.game_list_mode.GetValue() != Settings::GameListMode::TreeView &&
        !UISettings::values.show_game_name.GetValue() &&
        UISettings::values.game_icon_size.GetValue() == 0) {
        UISettings::values.game_icon_size.SetValue(64);
    }
}

// The list mode that names the same view as a library variant (the inverse of GameListModeName):
// "grid" and "carousel" are those modes, the base layout and any other variant are the tree.
static Settings::GameListMode GameListModeForVariant(std::string_view variant) {
    if (variant == "grid") {
        return Settings::GameListMode::GridView;
    }
    if (variant == "carousel") {
        return Settings::GameListMode::CarouselView;
    }
    return Settings::GameListMode::TreeView;
}

std::optional<QString> MainWindow::ApplyThemeChoice(const DesktopTheme::ThemeChoice& picked) {
    const auto choice =
        DesktopTheme::ChoiceForMode(picked, GameListModeName(), theme_host->Packages());
    // The overlay layer first: a package that does not resolve leaves everything as it was.
    const auto overlay = DesktopTheme::ResolveOverlayChoice(theme_host->Packages(), choice);
    if (const auto* problem = std::get_if<DesktopTheme::OverlayResolveError>(&overlay)) {
        LOG_ERROR(Frontend, "Theme '{}' not applied: {} {}", problem->package, problem->json_path,
                  problem->message);
        return tr("The theme \"%1\" could not be applied (%2): %3")
            .arg(QString::fromStdString(problem->package),
                 QString::fromStdString(problem->json_path),
                 QString::fromStdString(problem->message));
    }
    const auto previous = theme_host->Current();
    if (DesktopTheme::SameWindowLayers(previous, choice) && previous != choice) {
        // Only the overlay changed: the window keeps its composition.
        if (!theme_host->SetOverlay(choice, true)) {
            return tr("The overlay theme cannot be changed while another theme change runs.");
        }
        overlay_settings = std::get<DesktopTheme::OverlaySettings>(overlay);
        PushOverlayTheme();
        LOG_INFO(Frontend, "Theme applied: {}", DesktopTheme::FormatChoice(choice));
        return std::nullopt;
    }
    const QSize ui_size = ui->centralwidget->size();
    const QSize library_size = game_list->size().isEmpty() ? ui_size : game_list->size();
    if (const auto problem = theme_host->Preview(choice, ui_size, library_size)) {
        theme_host->Cancel();
        LOG_ERROR(Frontend, "Theme '{}' not applied: {} {}", problem->package, problem->json_path,
                  problem->message);
        return tr("The theme \"%1\" could not be applied (%2): %3")
            .arg(QString::fromStdString(problem->package),
                 QString::fromStdString(problem->json_path),
                 QString::fromStdString(problem->message));
    }
    theme_host->Commit();
    overlay_settings = std::get<DesktopTheme::OverlaySettings>(overlay);
    PushOverlayTheme();
    LOG_INFO(Frontend, "Theme applied: {}", DesktopTheme::FormatChoice(choice));
    return std::nullopt;
}

void MainWindow::PopulateThemesMenu() {
    QMenu* menu = ui->menu_View_Themes;
    // clear() deletes only the actions this menu owns; a submenu made by addMenu() is a child QMenu
    // that owns its own action, so it would survive and pile up on every aboutToShow.
    qDeleteAll(menu->findChildren<QMenu*>(Qt::FindDirectChildrenOnly));
    menu->clear();
    const auto& packages = theme_host->Packages();
    const DesktopTheme::ThemeChoice current = theme_host->Current();
    const auto label = [](const std::string& name, const std::string& id) {
        return QString::fromStdString(name.empty() ? id : name);
    };
    const auto apply = [this](const DesktopTheme::ThemeChoice& choice) {
        if (const auto problem = ApplyThemeChoice(choice)) {
            QMessageBox::warning(this, tr("Theme"), *problem);
        }
    };
    const auto add_checked = [](QMenu* parent, QActionGroup* group, const QString& text,
                                bool checked) {
        QAction* action = parent->addAction(text);
        action->setCheckable(true);
        action->setChecked(checked);
        group->addAction(action);
        return action;
    };

    // One submenu per layer, one entry per package that declares it. A package with variants or
    // option groups opens its own submenu with them, in the same tree (user, 2026-11-30): picking one
    // there chooses that package with that setting. A single group without variants is listed flat.
    using OptionMap = std::map<std::string, std::string>;
    const auto add_package = [&](QMenu* layer_menu, QActionGroup* packages_group,
                                 const DesktopTheme::Manifest& package, bool active,
                                 const std::vector<std::string>& variant_names,
                                 const QString& variants_title, const QString& base_variant,
                                 const std::string& active_variant,
                                 const auto& groups,
                                 const OptionMap& active_options,
                                 std::function<DesktopTheme::ThemeChoice()> pick,
                                 std::function<void(DesktopTheme::ThemeChoice, std::string)> apply_variant,
                                 std::function<void(DesktopTheme::ThemeChoice&, const std::string&,
                                                    const std::string&)>
                                     set_option) {
        const QString name = label(package.name, package.id);
        if (variant_names.empty() && groups.empty()) {
            QAction* action = add_checked(layer_menu, packages_group, name, active);
            connect(action, &QAction::triggered, this, [apply, pick] { apply(pick()); });
            return;
        }
        QMenu* package_menu = layer_menu->addMenu(name);
        package_menu->menuAction()->setCheckable(true);
        package_menu->menuAction()->setChecked(active);
        packages_group->addAction(package_menu->menuAction());
        // The current settings of the active package; another package starts on its defaults.
        const auto base = [this, active, pick] { return active ? theme_host->Current() : pick(); };
        const bool flat = variant_names.empty() || groups.empty();
        if (!variant_names.empty()) {
            QMenu* variants_menu = flat ? package_menu : package_menu->addMenu(variants_title);
            auto* variants_group = new QActionGroup(variants_menu);
            for (const auto& variant : variant_names) {
                QAction* action = add_checked(
                    variants_menu, variants_group,
                    variant.empty() ? base_variant : QString::fromStdString(variant),
                    active && active_variant == variant);
                connect(action, &QAction::triggered, this,
                        [base, apply_variant, variant] { apply_variant(base(), variant); });
            }
        }
        for (const auto& group : groups) {
            QMenu* group_menu = flat && groups.size() == 1 ? package_menu
                                                           : package_menu->addMenu(label(group.name, group.id));
            auto* choices_group = new QActionGroup(group_menu);
            const auto it = active_options.find(group.id);
            const std::string& selected = it != active_options.end() ? it->second : group.default_choice;
            for (const auto& option : group.choices) {
                QAction* action = add_checked(group_menu, choices_group, label(option.name, option.id),
                                              active && option.id == selected);
                connect(action, &QAction::triggered, this,
                        [apply, base, set_option, group_id = group.id, option_id = option.id] {
                            DesktopTheme::ThemeChoice choice = base();
                            set_option(choice, group_id, option_id);
                            apply(choice);
                        });
            }
        }
    };
    const auto variant_names_of = [](const auto& variants) {
        std::vector<std::string> names;
        if (!variants.empty()) {
            names.emplace_back(); // the base layout comes first
            for (const auto& [name, unused] : variants) {
                names.push_back(name);
            }
        }
        return names;
    };

    const auto apply_library_variant = [this](DesktopTheme::ThemeChoice choice, std::string name) {
        // The list mode follows, so ChoiceForMode and the code that reads the mode agree
        // with the variant picked here.
        const auto previous_mode = UISettings::values.game_list_mode.GetValue();
        UISettings::values.game_list_mode = GameListModeForVariant(name);
        choice.library_variant = std::move(name);
        if (const auto problem = ApplyThemeChoice(choice)) {
            // The theme kept its old variant, so the list mode goes back with it.
            UISettings::values.game_list_mode = previous_mode;
            QMessageBox::warning(this, tr("Theme"), *problem);
            return;
        }
        CheckIconSize();
    };

    // Unified themes at the top: every package that styles the window or the library. Picking one
    // applies all layers it declares, and shared option groups stay in sync across its layers.
    auto* unified_group = new QActionGroup(menu);
    for (const auto& package : packages) {
        if (!package.ui && !package.library) {
            continue;
        }
        const bool active = (!package.ui || current.ui_id == package.id) &&
                            (!package.library || current.library_id == package.id);
        const auto pick_pkg = [this, id = package.id] {
            return DesktopTheme::PickPackage(theme_host->Current(), id, theme_host->Packages()).choice;
        };
        const auto variants =
            package.library ? variant_names_of(package.library->variants) : std::vector<std::string>{};
        std::vector<DesktopTheme::OptionGroup> unified_options;
        const auto append_unique = [&](const std::vector<DesktopTheme::OptionGroup>& src) {
            for (const auto& g : src) {
                if (std::ranges::none_of(unified_options, [&](const auto& e) { return e.id == g.id; })) {
                    unified_options.push_back(g);
                }
            }
        };
        if (package.ui) {
            append_unique(package.ui->options);
        }
        if (package.library) {
            append_unique(package.library->options);
        }
        OptionMap active_options = current.library_options;
        for (const auto& [k, v] : current.ui_options) {
            active_options[k] = v;
        }
        const QString name = label(package.name, package.id);
        if (variants.empty() && unified_options.empty()) {
            QAction* action = add_checked(menu, unified_group, name, active);
            connect(action, &QAction::triggered, this, [apply, pick_pkg] { apply(pick_pkg()); });
            continue;
        }
        QMenu* package_menu = menu->addMenu(name);
        package_menu->menuAction()->setCheckable(true);
        package_menu->menuAction()->setChecked(active);
        unified_group->addAction(package_menu->menuAction());
        const auto base = [this, active, pick_pkg] { return active ? theme_host->Current() : pick_pkg(); };
        const bool flat = variants.empty() || unified_options.empty();
        if (!active && !(flat && unified_options.size() == 1)) {
            QAction* use_default = package_menu->addAction(tr("Use %1").arg(name));
            connect(use_default, &QAction::triggered, this, [apply, pick_pkg] { apply(pick_pkg()); });
            package_menu->addSeparator();
        }
        if (!variants.empty()) {
            QMenu* variants_menu = flat ? package_menu : package_menu->addMenu(tr("&Layout"));
            auto* variants_group = new QActionGroup(variants_menu);
            for (const auto& variant : variants) {
                QAction* action = add_checked(
                    variants_menu, variants_group,
                    variant.empty() ? tr("Base layout") : QString::fromStdString(variant),
                    active && current.library_variant == variant);
                connect(action, &QAction::triggered, this,
                        [base, apply_library_variant, variant] { apply_library_variant(base(), variant); });
            }
        }
        for (const auto& group : unified_options) {
            QMenu* group_menu = flat && unified_options.size() == 1
                                    ? package_menu
                                    : package_menu->addMenu(label(group.name, group.id));
            auto* choices_group = new QActionGroup(group_menu);
            const auto it = active_options.find(group.id);
            const std::string& selected = it != active_options.end() ? it->second : group.default_choice;
            for (const auto& option : group.choices) {
                QAction* action = add_checked(group_menu, choices_group, label(option.name, option.id),
                                              active && option.id == selected);
                connect(action, &QAction::triggered, this,
                        [this, apply, base, pkg_id = package.id, group_id = group.id,
                         option_id = option.id] {
                            DesktopTheme::ThemeChoice choice = base();
                            DesktopTheme::SyncSharedOption(choice, pkg_id, group_id, option_id,
                                                           theme_host->Packages());
                            apply(choice);
                        });
            }
        }
    }

    menu->addSeparator();

    // Mix layers: independent Interface and Library pickers for combining different packages.
    QMenu* mix_menu = menu->addMenu(tr("&Mix layers"));
    for (const bool library : {false, true}) {
        QMenu* layer_menu = mix_menu->addMenu(library ? tr("&Library") : tr("&Interface"));
        auto* packages_group = new QActionGroup(layer_menu);
        const auto& current_id = library ? current.library_id : current.ui_id;
        for (const auto& package : packages) {
            const auto& layer = library ? package.library : package.ui;
            if (!layer) {
                continue;
            }
            const auto pick = [this, library, id = package.id] {
                DesktopTheme::ThemeChoice choice = theme_host->Current();
                // A newly chosen package starts on its defaults, as in the Configure picker.
                if (library) {
                    choice.library_id = id;
                    choice.library_variant.clear();
                    choice.library_options.clear();
                    return choice;
                }
                // A package's own library and overlay come along with its interface (8.6 item 5).
                const auto picked = DesktopTheme::PickInterface(choice, id, theme_host->Packages());
                if (const auto note = DesktopTheme::JoinedLayersNote(picked); !note.empty()) {
                    LOG_INFO(Frontend, "{}", note);
                }
                return picked.choice;
            };
            add_package(layer_menu, packages_group, package, package.id == current_id,
                        library ? variant_names_of(layer->variants) : std::vector<std::string>{},
                        tr("&Layout"), tr("Base layout"), current.library_variant, layer->options,
                        library ? current.library_options : current.ui_options, pick,
                        apply_library_variant,
                        [library](DesktopTheme::ThemeChoice& choice, const std::string& group,
                                  const std::string& option) {
                            (library ? choice.library_options : choice.ui_options)[group] = option;
                        });
        }
    }

    // Overlay: the packages that declare the layer (with their variants and option groups), then the
    // player's blocks and position for it.
    QMenu* overlay_menu = menu->addMenu(tr("&Overlay"));
    auto* overlay_packages = new QActionGroup(overlay_menu);
    for (const auto& package : packages) {
        if (!package.overlay) {
            continue;
        }
        add_package(
            overlay_menu, overlay_packages, package, package.id == current.overlay_id,
            variant_names_of(package.overlay->variants), tr("&Variant"), tr("Base"),
            current.overlay_variant, package.overlay->options, current.overlay_options,
            [this, id = package.id] {
                DesktopTheme::ThemeChoice choice = theme_host->Current();
                choice.overlay_id = id;
                choice.overlay_variant.clear();
                choice.overlay_options.clear();
                return choice;
            },
            [apply](DesktopTheme::ThemeChoice choice, std::string name) {
                choice.overlay_variant = std::move(name);
                apply(choice);
            },
            [](DesktopTheme::ThemeChoice& choice, const std::string& group, const std::string& option) {
                choice.overlay_options[group] = option;
            });
    }
    overlay_menu->addSeparator();
    AddOverlayPlayerMenus(overlay_menu);

    // Panels of the interface: checked while shown; a closed one comes back from here.
    QMenu* panels_menu = menu->addMenu(tr("&Panels"));
    const auto panels = theme_host->Panels();
    panels_menu->setEnabled(!panels.empty());
    for (const auto& panel : panels) {
        QAction* action = panels_menu->addAction(
            panel.title.isEmpty() ? QString::fromStdString(panel.id) : panel.title);
        action->setCheckable(true);
        action->setChecked(panel.state != DesktopTheme::PanelState::Closed);
        connect(action, &QAction::toggled, this, [this, id = panel.id](bool shown) {
            theme_host->ChangePanel(id, shown ? DesktopTheme::PanelEvent::Show
                                              : DesktopTheme::PanelEvent::Close);
        });
    }

    menu->addSeparator();
    if (toggle_menu_bar_action != nullptr) {
        menu->addAction(toggle_menu_bar_action);
    }
    menu->addAction(ui->action_Reload_Theme);
    QAction* settings = menu->addAction(tr("&Appearance settings..."));
    connect(settings, &QAction::triggered, this, [this] { OpenConfigure(true); });
}

void MainWindow::AddOverlayPlayerMenus(QMenu* overlay_menu) {
    using DesktopTheme::OverlayAnchor;
    using DesktopTheme::OverlayBlock;
    const std::string package = theme_host->Current().overlay_id;
    std::vector<std::string> problems;
    const auto hidden_all =
        DesktopTheme::ParseOverlayHiddenBlocks(UISettings::values.overlay_hidden_blocks.GetValue(), problems);
    const auto positions =
        DesktopTheme::ParseOverlayPositions(UISettings::values.overlay_positions.GetValue(), problems);
    for (const auto& problem : problems) {
        LOG_WARNING(Frontend, "{}", problem);
    }

    // Blocks: each block the package shows, checked while the player keeps it on.
    const auto block_label = [](OverlayBlock block) {
        switch (block) {
        case OverlayBlock::Header:
            return tr("Time up");
        case OverlayBlock::Fps:
            return tr("FPS");
        case OverlayBlock::Frametime:
            return tr("Frame time");
        case OverlayBlock::Graph:
            return tr("FPS graph");
        case OverlayBlock::Threads:
            return tr("Threads");
        case OverlayBlock::Tail:
            return tr("Tail (1% low, >40 ms)");
        case OverlayBlock::Settling:
            return tr("Settling");
        case OverlayBlock::Shaders:
            return tr("Shaders building");
        case OverlayBlock::Vram:
            return tr("Video memory");
        case OverlayBlock::Policies:
            return tr("Policies");
        case OverlayBlock::Stats:
            return tr("Stats selection");
        case OverlayBlock::Ram:
            return tr("Emulator memory");
        case OverlayBlock::RamFree:
            return tr("Free system memory");
        case OverlayBlock::Cpu:
            return tr("Emulator CPU");
        case OverlayBlock::VramFree:
            return tr("Free video memory");
        }
        const auto name = DesktopTheme::OverlayBlockName(block);
        return QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
    };
    QMenu* blocks_menu = overlay_menu->addMenu(tr("&Blocks"));
    const auto hidden_it = hidden_all.find(package);
    for (const auto block : overlay_settings.blocks) {
        QAction* action = blocks_menu->addAction(block_label(block));
        action->setCheckable(true);
        action->setChecked(hidden_it == hidden_all.end() ||
                           std::ranges::find(hidden_it->second, block) == hidden_it->second.end());
        connect(action, &QAction::toggled, this, [this, package, block](bool shown) {
            std::vector<std::string> ignored;
            auto hidden =
                DesktopTheme::ParseOverlayHiddenBlocks(UISettings::values.overlay_hidden_blocks.GetValue(), ignored);
            auto& list = hidden[package];
            std::erase(list, block);
            if (!shown) {
                list.push_back(block);
            }
            UISettings::values.overlay_hidden_blocks = DesktopTheme::FormatOverlayHiddenBlocks(hidden);
            PushOverlayTheme();
        });
    }

    // Position: the anchors, the package's own checked until the player picks another.
    const auto position_it = positions.find(package);
    const DesktopTheme::OverlayPlayerPosition position =
        position_it != positions.end() ? position_it->second : DesktopTheme::OverlayPlayerPosition{};
    const OverlayAnchor anchor = position.anchor.value_or(overlay_settings.anchor);
    QMenu* position_menu = overlay_menu->addMenu(tr("&Position"));
    auto* anchors = new QActionGroup(position_menu);
    const std::array<QString, 8> anchor_labels{tr("Top left"),   tr("Top"),         tr("Top right"),
                                               tr("Left"),       tr("Right"),       tr("Bottom left"),
                                               tr("Bottom"),     tr("Bottom right")};
    for (std::size_t i = 0; i < DesktopTheme::OverlayAnchorNames.size(); ++i) {
        const OverlayAnchor each = DesktopTheme::OverlayAnchorNames[i].first;
        QAction* action = position_menu->addAction(anchor_labels[i]);
        action->setCheckable(true);
        action->setChecked(each == anchor);
        anchors->addAction(action);
        connect(action, &QAction::triggered, this, [this, package, each] {
            std::vector<std::string> ignored;
            auto saved =
                DesktopTheme::ParseOverlayPositions(UISettings::values.overlay_positions.GetValue(), ignored);
            // A new anchor starts at its own place: the old drag was relative to the old one.
            saved[package] = DesktopTheme::OverlayPlayerPosition{each, {}};
            UISettings::values.overlay_positions = DesktopTheme::FormatOverlayPositions(saved);
            PushOverlayTheme();
        });
    }
    QAction* reset = overlay_menu->addAction(tr("&Reset position"));
    reset->setEnabled(position.offset != DesktopTheme::OverlayPoint{});
    connect(reset, &QAction::triggered, this, [this, package] {
        std::vector<std::string> ignored;
        auto saved =
            DesktopTheme::ParseOverlayPositions(UISettings::values.overlay_positions.GetValue(), ignored);
        saved[package].offset = {};
        UISettings::values.overlay_positions = DesktopTheme::FormatOverlayPositions(saved);
        PushOverlayTheme();
    });
}

void MainWindow::OnConfigure() {
    OpenConfigure(false);
}

// Shows the page that holds ConfigureUi (General -> UI, the dialog's first section) by walking the
// dialog's tab widgets, so the dialog needs no tab-selection API of its own.
static void SelectAppearanceTab(QDialog& dialog) {
    const auto* page = dialog.findChild<QWidget*>(QStringLiteral("ConfigureUi"));
    for (auto* tabs : dialog.findChildren<QTabWidget*>()) {
        for (int i = 0; page != nullptr && i < tabs->count(); ++i) {
            if (tabs->widget(i)->isAncestorOf(page)) {
                tabs->setCurrentIndex(i);
                return;
            }
        }
    }
    LOG_WARNING(Frontend, "Appearance settings: the UI page was not found in the dialog");
}

void MainWindow::OpenConfigure(bool appearance_tab) {
    const bool old_discord_presence = UISettings::values.enable_discord_presence.GetValue();
    const auto old_language_index = Settings::values.language_index.GetValue();
    const bool old_gamemode = UISettings::values.enable_gamemode.GetValue();
#ifdef __unix__
    const bool old_force_x11 = UISettings::values.gui_force_x11.GetValue();
#endif

    Settings::SetConfiguringGlobal(true);
    DesktopTheme::AppearancePicker::Context theme;
    theme.packages = {theme_host->Packages(), theme_external_roots};
    theme.current = theme_host->Current();
    theme.apply = [this](const DesktopTheme::ThemeChoice& picked) { return ApplyThemeChoice(picked); };
    theme.reload = [this] {
        OnReloadTheme();
        return DesktopTheme::AppearancePicker::Packages{theme_host->Packages(), theme_external_roots};
    };
    theme.themes_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "themes";
    theme.recovery_note = theme_recovery_note;
    ConfigureDialog configure_dialog(this, hotkey_registry, input_subsystem.get(),
                                     vk_device_records, *QtCommon::system, std::move(theme),
                                     !multiplayer_state->IsHostingPublicRoom());
    connect(&configure_dialog, &ConfigureDialog::LanguageChanged, this,
            &MainWindow::OnLanguageChanged);
    connect(&configure_dialog, &ConfigureDialog::ExternalContentDirsChanged, this,
            &MainWindow::OnGameListRefresh);
    if (const auto& look = theme_host->Settings()) {
        configure_dialog.ApplyThemeLook(*look);
    }
    if (appearance_tab) {
        SelectAppearanceTab(configure_dialog);
    }
    const auto old_game_icon_size = UISettings::values.game_icon_size.GetValue();
    const bool old_show_game_name = UISettings::values.show_game_name.GetValue();

    const auto result = configure_dialog.exec();
    if (result != QDialog::Accepted && !UISettings::values.configuration_applied &&
        !UISettings::values.reset_to_defaults) {
        // Runs if the user hit Cancel or closed the window, and did not ever press the Apply button
        // or `Reset to Defaults` button
        return;
    } else if (result == QDialog::Accepted) {
        // Only apply new changes if user hit Okay
        // This is here to avoid applying changes if the user hit Apply, made some changes, then hit
        // Cancel
        configure_dialog.ApplyConfiguration();
        if (emulation_running) {
            ConfigureReturnToFrontendFilters();
        }
    } else if (UISettings::values.reset_to_defaults) {
        LOG_INFO(Frontend, "Resetting all settings to defaults");
        if (!Common::FS::RemoveFile(config->GetConfigFilePath())) {
            LOG_WARNING(Frontend, "Failed to remove configuration file");
        }
        if (!Common::FS::RemoveDirContentsRecursively(
                Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "custom")) {
            LOG_WARNING(Frontend, "Failed to remove custom configuration files");
        }
        if (!Common::FS::RemoveDirRecursively(
                Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "game_list")) {
            LOG_WARNING(Frontend, "Failed to remove game metadata cache files");
        }

        // Explicitly save the game directories, since reinitializing config does not explicitly do
        // so.
        QVector<UISettings::GameDir> old_game_dirs = std::move(UISettings::values.game_dirs);
        QVector<u64> old_favorited_ids = std::move(UISettings::values.favorited_ids);

        Settings::values.disabled_addons.clear();

        config = std::make_unique<QtConfig>();
        UISettings::values.reset_to_defaults = false;

        UISettings::values.game_dirs = std::move(old_game_dirs);
        UISettings::values.favorited_ids = std::move(old_favorited_ids);

        InitializeRecentFileMenuActions();

        SetDefaultUIGeometry();
        RestoreUIState();
    }
    InitializeHotkeys();

    if (UISettings::values.enable_discord_presence.GetValue() != old_discord_presence) {
        SetDiscordEnabled(UISettings::values.enable_discord_presence.GetValue());
    }
    if (UISettings::values.enable_gamemode.GetValue() != old_gamemode) {
        SetGamemodeEnabled(UISettings::values.enable_gamemode.GetValue());
    }
#ifdef __unix__
    if (UISettings::values.gui_force_x11.GetValue() != old_force_x11) {
        GraphicsBackend::SetForceX11(UISettings::values.gui_force_x11.GetValue());
    }
#endif

    if (!multiplayer_state->IsHostingPublicRoom()) {
        multiplayer_state->UpdateCredentials();
    }

    emit UpdateThemedIcons();

    if (UISettings::values.game_icon_size.GetValue() != old_game_icon_size ||
        UISettings::values.show_game_name.GetValue() != old_show_game_name) {
        CheckIconSize();
        game_list->UpdateIconSizes();
    }

    ApplyImageSourceOrder();
    const auto reload = UISettings::values.is_game_list_reload_pending.exchange(false);
    if (reload || Settings::values.language_index.GetValue() != old_language_index) {
        game_list->PopulateAsync(UISettings::values.game_dirs);
    }

    UISettings::values.configuration_applied = false;

    config->SaveAllValues();

    if ((UISettings::values.hide_mouse || Settings::values.mouse_panning) && emulation_running) {
        render_window->installEventFilter(render_window);
        render_window->setAttribute(Qt::WA_Hover, true);
    } else {
        render_window->removeEventFilter(render_window);
        render_window->setAttribute(Qt::WA_Hover, false);
    }

    if (UISettings::values.hide_mouse) {
        mouse_hide_timer.start();
    }

    // Restart camera config
    if (emulation_running) {
        render_window->FinalizeCamera();
        render_window->InitializeCamera();
    }

    if (!UISettings::values.has_broken_vulkan) {
        renderer_status_button->setEnabled(!emulation_running);
    }

    UpdateStatusButtons();
    controller_dialog->refreshConfiguration();
    QtCommon::system->ApplySettings();
}

void MainWindow::OnConfigureTas() {
    ConfigureTasDialog dialog(this);
    const auto result = dialog.exec();

    if (result != QDialog::Accepted && !UISettings::values.configuration_applied) {
        Settings::RestoreGlobalState(QtCommon::system->IsPoweredOn());
        return;
    } else if (result == QDialog::Accepted) {
        dialog.ApplyConfiguration();
        OnSaveConfig();
    }
}

void MainWindow::OnTasStartStop() {
    if (!emulation_running) {
        return;
    }

    // Disable system buttons to prevent TAS from executing a hotkey
    auto* controller =
        QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Player1);
    controller->ResetSystemButtons();

    input_subsystem->GetTas()->StartStop();
    OnTasStateChanged();
}

void MainWindow::OnTasRecord() {
    if (!emulation_running) {
        return;
    }
    if (is_tas_recording_dialog_active) {
        return;
    }

    // Disable system buttons to prevent TAS from recording a hotkey
    auto* controller =
        QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Player1);
    controller->ResetSystemButtons();

    const bool is_recording = input_subsystem->GetTas()->Record();
    if (!is_recording) {
        if (Settings::values.tas_show_recording_dialog.GetValue()) {
            is_tas_recording_dialog_active = true;

            bool answer = question(this, tr("TAS Recording"), tr("Overwrite file of player 1?"),
                                   QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

            input_subsystem->GetTas()->SaveRecording(answer);
            is_tas_recording_dialog_active = false;
        } else {
            input_subsystem->GetTas()->SaveRecording(true);
        }
    }
    OnTasStateChanged();
}

void MainWindow::OnTasReset() {
    input_subsystem->GetTas()->Reset();
}

void MainWindow::OnToggleDockedMode() {
    const bool is_docked = Settings::IsDockedMode();
    auto* player_1 =
        QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Player1);
    auto* handheld =
        QtCommon::system->HIDCore().GetEmulatedController(Core::HID::NpadIdType::Handheld);

    if (!is_docked && handheld->IsConnected()) {
        QMessageBox::warning(this, tr("Invalid config detected"),
                             tr("Handheld controller can't be used on docked mode. Pro "
                                "controller will be selected."));
        handheld->Disconnect();
        player_1->SetNpadStyleIndex(Core::HID::NpadStyleIndex::Fullkey);
        player_1->Connect();
        controller_dialog->refreshConfiguration();
    }

    Settings::values.use_docked_mode.SetValue(is_docked ? Settings::ConsoleMode::Handheld
                                                        : Settings::ConsoleMode::Docked);
    UpdateDockedButton();
    OnDockedModeChanged(is_docked, !is_docked, *QtCommon::system);
}

void MainWindow::OnToggleGpuAccuracy() {
    switch (Settings::values.gpu_accuracy.GetValue()) {
    case Settings::GpuAccuracy::Low:
        Settings::values.gpu_accuracy.SetValue(Settings::GpuAccuracy::High);
        break;
    case Settings::GpuAccuracy::High:
        Settings::values.gpu_accuracy.SetValue(Settings::GpuAccuracy::Low);
        break;
    }

    QtCommon::system->ApplySettings();
    UpdateGPUAccuracyButton();
}

void MainWindow::OnMute() {
    Settings::values.audio_muted = !Settings::values.audio_muted;
    UpdateVolumeUI();
}

void MainWindow::OnDecreaseVolume() {
    const auto current_volume = static_cast<s32>(Settings::values.volume.GetValue());
    int step = 5;
    if (current_volume <= 30) {
        step = 2;
    }
    if (current_volume <= 6) {
        step = 1;
    }
    SetVolume((std::max)(current_volume - step, 0));
}

void MainWindow::OnIncreaseVolume() {
    const auto current_volume = static_cast<s32>(Settings::values.volume.GetValue());
    int step = 5;
    if (current_volume < 30) {
        step = 2;
    }
    if (current_volume < 6) {
        step = 1;
    }
    SetVolume(current_volume + step);
}

void MainWindow::SetVolume(int percent) {
    // Choosing a volume unmutes, as the slider always did; the hotkeys and the wheel did the same.
    Settings::values.audio_muted = false;
    Settings::values.volume.SetValue(static_cast<u8>(std::clamp(percent, 0, 200)));
    UpdateVolumeUI();
}

void MainWindow::SetVSyncMode(Settings::VSyncMode mode) {
    // In the scope the setting is in (global, or the running game's own config); applied when the
    // swapchain is next created, as after OK in Configure -> Graphics (8.22 item 4).
    Settings::values.vsync_mode.SetValue(mode);
    if (theme_settings != nullptr) {
        theme_settings->NotifyChanged("video.vsync");
    }
}

void MainWindow::SetAntiAliasing(Settings::AntiAliasing mode) {
    Settings::values.anti_aliasing.SetValue(mode);
    aa_status_button->setChecked(true);
    UpdateAAText();
}

void MainWindow::OnToggleAdaptingFilter() {
    auto filter = Settings::values.scaling_filter.GetValue();
    filter = Settings::ScalingFilter(u32(filter) + 1);
    if (u32(filter) > u32(Settings::EnumMetadata<Settings::ScalingFilter>::GetLast()))
        filter = Settings::EnumMetadata<Settings::ScalingFilter>::GetFirst();
    Settings::values.scaling_filter.SetValue(filter);
    filter_status_button->setChecked(true);
    UpdateFilterText();
}

void MainWindow::OnToggleGraphicsAPI() {
    auto api = Settings::values.renderer_backend.GetValue();
    switch (api) {
#ifdef HAS_OPENGL
    case Settings::RendererBackend::Vulkan:
        api = Settings::RendererBackend::OpenGL_GLSL;
        break;
    case Settings::RendererBackend::OpenGL_GLSL:
        api = Settings::RendererBackend::OpenGL_GLASM;
        break;
    case Settings::RendererBackend::OpenGL_GLASM:
        api = Settings::RendererBackend::OpenGL_SPIRV;
        break;
    case Settings::RendererBackend::OpenGL_SPIRV:
        api = Settings::RendererBackend::Null;
        break;
#else
    case Settings::RendererBackend::Vulkan:
        api = Settings::RendererBackend::Null;
        break;
#endif
    case Settings::RendererBackend::Null:
        api = Settings::RendererBackend::Vulkan;
        break;
    default:
        break;
    }
    Settings::values.renderer_backend.SetValue(api);
    renderer_status_button->setChecked(api == Settings::RendererBackend::Vulkan);
    UpdateAPIText();
}

void MainWindow::OnConfigurePerGame() {
    const u64 title_id = QtCommon::system->GetApplicationProcessProgramID();
    OpenPerGameConfiguration(title_id, current_game_path.toStdString());
}

void MainWindow::OpenPerGameConfiguration(u64 title_id, const std::string& file_name) {
    const auto v_file = Core::GetGameFileFromPath(QtCommon::vfs, file_name);

    Settings::SetConfiguringGlobal(false);
    ConfigurePerGame dialog(this, title_id, file_name, vk_device_records, *QtCommon::system);
    dialog.LoadFromFile(v_file);

    const auto result = dialog.exec();

    if (result != QDialog::Accepted && !UISettings::values.configuration_applied) {
        Settings::RestoreGlobalState(QtCommon::system->IsPoweredOn());
        return;
    } else if (result == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }

    const auto reload = UISettings::values.is_game_list_reload_pending.exchange(false);
    if (reload) {
        OnGameListRefresh();
    }

    // Do not cause the global config to write local settings into the config file
    const bool is_powered_on = QtCommon::system->IsPoweredOn();
    Settings::RestoreGlobalState(is_powered_on);
    QtCommon::system->HIDCore().ReloadInputDevices();

    UISettings::values.configuration_applied = false;

    if (!is_powered_on) {
        config->SaveAllValues();
    }
    // The game's own VSync, or the global one again (8.22 item 5).
    UpdateVSyncOptions();
}

void MainWindow::OnLoadAmiibo() {
    if (QtCommon::emu_thread == nullptr || !QtCommon::emu_thread->IsRunning() ||
        is_amiibo_file_select_active)
        return;

    auto* virtual_amiibo = input_subsystem->GetVirtualAmiibo();

    // Remove amiibo if one is connected
    if (virtual_amiibo->GetCurrentState() == InputCommon::VirtualAmiibo::State::TagNearby) {
        virtual_amiibo->CloseAmiibo();
        QMessageBox::warning(this, tr("Amiibo"), tr("The current amiibo has been removed"));
        return;
    }

    if (virtual_amiibo->GetCurrentState() != InputCommon::VirtualAmiibo::State::WaitingForAmiibo) {
        QMessageBox::warning(this, tr("Error"), tr("The current game is not looking for amiibos"));
        return;
    }

    is_amiibo_file_select_active = true;
    const QString extensions{QStringLiteral("*.bin")};
    const QString file_filter = tr("Amiibo File (%1);; All Files (*.*)").arg(extensions);
    const QString filename = QFileDialog::getOpenFileName(this, tr("Load Amiibo"), {}, file_filter);
    is_amiibo_file_select_active = false;

    if (filename.isEmpty()) {
        return;
    }

    LoadAmiibo(filename);
}

// TODO(crueter): does this need to be ported to QML?
bool MainWindow::question(QWidget* parent, const QString& title, const QString& text,
                          QMessageBox::StandardButtons buttons,
                          QMessageBox::StandardButton defaultButton) {
    QMessageBox* box_dialog = new QMessageBox(parent);
    box_dialog->setWindowTitle(title);
    box_dialog->setText(text);
    box_dialog->setStandardButtons(buttons);
    box_dialog->setDefaultButton(defaultButton);

    ControllerNavigation* controller_navigation =
        new ControllerNavigation(QtCommon::system->HIDCore(), box_dialog);
    connect(controller_navigation, &ControllerNavigation::TriggerKeyboardEvent,
            [box_dialog](Qt::Key key) {
                QKeyEvent* event = new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
                QCoreApplication::postEvent(box_dialog, event);
            });
    int res = box_dialog->exec();

    controller_navigation->UnloadController();
    return res == QMessageBox::Yes;
}

void MainWindow::LoadAmiibo(const QString& filename) {
    auto* virtual_amiibo = input_subsystem->GetVirtualAmiibo();
    const QString title = tr("Error loading Amiibo data");
    // Remove amiibo if one is connected
    if (virtual_amiibo->GetCurrentState() == InputCommon::VirtualAmiibo::State::TagNearby) {
        virtual_amiibo->CloseAmiibo();
        QMessageBox::warning(this, tr("Amiibo"), tr("The current amiibo has been removed"));
        return;
    }

    switch (virtual_amiibo->LoadAmiibo(filename.toStdString())) {
    case InputCommon::VirtualAmiibo::Info::NotAnAmiibo:
        QMessageBox::warning(this, title, tr("The selected file is not a valid amiibo"));
        break;
    case InputCommon::VirtualAmiibo::Info::UnableToLoad:
        QMessageBox::warning(this, title, tr("The selected file is already on use"));
        break;
    case InputCommon::VirtualAmiibo::Info::WrongDeviceState:
        QMessageBox::warning(this, title, tr("The current game is not looking for amiibos"));
        break;
    case InputCommon::VirtualAmiibo::Info::Unknown:
        QMessageBox::warning(this, title, tr("An unknown error occurred"));
        break;
    default:
        break;
    }
}

void MainWindow::OnOpenRootDataFolder() {
    QtCommon::Game::OpenRootDataFolder();
}

void MainWindow::OnOpenNANDFolder() {
    QtCommon::Game::OpenNANDFolder();
}

void MainWindow::OnOpenSDMCFolder() {
    QtCommon::Game::OpenSDMCFolder();
}

void MainWindow::OnOpenModFolder() {
    QtCommon::Game::OpenModFolder();
}

void MainWindow::OnOpenLogFolder() {
    QtCommon::Game::OpenLogFolder();
}

void MainWindow::OnVerifyInstalledContents() {
    QtCommon::Content::VerifyInstalledContents();
}

void MainWindow::OnInstallFirmware() {
    QtCommon::Content::InstallFirmware();
    OnCheckFirmwareDecryption();
}

void MainWindow::OnInstallFirmwareFromZIP() {
    QtCommon::Content::InstallFirmwareZip();
    OnCheckFirmwareDecryption();
}

// TODO(crueter): QtCommon this: game list populate can be a signal?
void MainWindow::OnInstallDecryptionKeys() {
    // Don't do this while emulation is running.
    if (QtCommon::emu_thread != nullptr && QtCommon::emu_thread->IsRunning())
        return;

    QtCommon::Content::InstallKeys();

    game_list->PopulateAsync(UISettings::values.game_dirs);
    OnCheckFirmwareDecryption();
}

void MainWindow::OnAbout() {
    AboutDialog aboutDialog(this);
    aboutDialog.exec();
}

void MainWindow::OnEdenDependencies() {
    DepsDialog depsDialog(this);
    depsDialog.exec();
}

void MainWindow::OnDataDialog() {
    DataDialog dataDialog(this);
    dataDialog.exec();

    // refresh stuff in case it was cleared
    OnGameListRefresh();
}

void MainWindow::OnToggleFilterBar() {
    game_list->SetFilterVisible(ui->action_Show_Filter_Bar->isChecked());
    if (ui->action_Show_Filter_Bar->isChecked())
        game_list->SetFilterFocus();
    else
        game_list->ClearFilter();
}

void MainWindow::OnToggleStatusBar() {
    statusBar()->setVisible(ui->action_Show_Status_Bar->isChecked());
}

void MainWindow::OnTogglePerfOverlay() {
    if (perf_overlay != nullptr && perf_overlay->isWindow()) {
        perf_overlay->setVisible(ui->action_Show_Performance_Overlay->isChecked());
    }
}

void MainWindow::OnTogglePoliciesOverlay() {
    if (policies_overlay)
        policies_overlay->setVisible(ui->action_Show_Policies_Overlay->isChecked());
}

#ifdef HAS_RESHADE
void MainWindow::OnPostProcessingShaders() {
    if (post_processing_dialog == nullptr) {
        post_processing_dialog = new ConfigurePostProcessing(this);
        connect(post_processing_dialog, &QDialog::finished, post_processing_dialog, [this]() {
            post_processing_dialog->deleteLater();
            post_processing_dialog = nullptr;
            UpdatePostShaderText();
        });
    }

    post_processing_dialog->show();
    post_processing_dialog->raise();
    post_processing_dialog->activateWindow();
}
#endif

void MainWindow::OnGameListRefresh() {
    // Resets metadata cache and reloads
    QtCommon::Game::ResetMetadata(false);
    game_list->RefreshGameDirectory();
    game_list->RefreshExternalContent();
    SetFirmwareVersion();
}

void MainWindow::LaunchFirmwareApplet(u64 raw_program_id,
                                      std::optional<Service::NFP::CabinetMode> cabinet_mode) {
    auto const program_id = Service::AM::AppletProgramId(raw_program_id);
    auto result = FirmwareManager::VerifyFirmware(*QtCommon::system.get());
    using namespace QtCommon::StringLookup;
    switch (result) {
    case FirmwareManager::ErrorFirmwareMissing:
        QMessageBox::warning(this, tr("No firmware available"),
                             Lookup(FwCheckErrorFirmwareMissing));
        return;
    case FirmwareManager::ErrorFirmwareCorrupted:
        QMessageBox::warning(this, tr("Firmware Corrupted"), Lookup(FwCheckErrorFirmwareCorrupted));
        return;
    default:
        break;
    }
    auto bis_system = QtCommon::system->GetFileSystemController().GetSystemNANDContents();
    if (auto applet_nca =
            bis_system->GetEntry(u64(program_id), FileSys::ContentRecordType::Program);
        applet_nca) {
        if (auto const applet_id =
                [program_id] {
                    using namespace Service::AM;
                    switch (program_id) {
                    case AppletProgramId::OverlayDisplay:
                        return AppletId::OverlayDisplay;
                    case AppletProgramId::QLaunch:
                        return AppletId::QLaunch;
                    case AppletProgramId::Starter:
                        return AppletId::Starter;
                    case AppletProgramId::Auth:
                        return AppletId::Auth;
                    case AppletProgramId::Cabinet:
                        return AppletId::Cabinet;
                    case AppletProgramId::Controller:
                        return AppletId::Controller;
                    case AppletProgramId::DataErase:
                        return AppletId::DataErase;
                    case AppletProgramId::Error:
                        return AppletId::Error;
                    case AppletProgramId::NetConnect:
                        return AppletId::NetConnect;
                    case AppletProgramId::ProfileSelect:
                        return AppletId::ProfileSelect;
                    case AppletProgramId::SoftwareKeyboard:
                        return AppletId::SoftwareKeyboard;
                    case AppletProgramId::MiiEdit:
                        return AppletId::MiiEdit;
                    case AppletProgramId::Web:
                        return AppletId::Web;
                    case AppletProgramId::Shop:
                        return AppletId::Shop;
                    case AppletProgramId::PhotoViewer:
                        return AppletId::PhotoViewer;
                    case AppletProgramId::Settings:
                        return AppletId::Settings;
                    case AppletProgramId::OfflineWeb:
                        return AppletId::OfflineWeb;
                    case AppletProgramId::LoginShare:
                        return AppletId::LoginShare;
                    case AppletProgramId::WebAuth:
                        return AppletId::WebAuth;
                    case AppletProgramId::MyPage:
                        return AppletId::MyPage;
                    default:
                        return AppletId::None;
                    }
                }();
            applet_id != Service::AM::AppletId::None) {
            QtCommon::system->GetFrontendAppletHolder().SetCurrentAppletId(applet_id);
            if (cabinet_mode)
                QtCommon::system->GetFrontendAppletHolder().SetCabinetMode(*cabinet_mode);
            // ?
            auto const filename = QString::fromStdString((applet_nca->GetFullPath()));
            UISettings::values.roms_path = QFileInfo(filename).path().toStdString();
            BootGame(filename, LibraryAppletParameters(u64(program_id), applet_id));
        } else {
            QMessageBox::warning(this, tr("Unknown applet"),
                                 tr("Applet doesn't map to a known value."));
        }
    } else {
        QMessageBox::warning(this, tr("Record not found"),
                             tr("Applet not found. Please reinstall firmware."));
    }
}

void MainWindow::OnCreateHomeMenuDesktopShortcut() {
    QtCommon::Game::CreateHomeMenuShortcut(QtCommon::Game::ShortcutTarget::Desktop);
}

void MainWindow::OnCreateHomeMenuApplicationMenuShortcut() {
    QtCommon::Game::CreateHomeMenuShortcut(QtCommon::Game::ShortcutTarget::Applications);
}

void MainWindow::OnCaptureScreenshot() {
    if (QtCommon::emu_thread == nullptr || !QtCommon::emu_thread->IsRunning())
        return;

    const u64 title_id = QtCommon::system->GetApplicationProcessProgramID();
    const auto screenshot_path =
        QString::fromStdString(Common::FS::GetEdenPathString(Common::FS::EdenPath::ScreenshotsDir));
    const auto date =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_hh-mm-ss-zzz"));
    QString filename = QStringLiteral("%1/%2_%3.png")
                           .arg(screenshot_path)
                           .arg(title_id, 16, 16, QLatin1Char{'0'})
                           .arg(date);

    if (!Common::FS::CreateDir(screenshot_path.toStdString()))
        return;

#ifdef _WIN32
    if (UISettings::values.enable_screenshot_save_as) {
        OnPauseGame();
        filename = QFileDialog::getSaveFileName(this, tr("Capture Screenshot"), filename,
                                                tr("PNG Image (*.png)"));
        OnStartGame();
        if (filename.isEmpty()) {
            return;
        }
    }
#endif
    render_window->CaptureScreenshot(filename);
}

#ifdef ENABLE_UPDATE_CHECKER
void MainWindow::OnEmulatorUpdateAvailable() {
    std::optional<Common::Net::Release> version = update_future.result();
    if (!version)
        return;

    UpdateDialog dialog(version.value(), this);
    dialog.exec();
}
#endif

void MainWindow::OnApplicationChanged(u64 program_id) {
    if (!emulation_running || program_id == 0)
        return;

    std::string title_name;
    std::string title_version;

    const FileSys::PatchManager pm(program_id, QtCommon::system->GetFileSystemController(),
                                   QtCommon::system->GetContentProvider());
    if (const auto metadata = pm.GetControlMetadata(); metadata.first != nullptr) {
        title_version = metadata.first->GetVersionString();
        title_name = metadata.first->GetApplicationName();
    }
    if (title_name.empty()) {
        title_name = fmt::format("{:016X}", program_id);
    }

    if (const auto* process = QtCommon::system->Kernel().ApplicationProcess(); process != nullptr) {
        const auto instruction_set_suffix = process->Is64Bit() ? tr("(64-bit)") : tr("(32-bit)");
        title_name =
            tr("%1 %2", "%1 is the title name. %2 indicates if the title is 64-bit or 32-bit")
                .arg(QString::fromStdString(title_name), instruction_set_suffix)
                .toStdString();
    }

    LOG_INFO(Frontend, "Now running: {:016X} | {} | {}", program_id, title_name, title_version);

    UpdateWindowTitle(title_name, title_version,
                      QtCommon::system->GPU().Renderer().GetDeviceVendor());

    // Switch to record playtime for the running program
    if (play_time_manager)
        play_time_manager->SetProgramId(program_id);
}

void MainWindow::UpdateWindowTitle(std::string_view title_name, std::string_view title_version,
                                   std::string_view gpu_vendor) {
    static const std::string build_id = std::string{Common::g_build_id};
    static const std::string yuzu_title =
        fmt::format("{} | {} | {}", std::string{Common::g_build_name},
                    std::string{Common::g_build_version}, std::string{Common::g_compiler_id});

    const auto override_title =
        fmt::format(fmt::runtime(std::string(Common::g_title_bar_format_idle)), build_id);
    const auto window_title = override_title.empty() ? yuzu_title : override_title;

    if (title_name.empty()) {
        setWindowTitle(QString::fromStdString(window_title));
    } else {
        const auto run_title = [window_title, title_name, title_version, gpu_vendor]() {
            if (title_version.empty()) {
                return fmt::format("{} | {} | {}", window_title, title_name, gpu_vendor);
            }
            return fmt::format("{} | {} | {} | {}", window_title, title_name, title_version,
                               gpu_vendor);
        }();
        setWindowTitle(QString::fromStdString(run_title));
    }
}

std::string MainWindow::CreateTASFramesString(
    std::array<size_t, InputCommon::TasInput::PLAYER_NUMBER> frames) const {
    std::string string = "";
    size_t maxPlayerIndex = 0;
    for (size_t i = 0; i < frames.size(); i++) {
        if (frames[i] != 0) {
            if (maxPlayerIndex != 0)
                string += ", ";
            while (maxPlayerIndex++ != i)
                string += "0, ";
            string += std::to_string(frames[i]);
        }
    }
    return string;
}

QString MainWindow::GetTasStateDescription() const {
    auto [tas_status, current_tas_frame, total_tas_frames] = input_subsystem->GetTas()->GetStatus();
    std::string tas_frames_string = CreateTASFramesString(total_tas_frames);
    switch (tas_status) {
    case InputCommon::TasInput::TasState::Running:
        return tr("TAS state: Running %1/%2")
            .arg(current_tas_frame)
            .arg(QString::fromStdString(tas_frames_string));
    case InputCommon::TasInput::TasState::Recording:
        return tr("TAS state: Recording %1").arg(total_tas_frames[0]);
    case InputCommon::TasInput::TasState::Stopped:
        return tr("TAS state: Idle %1/%2")
            .arg(current_tas_frame)
            .arg(QString::fromStdString(tas_frames_string));
    default:
        return tr("TAS State: Invalid");
    }
}

void MainWindow::OnTasStateChanged() {
    bool is_running = false;
    bool is_recording = false;
    if (emulation_running) {
        const InputCommon::TasInput::TasState tas_status =
            std::get<0>(input_subsystem->GetTas()->GetStatus());
        is_running = tas_status == InputCommon::TasInput::TasState::Running;
        is_recording = tas_status == InputCommon::TasInput::TasState::Recording;
    }

    ui->action_TAS_Start->setText(is_running ? tr("&Stop Running") : tr("&Start"));
    ui->action_TAS_Record->setText(is_recording ? tr("Stop R&ecording") : tr("R&ecord"));

    ui->action_TAS_Start->setEnabled(emulation_running);
    ui->action_TAS_Record->setEnabled(emulation_running);
    ui->action_TAS_Reset->setEnabled(emulation_running);
}

void MainWindow::UpdateStatusBar() {
    if (QtCommon::emu_thread == nullptr || !QtCommon::system->IsPoweredOn()) {
        status_bar_update_timer.stop();
        return;
    }

    if (Settings::values.tas_enable)
        tas_label->setText(GetTasStateDescription());
    else
        tas_label->clear();

    auto results = QtCommon::system->GetAndResetPerfStats();
    auto& shader_notify = QtCommon::system->GPU().ShaderNotify();
    const int shaders_building = shader_notify.ShadersBuilding();

    // The overlay collects nothing while hidden: no signal, no video memory query and no per-frame capture, unless it
    // is visible. The frames of the tail are per presented frame (Overlay-B1), taken here at the stats rate.
    const bool overlay_visible = perf_overlay != nullptr && perf_overlay->isVisible();
    auto& frame_capture = QtCommon::system->GetPerfStats().GameFrameCapture();
    frame_capture.Enable(overlay_visible);
    // The overlay's thread rows (common/thread_budget.h): the GPU threads stamp their spin only while it is visible.
    Common::ThreadBudget::SetWanted(overlay_visible);
    if (overlay_visible) {
        perf_overlay->setFrameTimes(frame_capture.Take());
        u64 vram_used{};
        u64 vram_budget{};
        const bool vram_known = QtCommon::system->GPU().Renderer().QueryVideoMemory(vram_used, vram_budget);
        perf_overlay->setHostContext(shaders_building, vram_known, vram_used, vram_budget);
        if (const auto host = SampleHostMetrics(perf_overlay->wantsHostMetrics())) {
            perf_overlay->setHostMetrics(*host);
        }
        emit statsUpdated(results, shader_notify);
    }
    PublishThemeStatus(&results, shaders_building);
    // The policies panel has its own action: it updates whenever it is visible, whatever the performance overlay does.
    if (policies_overlay != nullptr && policies_overlay->isVisible()) {
        policies_overlay->updatePolicies();
    }

    if (shaders_building > 0) {
        shader_building_label->setText(tr("Building: %n shader(s)", "", shaders_building));
        shader_building_label->setVisible(true);
    } else {
        shader_building_label->setVisible(false);
    }

    const auto res_info = Settings::values.resolution_info;
    const auto res_scale = res_info.up_factor;
    res_scale_label->setText(
        tr("Scale: %1x", "%1 is the resolution scaling factor").arg(res_scale));

    if (Settings::values.use_speed_limit.GetValue()) {
        emu_speed_label->setText(tr("Speed: %1% / %2%")
                                     .arg(results.emulation_speed * 100.0, 0, 'f', 0)
                                     .arg(Settings::SpeedLimit()));
    } else {
        emu_speed_label->setText(tr("Speed: %1%").arg(results.emulation_speed * 100.0, 0, 'f', 0));
    }

    QString fpsText = tr("Game: %1 FPS").arg(std::round(results.average_game_fps), 0, 'f', 0);
    if (!m_fpsSuffix.isEmpty())
        fpsText = fpsText % QStringLiteral(" (%1)").arg(m_fpsSuffix);

    game_fps_label->setText(fpsText);

    emu_frametime_label->setText(tr("Frame: %1 ms").arg(results.frametime * 1000.0, 0, 'f', 2));

    res_scale_label->setVisible(true);
    emu_speed_label->setVisible(!Settings::values.use_multi_core.GetValue());
    game_fps_label->setVisible(true);
    emu_frametime_label->setVisible(true);
    firmware_label->setVisible(false);
}

std::optional<DesktopTheme::HostMetrics> MainWindow::SampleHostMetrics(bool wanted) {
    if (!wanted) {
        return std::nullopt;
    }
    // One sample per update for every consumer: the overlay asks first and the status leaves reuse it.
    const auto now = std::chrono::steady_clock::now();
    if (!host_last || now - host_last_at > std::chrono::milliseconds{250}) {
        if (now - host_last_at > std::chrono::seconds{2}) {
            host_sampler.Reset(); // a gap in sampling: the CPU share starts a new window
        }
        host_last = host_sampler.Sample();
        host_last_at = now;
    }
    return host_last;
}

// The status leaf mirrors the input layer's battery levels; the order is the contract of the cast.
static_assert(static_cast<u32>(DesktopTheme::BatteryLevel::None) == static_cast<u32>(Common::Input::BatteryLevel::None) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Empty) == static_cast<u32>(Common::Input::BatteryLevel::Empty) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Critical) == static_cast<u32>(Common::Input::BatteryLevel::Critical) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Low) == static_cast<u32>(Common::Input::BatteryLevel::Low) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Medium) == static_cast<u32>(Common::Input::BatteryLevel::Medium) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Full) == static_cast<u32>(Common::Input::BatteryLevel::Full) &&
              static_cast<u32>(DesktopTheme::BatteryLevel::Charging) == static_cast<u32>(Common::Input::BatteryLevel::Charging));

void MainWindow::PublishThemeStatus(const Core::PerfStatsResults* results, int shaders_building) {
    using DesktopTheme::StatusField;
    if (theme_host == nullptr || isMinimized()) {
        return;
    }
    const auto fields = theme_host->ShownStatusFields();
    if (fields.empty()) {
        return; // no leaf on screen: nothing is read
    }
    const auto wants = [&](StatusField field) { return std::ranges::find(fields, field) != fields.end(); };
    const bool running = results != nullptr && QtCommon::system->IsPoweredOn();
    DesktopTheme::StatusSnapshot snap;
    constexpr double MIB = 1024.0 * 1024.0;
    const auto mib = [](std::uint64_t bytes) { return static_cast<double>(bytes) / MIB; };

    // Fields of the running game; without one they stay empty and show a dash.
    if (running) {
        snap[StatusField::GameTitle] = theme_game_title;
        const auto up = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() -
                                                                          theme_game_started)
                            .count();
        snap[StatusField::ActiveTime] = up >= 3600 ? QStringLiteral("%1:%2:%3")
                                                         .arg(up / 3600)
                                                         .arg((up / 60) % 60, 2, 10, QLatin1Char('0'))
                                                         .arg(up % 60, 2, 10, QLatin1Char('0'))
                                                   : QStringLiteral("%1:%2")
                                                         .arg(up / 60, 2, 10, QLatin1Char('0'))
                                                         .arg(up % 60, 2, 10, QLatin1Char('0'));
        snap[StatusField::Fps] = tr("%1 FPS").arg(std::round(results->average_game_fps), 0, 'f', 0);
        snap[StatusField::FrameTime] = tr("%1 ms").arg(results->frametime * 1000.0, 0, 'f', 2);
        snap[StatusField::Speed] = tr("%1%").arg(results->emulation_speed * 100.0, 0, 'f', 0);
        const float factor = Settings::values.resolution_info.up_factor;
        snap[StatusField::Scale] = tr("%1x").arg(factor);
        const bool docked = Settings::IsDockedMode();
        const u32 width = docked ? Layout::ScreenDocked::Width : Layout::ScreenUndocked::Width;
        const u32 height = docked ? Layout::ScreenDocked::Height : Layout::ScreenUndocked::Height;
        snap[StatusField::Resolution] = QStringLiteral("%1x%2")
                                            .arg(static_cast<u32>(std::lround(width * factor)))
                                            .arg(static_cast<u32>(std::lround(height * factor)));
        if (wants(StatusField::Vram) || wants(StatusField::VramFree)) {
            u64 used{};
            u64 budget{};
            if (QtCommon::system->GPU().Renderer().QueryVideoMemory(used, budget) && budget != 0) {
                snap[StatusField::Vram] = tr("%1 / %2 MiB").arg(mib(used), 0, 'f', 0).arg(mib(budget), 0, 'f', 0);
                snap[StatusField::VramFree] = tr("%1 MiB").arg(mib(budget > used ? budget - used : 0), 0, 'f', 0);
            }
        }
    }
    // Settings and the host: known with or without a game.
    const auto lookup_text = [](const auto& map, const auto key, const char* name) -> QString {
        if (const auto it = map.find(key); it != map.end()) {
            return it->second;
        }
        LOG_WARNING(Frontend, "Status text lookup missed key {} in {}", static_cast<int>(key), name);
        return {};
    };
    const QString rev = QString::fromUtf8(Common::g_scm_rev);
    snap[StatusField::BuildName] =
        rev.isEmpty() ? QString::fromUtf8(Common::g_build_fullname)
                      : QStringLiteral("%1 %2")
                            .arg(QString::fromUtf8(Common::g_build_name), rev.left(7));
    snap[StatusField::Backend] = lookup_text(ConfigurationShared::renderer_backend_texts_map,
                                             Settings::values.renderer_backend.GetValue(),
                                             "renderer_backend_texts_map");
    snap[StatusField::DockedMode] = Settings::IsDockedMode() ? tr("Docked") : tr("Handheld");
    snap[StatusField::Clock] = QTime::currentTime().toString(QStringLiteral("HH:mm"));
    if (const auto host = SampleHostMetrics(wants(StatusField::Ram) || wants(StatusField::RamFree) ||
                                            wants(StatusField::Cpu))) {
        if (host->process_bytes) {
            snap[StatusField::Ram] = tr("%1 MiB").arg(mib(*host->process_bytes), 0, 'f', 0);
        }
        if (host->free_bytes) {
            snap[StatusField::RamFree] = tr("%1 MiB").arg(mib(*host->free_bytes), 0, 'f', 0);
        }
        if (host->cpu_percent) {
            snap[StatusField::Cpu] = tr("%1%").arg(*host->cpu_percent, 0, 'f', 0);
        }
    }

    // Player 1's controller (the handheld one when player 1 is not connected): its type, or the
    // keyboard, and the battery level the input driver reported (levels, no number).
    if (wants(StatusField::Controller) || wants(StatusField::Battery)) {
        auto& hid = QtCommon::system->HIDCore();
        auto* pad = hid.GetEmulatedController(Core::HID::NpadIdType::Player1);
        if (pad != nullptr && !pad->IsConnected()) {
            pad = hid.GetEmulatedController(Core::HID::NpadIdType::Handheld);
        }
        if (pad != nullptr && pad->IsConnected()) {
            const auto devices = pad->GetMappedDevices();
            const bool keyboard = !devices.empty() && devices.front().Get("engine", "") == "keyboard";
            QString type;
            switch (pad->GetNpadStyleIndex()) {
            case Core::HID::NpadStyleIndex::Handheld:
                type = tr("Handheld");
                break;
            case Core::HID::NpadStyleIndex::JoyconDual:
                type = tr("Dual Joy-Cons");
                break;
            case Core::HID::NpadStyleIndex::JoyconLeft:
                type = tr("Left Joy-Con");
                break;
            case Core::HID::NpadStyleIndex::JoyconRight:
                type = tr("Right Joy-Con");
                break;
            case Core::HID::NpadStyleIndex::GameCube:
                type = tr("GameCube Controller");
                break;
            default:
                type = tr("Pro Controller");
                break;
            }
            snap[StatusField::Controller] = keyboard ? tr("Keyboard") : type;
            const auto index = pad->GetNpadStyleIndex() == Core::HID::NpadStyleIndex::JoyconRight
                                   ? Core::HID::RightIndex
                                   : Core::HID::LeftIndex;
            const auto level = pad->GetBatteryValues()[index];
            snap.battery = DesktopTheme::MakeBatteryIndicator(
                keyboard, static_cast<DesktopTheme::BatteryLevel>(static_cast<u32>(level)));
        }
    }

    // The shader light: a wait since the last update, pipelines building, or the disk cache window.
    const std::uint64_t waits = VideoCommon::ShaderBuildStats::PipelineWaits();
    const std::uint64_t stalls = waits - theme_pipeline_waits;
    theme_pipeline_waits = waits;
    if (running) {
        const auto now_ns = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
                .count());
        const bool cache = DesktopTheme::InCacheWindow(shader_cache_loading, shader_cache_finished_ns, now_ns);
        snap.shader = DesktopTheme::ClassifyShaderState(stalls, shaders_building, cache);
        snap.shader_count = snap.shader == DesktopTheme::ShaderState::Compiling
                                ? static_cast<std::uint64_t>(shaders_building)
                                : snap.shader == DesktopTheme::ShaderState::Cache ? shader_cache_loaded : 0;
    }
    theme_host->SetStatus(snap);
}

void MainWindow::UpdateGPUAccuracyButton() {
    const auto gpu_accuracy = Settings::values.gpu_accuracy.GetValue();
    const auto it = ConfigurationShared::gpu_accuracy_texts_map.find(gpu_accuracy);
    const QString gpu_accuracy_text =
        it != ConfigurationShared::gpu_accuracy_texts_map.end() ? it->second : QString{};
    if (it == ConfigurationShared::gpu_accuracy_texts_map.end()) {
        LOG_WARNING(Frontend, "Status text lookup missed key {} in gpu_accuracy_texts_map",
                    static_cast<int>(gpu_accuracy));
    }
    gpu_accuracy_button->setText(gpu_accuracy_text.toUpper());
    gpu_accuracy_button->setChecked(gpu_accuracy != Settings::GpuAccuracy::Low);
}

void MainWindow::UpdateDockedButton() {
    const auto console_mode = Settings::values.use_docked_mode.GetValue();
    dock_status_button->setChecked(Settings::IsDockedMode());
    const auto it = ConfigurationShared::use_docked_mode_texts_map.find(console_mode);
    const QString text =
        it != ConfigurationShared::use_docked_mode_texts_map.end() ? it->second : QString{};
    if (it == ConfigurationShared::use_docked_mode_texts_map.end()) {
        LOG_WARNING(Frontend, "Status text lookup missed key {} in use_docked_mode_texts_map",
                    static_cast<int>(console_mode));
    }
    dock_status_button->setText(text.toUpper());
}

void MainWindow::UpdateAPIText() {
    const auto api = Settings::values.renderer_backend.GetValue();
    const auto it = ConfigurationShared::renderer_backend_texts_map.find(api);
    const QString renderer_status_text =
        it != ConfigurationShared::renderer_backend_texts_map.end() ? it->second : QString{};
    if (it == ConfigurationShared::renderer_backend_texts_map.end()) {
        LOG_WARNING(Frontend, "Status text lookup missed key {} in renderer_backend_texts_map",
                    static_cast<int>(api));
    }
    renderer_status_button->setText(renderer_status_text.toUpper());
    // The backend decides which VSync modes exist (8.22 item 5).
    UpdateVSyncOptions();
}

void MainWindow::UpdateFilterText() {
    const auto filter = Settings::values.scaling_filter.GetValue();
    const auto it = ConfigurationShared::scaling_filter_texts_map.find(filter);
    const QString filter_text =
        it != ConfigurationShared::scaling_filter_texts_map.end() ? it->second : QString{};
    if (it == ConfigurationShared::scaling_filter_texts_map.end()) {
        LOG_WARNING(Frontend, "Status text lookup missed key {} in scaling_filter_texts_map",
                    static_cast<int>(filter));
    }
    filter_status_button->setText(filter_text.toUpper());
}

void MainWindow::UpdateAAText() {
    const auto aa_mode = Settings::values.anti_aliasing.GetValue();
    const auto it = ConfigurationShared::anti_aliasing_texts_map.find(aa_mode);
    const QString aa_text =
        it != ConfigurationShared::anti_aliasing_texts_map.end() ? it->second : QString{};
    if (it == ConfigurationShared::anti_aliasing_texts_map.end()) {
        LOG_WARNING(Frontend, "Status text lookup missed key {} in anti_aliasing_texts_map",
                    static_cast<int>(aa_mode));
    }
    {
        // A sync, not a gesture: nothing connected to the button may run from here (8.20 item 7).
        const QSignalBlocker blocker(aa_status_button);
        aa_status_button->setText(aa_mode == Settings::AntiAliasing::None
                                      ? QStringLiteral(QT_TRANSLATE_NOOP("MainWindow", "NO AA"))
                                      : aa_text.toUpper());
    }
    if (theme_settings != nullptr) {
        theme_settings->NotifyChanged("video.antialiasing");
    }
}

#ifdef HAS_RESHADE
void MainWindow::UpdatePostShaderText() {
    const bool enabled = Settings::values.post_shader_enabled.GetValue();
    post_shader_status_button->setChecked(enabled);

    if (!enabled) {
        post_shader_status_button->setText(tr("NO FX"));
        return;
    }

    const std::string preset = VideoCore::GetActiveFxPreset();
    if (preset.empty()) {
        post_shader_status_button->setText(tr("FX"));
        return;
    }

    post_shader_status_button->setText(QString::fromStdString(preset).toUpper());
}
#endif

void MainWindow::UpdateVolumeUI() {
    const auto volume_value = static_cast<int>(Settings::values.volume.GetValue());
    {
        // A sync, not a gesture: the slider's valueChanged is SetVolume, which unmutes, so a value put
        // here (a mute, the background auto-mute, a dialog) must not reach it (8.20-B2).
        const QSignalBlocker blocker(volume_slider);
        volume_slider->setValue(volume_value);
    }
    if (mute_toggle_action != nullptr) {
        mute_toggle_action->setChecked(Settings::values.audio_muted.GetValue());
    }
    if (Settings::values.audio_muted) {
        volume_button->setChecked(false);
        volume_button->setText(tr("VOLUME: MUTE"));
    } else {
        volume_button->setChecked(true);
        volume_button->setText(tr("VOLUME: %1%", "Volume percentage (e.g. 50%)").arg(volume_value));
    }
    if (theme_settings != nullptr) {
        theme_settings->NotifyChanged("audio.volume");
    }
}

void MainWindow::UpdateStatusButtons() {
    renderer_status_button->setChecked(Settings::values.renderer_backend.GetValue() ==
                                       Settings::RendererBackend::Vulkan);
    UpdateAPIText();
    UpdateGPUAccuracyButton();
    UpdateDockedButton();
    UpdateFilterText();
    UpdateAAText();
    UpdateVolumeUI();
}

// TODO(crueter): Use this for game list stuff
void MainWindow::UpdateUISettings() {
    if (!ui->action_Fullscreen->isChecked()) {
        UISettings::values.geometry = saveGeometry();
        UISettings::values.renderwindow_geometry = render_window->saveGeometry();
    }
    UISettings::values.state = saveState();
    UISettings::values.single_window_mode = ui->action_Single_Window_Mode->isChecked();
    UISettings::values.fullscreen = ui->action_Fullscreen->isChecked();
    UISettings::values.show_filter_bar = ui->action_Show_Filter_Bar->isChecked();
    UISettings::values.show_status_bar = status_bar_gate->PlayerChoice();
    UISettings::values.show_perf_overlay = ui->action_Show_Performance_Overlay->isChecked();
    UISettings::values.show_policies_overlay = ui->action_Show_Policies_Overlay->isChecked();

    UISettings::values.first_start = false;

    Settings::values.enable_overlay = ui->action_Enable_Overlay_Applet->isChecked();
}

void MainWindow::UpdateInputDrivers() {
    if (!input_subsystem)
        return;
    input_subsystem->PumpEvents();
}

void MainWindow::HideMouseCursor() {
    if (QtCommon::emu_thread == nullptr && UISettings::values.hide_mouse) {
        mouse_hide_timer.stop();
        ShowMouseCursor();
        return;
    }
    render_window->setCursor(QCursor(Qt::BlankCursor));
}

void MainWindow::ShowMouseCursor() {
    render_window->unsetCursor();
    if (QtCommon::emu_thread != nullptr && UISettings::values.hide_mouse)
        mouse_hide_timer.start();
}

void MainWindow::OnMouseActivity() {
    if (!Settings::values.mouse_panning) {
        ShowMouseCursor();
    }
}

void MainWindow::OnCheckFirmwareDecryption() {
    if (!ContentManager::AreKeysPresent()) {
        const auto res = QtCommon::Frontend::Warning(
            tr("Derivation Components Missing"),
            tr("Decryption keys are missing. Install them now?"),
            QtCommon::Frontend::StandardButton::Yes | QtCommon::Frontend::StandardButton::No);

        if (res == QtCommon::Frontend::StandardButton::Yes)
            OnInstallDecryptionKeys();
    }

    SetFirmwareVersion();
    UpdateMenuState();
}

#ifdef __unix__
void MainWindow::OnCheckGraphicsBackend() {
    const QString platformName = QGuiApplication::platformName();
    const QByteArray qtPlatform = qgetenv("QT_QPA_PLATFORM");

    if (platformName == QStringLiteral("xcb") || qtPlatform == "xcb")
        return;

    const bool isWayland =
        platformName.startsWith(QStringLiteral("wayland"), Qt::CaseInsensitive) ||
        qtPlatform.startsWith("wayland");
    if (!isWayland)
        return;

    const bool currently_hidden = UISettings::values.gui_hide_backend_warning.GetValue();
    if (currently_hidden)
        return;

    QMessageBox msgbox(this);
    msgbox.setWindowTitle(tr("Wayland Detected!"));
    msgbox.setText(
        tr("Wayland is known to have significant performance issues and mysterious bugs.\n"
           "It's recommended to use X11 instead.\n\n"
           "Would you like to force it for future launches?"));
    msgbox.setIcon(QMessageBox::Warning);

    QPushButton* okButton = msgbox.addButton(tr("Use X11"), QMessageBox::AcceptRole);
    msgbox.addButton(tr("Continue with Wayland"), QMessageBox::RejectRole);
    msgbox.setDefaultButton(okButton);

    QCheckBox* cb = new QCheckBox(tr("Don't show again"), &msgbox);
    cb->setChecked(currently_hidden);
    msgbox.setCheckBox(cb);

    msgbox.exec();

    const bool hide = cb->isChecked();
    if (hide != currently_hidden) {
        UISettings::values.gui_hide_backend_warning.SetValue(hide);
    }

    if (msgbox.clickedButton() == okButton) {
        UISettings::values.gui_force_x11.SetValue(true);
        GraphicsBackend::SetForceX11(true);
        QMessageBox::information(this, tr("Restart Required"),
                                 tr("Restart Vibeden to apply the X11 backend."));
    }
}
#endif

bool MainWindow::CheckFirmwarePresence() {
    return FirmwareManager::CheckFirmwarePresence(*QtCommon::system.get());
}

void MainWindow::SetFirmwareVersion() {
    const auto pair = FirmwareManager::GetFirmwareVersion(*QtCommon::system.get());
    const auto firmware_data = pair.first;
    const auto result = pair.second;

    if (result.IsError() || !CheckFirmwarePresence()) {
        LOG_INFO(Frontend, "Installed firmware: No firmware available");
        ui->menu_Applets->setEnabled(false);
        ui->menu_Create_Shortcuts->setEnabled(false);
        firmware_label->setVisible(false);
        return;
    }

    firmware_label->setVisible(true);
    ui->menu_Applets->setEnabled(true);
    ui->menu_Create_Shortcuts->setEnabled(true);

    const std::string display_version(firmware_data.display_version.data());
    const std::string display_title(firmware_data.display_title.data());

    LOG_INFO(Frontend, "Installed firmware: {}", display_version);

    firmware_label->setText(QString::fromStdString(display_version));
    firmware_label->setToolTip(QString::fromStdString(display_title));
}

void MainWindow::SetFPSSuffix() {
    switch (Settings::values.current_speed_mode.GetValue()) {
    case Settings::SpeedMode::Slow:
        m_fpsSuffix = tr("Slow");
        break;
    case Settings::SpeedMode::Turbo:
        m_fpsSuffix = tr("Turbo");
        break;
    case Settings::SpeedMode::Standard:
        const bool limited = Settings::values.use_speed_limit.GetValue();
        m_fpsSuffix = limited ? QString{} : tr("Unlocked");
        break;
    }
    if (speed_toggle_action != nullptr) {
        speed_toggle_action->setChecked(Settings::values.use_speed_limit.GetValue());
    }
}

bool MainWindow::SelectRomFSDumpTarget(const FileSys::ContentProvider& installed, u64 program_id,
                                       u64* selected_title_id, u8* selected_content_record_type) {
    using ContentInfo = std::tuple<u64, FileSys::TitleType, FileSys::ContentRecordType>;
    boost::container::flat_set<ContentInfo> available_title_ids;

    const auto RetrieveEntries = [&](FileSys::TitleType title_type,
                                     FileSys::ContentRecordType record_type) {
        const auto entries = installed.ListEntriesFilter(title_type, record_type);
        for (const auto& entry : entries) {
            if (FileSys::GetBaseTitleID(entry.title_id) == program_id &&
                installed.GetEntry(entry)->GetStatus() == Loader::ResultStatus::Success) {
                available_title_ids.insert({entry.title_id, title_type, record_type});
            }
        }
    };

    RetrieveEntries(FileSys::TitleType::Application, FileSys::ContentRecordType::Program);
    RetrieveEntries(FileSys::TitleType::Application, FileSys::ContentRecordType::HtmlDocument);
    RetrieveEntries(FileSys::TitleType::Application, FileSys::ContentRecordType::LegalInformation);
    RetrieveEntries(FileSys::TitleType::AOC, FileSys::ContentRecordType::Data);

    if (available_title_ids.empty()) {
        return false;
    }

    size_t title_index = 0;

    if (available_title_ids.size() > 1) {
        QStringList list;
        for (auto& [title_id, title_type, record_type] : available_title_ids) {
            const auto hex_title_id = QString::fromStdString(fmt::format("{:X}", title_id));
            if (record_type == FileSys::ContentRecordType::Program) {
                list.push_back(QStringLiteral("Program [%1]").arg(hex_title_id));
            } else if (record_type == FileSys::ContentRecordType::HtmlDocument) {
                list.push_back(QStringLiteral("HTML document [%1]").arg(hex_title_id));
            } else if (record_type == FileSys::ContentRecordType::LegalInformation) {
                list.push_back(QStringLiteral("Legal information [%1]").arg(hex_title_id));
            } else {
                list.push_back(
                    QStringLiteral("DLC %1 [%2]").arg(title_id & 0x7FF).arg(hex_title_id));
            }
        }

        bool ok;
        const auto res = QInputDialog::getItem(
            this, tr("Select RomFS Dump Target"),
            tr("Please select which RomFS you would like to dump."), list, 0, false, &ok);
        if (!ok) {
            return false;
        }

        title_index = list.indexOf(res);
    }

    const auto& [title_id, title_type, record_type] = *available_title_ids.nth(title_index);
    *selected_title_id = title_id;
    *selected_content_record_type = static_cast<u8>(record_type);
    return true;
}

bool MainWindow::ConfirmClose() {
    if (QtCommon::emu_thread == nullptr ||
        UISettings::values.confirm_before_stopping.GetValue() == ConfirmStop::Ask_Never)
        return true;

    if (!QtCommon::system->GetExitLocked() &&
        UISettings::values.confirm_before_stopping.GetValue() == ConfirmStop::Ask_Based_On_Game)
        return true;

    const auto text = tr("Are you sure you want to close Vibeden?");
    return question(this, tr("Vibeden"), text);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!ConfirmClose()) {
        event->ignore();
        return;
    }

    UpdateUISettings();
    game_list->SaveInterfaceLayout();
    UISettings::SaveWindowState();
    hotkey_registry.SaveHotkeys();

    // Unload controllers early
    controller_dialog->UnloadController();
    game_list->UnloadController();

    // Shutdown session if the emu thread is active...
    if (QtCommon::emu_thread != nullptr)
        ShutdownGame();

    render_window->close();
    multiplayer_state->Close();
    QtCommon::system->HIDCore().UnloadInputDevices();
    Network::Shutdown();

    QWidget::closeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    emit sizeChanged(event->size());
}

void MainWindow::moveEvent(QMoveEvent* event) {
    auto window_frame_height = frameGeometry().height() - geometry().height();
    emit positionChanged(event->pos() - QPoint{0, window_frame_height});
}

static bool IsSingleFileDropEvent(const QMimeData* mime) {
    return mime->hasUrls() && mime->urls().length() == 1;
}

void MainWindow::AcceptDropEvent(QDropEvent* event) {
    if (IsSingleFileDropEvent(event->mimeData())) {
        event->setDropAction(Qt::DropAction::LinkAction);
        event->accept();
    }
}

bool MainWindow::DropAction(QDropEvent* event) {
    if (!IsSingleFileDropEvent(event->mimeData())) {
        return false;
    }

    const QMimeData* mime_data = event->mimeData();
    const QString& filename = mime_data->urls().at(0).toLocalFile();

    if (emulation_running && QFileInfo(filename).suffix() == QStringLiteral("bin")) {
        // Amiibo
        LoadAmiibo(filename);
    } else {
        // Game
        if (ConfirmChangeGame()) {
            BootGame(filename, ApplicationAppletParameters());
        }
    }
    return true;
}

void MainWindow::dropEvent(QDropEvent* event) {
    DropAction(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    AcceptDropEvent(event);
}

void MainWindow::dragMoveEvent(QDragMoveEvent* event) {
    AcceptDropEvent(event);
}

bool MainWindow::ConfirmChangeGame() {
    if (QtCommon::emu_thread == nullptr)
        return true;

    // Use custom question to link controller navigation
    return question(
        this, tr("Vibeden"),
        tr("Are you sure you want to stop the emulation? Any unsaved progress will be lost."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
}

bool MainWindow::ConfirmForceLockedExit() {
    if (QtCommon::emu_thread == nullptr)
        return true;

    const auto text = tr("The currently running application has requested Vibeden to not exit.\n\n"
                         "Would you like to bypass this and exit anyway?");

    return question(this, tr("Vibeden"), text);
}

void MainWindow::RequestGameExit() {
    if (!QtCommon::system->IsPoweredOn())
        return;

    QtCommon::system->SetExitRequested(true);
    QtCommon::system->GetAppletManager().RequestExit();
}

void MainWindow::filterBarSetChecked(bool state) {
    ui->action_Show_Filter_Bar->setChecked(state);
    emit(OnToggleFilterBar());
}

void MainWindow::ApplyImageSourceOrder() {
    // The text order is read by each scan's worker; the image order lives in the media provider.
    game_list->SetImageSourceOrder(
        QtCommon::GameList::ParseMetadataSourceOrder(
            UISettings::values.metadata_image_order.GetValue(),
            QtCommon::GameList::DefaultImageSourceOrder(), "image")
            .order);
}

void MainWindow::UpdateUITheme() {
    // The application's own look changed (the system palette): take the package's styling off, take
    // the new system colors as the originals and put the active theme back on top. The application
    // writes no sheet of its own; the structural one and the theme's come from the applier.
    if (!style_applier) {
        return;
    }
    style_applier->Restore();
    qApp->setStyleSheet({});
    setStyleSheet({});
    style_applier->Rebase();
}

void MainWindow::LoadTranslation() {
    bool loaded;

    if (UISettings::values.language.GetValue().empty()) {
        // If the selected language is empty, use system locale
        loaded = translator.load(QLocale(), {}, {}, QStringLiteral(":/languages/"));
    } else {
        // Otherwise load from the specified file
        loaded = translator.load(QString::fromStdString(UISettings::values.language.GetValue()),
                                 QStringLiteral(":/languages/"));
    }

    if (loaded)
        qApp->installTranslator(&translator);
    else
        UISettings::values.language = std::string("en");
}

void MainWindow::OnLanguageChanged(const QString& locale) {
    if (UISettings::values.language.GetValue() != std::string("en"))
        qApp->removeTranslator(&translator);

    UISettings::values.language = locale.toStdString();
    LoadTranslation();
    ui->retranslateUi(this);
    multiplayer_state->retranslateUi();
    UpdateWindowTitle();
}

void MainWindow::SetDiscordEnabled([[maybe_unused]] bool state) {
#ifdef USE_DISCORD_PRESENCE
    if (state)
        discord_rpc = std::make_unique<DiscordRPC::DiscordImpl>(*QtCommon::system);
    else
        discord_rpc = std::make_unique<DiscordRPC::NullImpl>();
#else
    discord_rpc = std::make_unique<DiscordRPC::NullImpl>();
#endif
    discord_rpc->Update();
}

void MainWindow::SetGamemodeEnabled(bool state) {
    if (emulation_running) {
        if (state)
            Common::FeralGamemode::Start();
        else
            Common::FeralGamemode::Stop();
    }
}

void MainWindow::ApplyThemeFrame() {
    const bool frameless = theme_host != nullptr && !theme_host->NativeFrame();
    if (frameless == windowFlags().testFlag(Qt::FramelessWindowHint)) {
        return;
    }
    if (emulation_running) {
        // Changing the flags recreates the native window under the render surface: done at the stop.
        LOG_INFO(Frontend, "Theme window frame ({}) waits for the emulation to stop",
                 frameless ? "frameless" : "system");
        return;
    }
    DesktopTheme::FrameEdges::SetFrameless(this, frameless);
    delete std::exchange(frame_edges, nullptr);
    if (frameless) {
        frame_edges = new DesktopTheme::FrameEdges(this);
    }
    LOG_INFO(Frontend, "Theme window frame: {}", frameless ? "frameless" : "system");
}

void MainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::WindowStateChange && window_maximize_action != nullptr) {
        window_maximize_action->setChecked(isMaximized());
    }
#ifdef __unix__
    // PaletteChange event appears to only reach so far into the GUI, explicitly asking to
    // UpdateUITheme is a decent work around. Only while the active theme shows the system colors:
    // a package palette is the theme's own.
    if (event->type() == QEvent::PaletteChange && style_applier &&
        style_applier->FollowsSystem()) {
        const QPalette test_palette(qApp->palette());
        // Keeping eye on QPalette::Window to avoid looping. QPalette::Text might be useful too
        static QColor last_window_color;
        const QColor window_color = test_palette.color(QPalette::Active, QPalette::Window);
        if (last_window_color != window_color) {
            UpdateUITheme();
        }
        last_window_color = window_color;
    }
#endif // __unix__
    QWidget::changeEvent(event);
}

Service::AM::FrontendAppletParameters MainWindow::ApplicationAppletParameters() {
    return Service::AM::FrontendAppletParameters{
        .applet_id = Service::AM::AppletId::Application,
        .applet_type = Service::AM::AppletType::Application,
    };
}

Service::AM::FrontendAppletParameters MainWindow::LibraryAppletParameters(
    u64 program_id, Service::AM::AppletId applet_id) {
    return Service::AM::FrontendAppletParameters{
        .program_id = program_id,
        .applet_id = applet_id,
        .applet_type = Service::AM::AppletType::LibraryApplet,
    };
}

void VolumeButton::wheelEvent(QWheelEvent* event) {

    int num_degrees = event->angleDelta().y() / 8;
    int num_steps = (num_degrees / 15) * scroll_multiplier;
    // Stated in QT docs: Most mouse types work in steps of 15 degrees, in which case the delta
    // value is a multiple of 120; i.e., 120 units * 1/8 = 15 degrees.

    // The window writes it (SetVolume), like every other volume control.
    const int requested = std::clamp(static_cast<int>(Settings::values.volume.GetValue()) + num_steps, 0, 200);

    scroll_multiplier = (std::min)(MaxMultiplier, scroll_multiplier * 2);
    scroll_timer.start(100); // reset the multiplier if no scroll event occurs within 100 ms

    emit VolumeRequested(requested);
    event->accept();
}

void VolumeButton::ResetMultiplier() {
    scroll_multiplier = 1;
}

#ifdef main
#undef main
#endif

#if !defined(QT_STATICPLUGIN) || defined(__APPLE__)
#define VMA_IMPLEMENTATION 1
#include "video_core/vulkan_common/vma.h"
#endif
