// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2014 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>

#include <filesystem>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QTranslator>
#include <qaction.h>

#include "common/common_types.h"
#include "common/settings_enums.h"
#include "frontend_common/content_manager.h"
#include "input_common/drivers/tas_input.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/qt_common.h"
#include "qt_common/util/game.h"
#include "yuzu/hotkeys.h"
#include "yuzu/theme/frontend_return.h"
#include "yuzu/theme/game_surface.h"
#include "yuzu/theme/host_metrics.h"
#include "yuzu/theme/overlay.h"
#include "yuzu/user_data_migration.h"

#ifdef __unix__
#include <QDBusObjectPath>
#include <QSocketNotifier>
#include <QVariant>
#include <QtDBus/QDBusInterface>
#endif

#ifdef ENABLE_UPDATE_CHECKER
#include <QFuture>
#include <QFutureWatcher>
#include "common/net/net.h"
#endif

class QtConfig;
class EmuThread;
class GameList;
namespace DesktopTheme {
class CommandRegistry;
class SettingRegistry;
class ThemeHost;
struct ThemeChoice;
class StyleApplier;
class ControllerRouter;
class StatusBarGate;
} // namespace DesktopTheme
class GImageInfo;
class GRenderWindow;
class LoadingScreen;
class OverlayDialog;
class ControllerDialog;
class QLabel;
class MultiplayerState;
class QPushButton;
class QProgressDialog;
class QSlider;
class QHBoxLayout;
class WaitTreeWidget;
class PerformanceOverlay;
class PoliciesOverlay;
#ifdef HAS_RESHADE
class ConfigurePostProcessing;
#endif
enum class GameListOpenTarget;
enum class DumpRomFSTarget;
class GameListPlaceholder;

class QtAmiiboSettingsDialog;
class QtControllerSelectorDialog;
class QtProfileSelectionDialog;
class QtSoftwareKeyboardDialog;
class QtNXWebEngineView;

namespace VideoCore {
class ShaderNotify;
}
namespace Core {
enum class SystemResultStatus : u32;
} // namespace Core

namespace Core::Frontend {
struct CabinetParameters;
struct ControllerParameters;
struct InlineAppearParameters;
struct InlineTextParameters;
struct KeyboardInitializeParameters;
struct ProfileSelectParameters;
} // namespace Core::Frontend

namespace DiscordRPC {
class DiscordInterface;
}

namespace PlayTime {
class PlayTimeManager;
}

namespace FileSys {
class ContentProvider;
class ManualContentProvider;
class VfsFilesystem;
} // namespace FileSys

namespace InputCommon {
class InputSubsystem;
}

namespace Service::AM {
struct FrontendAppletParameters;
enum class AppletId : u32;
// this causes errors on debian -> enum class AppletProgramId : u64;
} // namespace Service::AM

namespace Service::AM::Frontend {
enum class SwkbdResult : u32;
enum class SwkbdTextCheckResult : u32;
enum class SwkbdReplyType : u32;
enum class WebExitReason : u32;
} // namespace Service::AM::Frontend

namespace Service::NFC {
class NfcDevice;
} // namespace Service::NFC

namespace Service::NFP {
enum class CabinetMode : u8;
} // namespace Service::NFP

namespace Ui {
class MainWindow;
}

enum class EmulatedDirectoryTarget {
    NAND,
    SDMC,
};

namespace VkDeviceInfo {
class Record;
}

class VolumeButton : public QPushButton {
    Q_OBJECT
public:
    explicit VolumeButton(QWidget* parent = nullptr) : QPushButton(parent), scroll_multiplier(1) {
        connect(&scroll_timer, &QTimer::timeout, this, &VolumeButton::ResetMultiplier);
    }

signals:
    // The volume a wheel turn asks for; the window writes it.
    void VolumeRequested(int percent);

protected:
    void wheelEvent(QWheelEvent* event) override;

private slots:
    void ResetMultiplier();

private:
    int scroll_multiplier;
    QTimer scroll_timer;
    constexpr static int MaxMultiplier = 8;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

    /// Max number of recently loaded items to keep track of
    static const int max_recent_files_item = 10;

public:
    void filterBarSetChecked(bool state);
    void UpdateUITheme();
    explicit MainWindow(bool has_broken_vulkan);
    ~MainWindow() override;

    bool DropAction(QDropEvent* event);
    void AcceptDropEvent(QDropEvent* event);

    std::filesystem::path GetShortcutPath(QtCommon::Game::ShortcutTarget target);

signals:

    /**
     * Signal that is emitted when a new EmuThread has been created and an emulation session is
     * about to start. At this time, the core system emulation has been initialized, and all
     * emulation handles and memory should be valid.
     */
    void EmulationStarting();

    /**
     * Signal that is emitted when emulation is about to stop. At this time, the EmuThread and core
     * system emulation handles and memory are still valid, but are about become invalid.
     */
    void EmulationStopping();

    // Signal that tells widgets to update icons to use the current theme
    void UpdateThemedIcons();

    void UpdateInstallProgress();

    void AmiiboSettingsFinished(bool is_success, const std::string& name);

    void ControllerSelectorReconfigureFinished(bool is_success);

    void ErrorDisplayFinished();

    void ProfileSelectorFinishedSelection(std::optional<Common::UUID> uuid);

    void SoftwareKeyboardSubmitNormalText(Service::AM::Frontend::SwkbdResult result,
                                          std::u16string submitted_text, bool confirmed);
    void SoftwareKeyboardSubmitInlineText(Service::AM::Frontend::SwkbdReplyType reply_type,
                                          std::u16string submitted_text, s32 cursor_position);

    void WebBrowserExtractOfflineRomFS();
    void WebBrowserClosed(Service::AM::Frontend::WebExitReason exit_reason, std::string last_url);

    void SigInterrupt();
    void sizeChanged(const QSize& size);
    void positionChanged(const QPoint& pos);
    void statsUpdated(const Core::PerfStatsResults& results,
                      const VideoCore::ShaderNotify& shaders);

public slots:
    void OnLoadComplete();
    void OnExecuteProgram(std::size_t program_index);
    void OnExit();
    void OnSaveConfig();
    void AmiiboSettingsShowDialog(const Core::Frontend::CabinetParameters& parameters,
                                  std::shared_ptr<Service::NFC::NfcDevice> nfp_device);
    void AmiiboSettingsRequestExit();
    void ControllerSelectorReconfigureControllers(
        const Core::Frontend::ControllerParameters& parameters);
    void ControllerSelectorRequestExit();
    void SoftwareKeyboardInitialize(
        bool is_inline, Core::Frontend::KeyboardInitializeParameters initialize_parameters);
    void SoftwareKeyboardShowNormal();
    void SoftwareKeyboardShowTextCheck(
        Service::AM::Frontend::SwkbdTextCheckResult text_check_result,
        std::u16string text_check_message);
    void SoftwareKeyboardShowInline(Core::Frontend::InlineAppearParameters appear_parameters);
    void SoftwareKeyboardHideInline();
    void SoftwareKeyboardInlineTextChanged(Core::Frontend::InlineTextParameters text_parameters);
    void SoftwareKeyboardExit();
    void ErrorDisplayDisplayError(QString error_code, QString error_text);
    void ErrorDisplayRequestExit();
    void ProfileSelectorSelectProfile(const Core::Frontend::ProfileSelectParameters& parameters);
    void ProfileSelectorRequestExit();
    void WebBrowserOpenWebPage(const std::string& main_url, const std::string& additional_args,
                               bool is_local);
    void WebBrowserRequestExit();
    void OnAppFocusStateChanged(Qt::ApplicationState state);
    void OnTasStateChanged();

private:
    /// Updates an action's shortcut and text to reflect an updated hotkey from the hotkey registry.
    void LinkActionShortcut(QAction* action, const QString& action_name,
                            const bool tas_allowed = false);

    void InitializeWidgets();
    void InitializeTheme();
    // `nativeFrame` of the live interface: frameless with resize borders, or the system frame back.
    void ApplyThemeFrame();
    void InitializeThemeSettings();
    // Hands the image source order of UISettings to the game list's media provider (8.16).
    void ApplyImageSourceOrder();
    // Rebuilds the catalog when `reload_catalog`, then applies the saved choice to the window.
    DesktopTheme::ThemeChoice ReadThemeChoice(bool allow_layer_recovery) const;
    void ApplyTheme(bool reload_catalog, bool allow_layer_recovery = true);
    // The widget that stands for the whole library surface (the theme host, or the game list itself).
    QWidget* LibrarySurface() const;
    void InitializeDebugWidgets();
    void InitializeRecentFileMenuActions();

    void SetDefaultUIGeometry();
    void RestoreUIState();

    void ConnectWidgetEvents();
    void ConnectMenuEvents();
    void UpdateMenuState();

    void SetupPrepareForSleep();

    void PreventOSSleep();
    void AllowOSSleep();

    bool LoadROM(const QString& filename, Service::AM::FrontendAppletParameters params);
    void BootGame(const QString& filename, Service::AM::FrontendAppletParameters params,
                  StartGameType with_config = StartGameType::Normal);
    void BootGameFromList(const QString& filename, u64 program_id, StartGameType with_config);
    void ShutdownGame();

    void SetDiscordEnabled(bool state);
    void LoadAmiibo(const QString& filename);

    bool SelectAndSetCurrentUser(const Core::Frontend::ProfileSelectParameters& parameters);

    /**
     * Stores the filename in the recently loaded files list.
     * The new filename is stored at the beginning of the recently loaded files list.
     * After inserting the new entry, duplicates are removed meaning that if
     * this was inserted from \a OnMenuRecentFile(), the entry will be put on top
     * and remove from its previous position.
     *
     * Finally, this function calls \a UpdateRecentFiles() to update the UI.
     *
     * @param filename the filename to store
     */
    void StoreRecentFile(const QString& filename);

    /**
     * Updates the recent files menu.
     * Menu entries are rebuilt from the configuration file.
     * If there is no entry in the menu, the menu is greyed out.
     */
    void UpdateRecentFiles();

    /**
     * If the emulation is running,
     * asks the user if he really want to close the emulator
     *
     * @return true if the user confirmed
     */
    bool ConfirmClose();
    bool ConfirmChangeGame();
    bool ConfirmForceLockedExit();
    void RequestGameExit();
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void moveEvent(QMoveEvent* event) override;

    std::string CreateTASFramesString(
        std::array<size_t, InputCommon::TasInput::PLAYER_NUMBER> frames) const;

#ifdef __unix__
    void SetupSigInterrupts();
    static void HandleSigInterrupt(int);
    void OnSigInterruptNotifierActivated();
#endif
    void SetGamemodeEnabled(bool state);

    Service::AM::FrontendAppletParameters ApplicationAppletParameters();
    Service::AM::FrontendAppletParameters LibraryAppletParameters(u64 program_id,
                                                                  Service::AM::AppletId applet_id);

private slots:
    void OnStartGame();
    void OnRestartGame();
    void OnPauseGame();
    void OnPauseContinueGame();
    void OnStopGame();
    void OnPrepareForSleep(bool prepare_sleep);
    void OnMenuReportCompatibility();
    void OnOpenModsPage();
    void OnOpenUserHandbook();

    /// Called whenever a user selects a game in the game list widget.
    void OnGameListOpenFolder(u64 program_id, GameListOpenTarget target,
                              const std::string& game_path);
    void OnGameListRemoveInstalledEntry(u64 program_id, QtCommon::Game::InstalledEntryType type);
    void OnGameListRemoveFile(u64 program_id, QtCommon::Game::GameListRemoveTarget target,
                              const std::string& game_path);
    void OnGameListRemovePlayTimeData(u64 program_id);
    void OnGameListSetPlayTime(u64 program_id);
    void OnGameListDumpRomFS(u64 program_id, const std::string& game_path, DumpRomFSTarget target);
    void OnGameListVerifyIntegrity(const std::string& game_path);
    void OnGameListCopyTID(u64 program_id);
    void OnGameListCreateShortcut(u64 program_id, const std::string& game_path,
                                  const QtCommon::Game::ShortcutTarget target);
    void OnGameListOpenDirectory(const QString& directory);
    void OnGameListAddDirectory();
    void OnGameListShowList(bool show);
    void OnGameListOpenPerGameProperties(const std::string& file, u64 program_id);
    void OnGameListEditMetadata(const std::string& file, u64 program_id);
    void OnLinkToRyujinx(const u64& program_id);
    void OnMenuLoadFile();
    void OnMenuLoadFolder();
    void IncrementInstallProgress();
    void OnMenuInstallToNAND();
    void OnMenuRecentFile();
    void OnConfigure();
    void OnConfigureTas();
    void OnDecreaseVolume();
    void OnIncreaseVolume();
    void OnMute();
    void OnTasStartStop();
    void OnTasRecord();
    void OnTasReset();
    void OnToggleGraphicsAPI();
    void OnToggleDockedMode();
    void OnToggleGpuAccuracy();
    void OnToggleAdaptingFilter();
    void OnConfigurePerGame();
    void OnLoadAmiibo();
    void OnOpenRootDataFolder();
    void OnOpenNANDFolder();
    void OnOpenSDMCFolder();
    void OnOpenModFolder();
    void OnOpenLogFolder();
    void OnVerifyInstalledContents();
    void OnInstallFirmware();
    void OnInstallFirmwareFromZIP();
    void OnInstallDecryptionKeys();
    void OnAbout();
    void OnEdenDependencies();
    void OnDataDialog();
    void OnToggleFilterBar();
    void OnReloadTheme();
    void OnToggleStatusBar();
    void OnTogglePerfOverlay();
    void OnTogglePoliciesOverlay();
#ifdef HAS_RESHADE
    void OnPostProcessingShaders();
#endif
    void OnGameListRefresh();
    void InitializeHotkeys();
    void ToggleFullscreen();
    bool UsingExclusiveFullscreen();
    void ShowFullscreen();
    void HideFullscreen();
    void ToggleWindowMode();
    // Puts the render window (and the loading screen) where the active composition wants it for the
    // run state, and the visibleWhen nodes with it (desenho-tecnico-ui-temas.md 6b).
    void PlaceGameSurface(bool running);
    // The performance overlay into the theme's overlay slot while the composition shows, else floating.
    void PlacePerformanceOverlay();
    void ResetWindowSize(u32 width, u32 height);
    void ResetWindowSize720();
    void ResetWindowSize900();
    void ResetWindowSize1080();

    void SetGameListMode(Settings::GameListMode mode);
    void CheckIconSize();

    // View -> Themes, rebuilt from the host's catalog each time it opens.
    void PopulateThemesMenu();
    // The one theme apply path for the Configure picker and the Themes menu: a preview that builds
    // is committed (and saved by Committed), one that does not is cancelled and returned as text.
    std::optional<QString> ApplyThemeChoice(const DesktopTheme::ThemeChoice& picked);
    // The overlay layer of the host's current choice, resolved again (after a catalog load or an
    // apply); a package that does not resolve falls back to overlay-padrao for this session, logged.
    void RefreshOverlayTheme();
    // Gives the overlay windows the resolved theme and the player's blocks and position for it.
    void PushOverlayTheme();
    // Reads the player's overlay settings once at start: entries that do not parse are logged and
    // dropped from the setting.
    void ValidateOverlayPlayerSettings();
    // View -> Themes -> Overlay: the blocks and position entries of the active package.
    void AddOverlayPlayerMenus(QMenu* overlay_menu);
    void OpenConfigure(bool appearance_tab);

    void LaunchFirmwareApplet(u64 program_id, std::optional<Service::NFP::CabinetMode> mode);
    void OnCreateHomeMenuDesktopShortcut();
    void OnCreateHomeMenuApplicationMenuShortcut();
    void OnCaptureScreenshot();
    void OnCheckFirmwareDecryption();
#ifdef __unix__
    void OnCheckGraphicsBackend();
#endif
    void OnLanguageChanged(const QString& locale);
    void OnMouseActivity();
    bool OnShutdownBegin();
    void OnShutdownBeginDialog();
    void OnEmulationStopped();
    void OnEmulationStopTimeExpired();

#ifdef ENABLE_UPDATE_CHECKER
    void OnEmulatorUpdateAvailable();
#endif

private:
    void RemovePlayTimeData(u64 program_id);
    bool SelectRomFSDumpTarget(const FileSys::ContentProvider&, u64 program_id,
                               u64* selected_title_id, u8* selected_content_record_type);
    ContentManager::InstallResult InstallNCA(const QString& filename);
    void UpdateWindowTitle(std::string_view title_name = {}, std::string_view title_version = {},
                           std::string_view gpu_vendor = {});
    void OnApplicationChanged(u64 program_id);
    void UpdateDockedButton();
    void UpdateAPIText();
    void UpdateFilterText();
    // The single write path of each setting a theme can show (8.20 item 2): the status bar button,
    // slider, menus, wheel and hotkeys, and a theme control through the registry, all call these.
    void SetAntiAliasing(Settings::AntiAliasing mode);
    void SetVolume(int percent);
    // The theme's only VSync write (8.22 item 4): saved as Configure -> Graphics saves it, read when the
    // swapchain is next created.
    void SetVSyncMode(Settings::VSyncMode mode);
    // Gives the theme the VSync modes the active backend and Vulkan device offer, the same list the
    // dialog shows (8.22 items 1, 2 and 5), and the current value. Never writes.
    void UpdateVSyncOptions();
    // Put the current value on the native control (signals blocked, 8.20 item 7) and tell the
    // theme's setting registry, so a theme control shows the same value.
    void UpdateAAText();
    void UpdatePostShaderText();
    void UpdateVolumeUI();
    void UpdateStatusBar();
    // The theme's `status` leaves (8.4 item 3): the fields a shown leaf names, read from the same
    // sources as the status bar. `results` is null without a game (the idle timer's call).
    void PublishThemeStatus(const Core::PerfStatsResults* results, int shaders_building);
    // Host figures for the overlay blocks and the status leaves, sampled once per update.
    std::optional<DesktopTheme::HostMetrics> SampleHostMetrics(bool wanted);
    void UpdateGPUAccuracyButton();
    void UpdateStatusButtons();
    void UpdateUISettings();
    void UpdateInputDrivers();
    void HideMouseCursor();
    void ShowMouseCursor();
    void OpenURL(const QUrl& url);
    void LoadTranslation();
    void OpenPerGameConfiguration(u64 title_id, const std::string& file_name);
    bool CheckFirmwarePresence();
    void SetFirmwareVersion();
    void SetFPSSuffix();
    /**
     * Open (or not) the right confirm dialog based on current setting and game exit lock
     * @returns true if the player confirmed or the settings do no require it
     */
    bool ConfirmShutdownGame();

    QString GetTasStateDescription() const;
    bool CreateShortcutMessagesGUI(QWidget* parent, int imsg, const QString& game_title);

    /**
     * Mimic the behavior of QMessageBox::question but link controller navigation to the dialog
     * The only difference is that it returns a boolean.
     *
     * @returns true if buttons contains QMessageBox::Yes and the user clicks on the "Yes" button.
     */
    bool question(QWidget* parent, const QString& title, const QString& text,
                  QMessageBox::StandardButtons buttons =
                      QMessageBox::StandardButtons(QMessageBox::Yes | QMessageBox::No),
                  QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

    std::unique_ptr<Ui::MainWindow> ui;

    std::unique_ptr<DiscordRPC::DiscordInterface> discord_rpc;
    std::unique_ptr<PlayTime::PlayTimeManager> play_time_manager;
    std::shared_ptr<InputCommon::InputSubsystem> input_subsystem;

#ifdef ENABLE_UPDATE_CHECKER
    QFuture<std::optional<Common::Net::Release>> update_future;
    QFutureWatcher<std::optional<Common::Net::Release>> update_watcher;
#endif

    MultiplayerState* multiplayer_state = nullptr;

    GRenderWindow* render_window = nullptr;
    GameList* game_list = nullptr;
    DesktopTheme::CommandRegistry* theme_commands = nullptr;
    // Theme commands without a menu entry of their own (8.4 item 1): the speed limit and the mute.
    QAction* speed_toggle_action = nullptr;
    QAction* mute_toggle_action = nullptr;
    QAction* toggle_menu_bar_action = nullptr;
    QAction* window_maximize_action = nullptr;
    QObject* frame_edges = nullptr; // DesktopTheme::FrameEdges while the window is frameless
    // The one setting registry of the program (8.20 item 6), handed to theme_host when it is built.
    DesktopTheme::SettingRegistry* theme_settings = nullptr;
    DesktopTheme::ThemeHost* theme_host = nullptr;
    // Root folder of each external theme package of the loaded catalog (Configure -> UI opens and
    // copies from it), and the opening-time layer recovery the settings tab names until a commit.
    std::map<std::string, std::filesystem::path> theme_external_roots;
    QString theme_recovery_note;
    std::unique_ptr<DesktopTheme::StyleApplier> style_applier;
    // The window's status bar under an interface that brings its own (8.6 item 4).
    std::unique_ptr<DesktopTheme::StatusBarGate> status_bar_gate;
    DesktopTheme::ControllerRouter* controller_router = nullptr;
    DesktopTheme::FrontendReturnMachine frontend_return;
    QPointer<QMenu> frontend_return_menu;
    u64 frontend_return_menu_gen{0};
    std::shared_ptr<std::atomic<bool>> return_filter_alive = std::make_shared<std::atomic<bool>>(true);
    void ConfigureReturnToFrontendFilters();
    void ClearReturnToFrontendFilters();
    void EnterFrontendMenu(u64 session_gen);
    void LeaveFrontendMenu(bool resume);
    void ShowFrontendReturnMenu();
    LoadingScreen* loading_screen = nullptr;
    QTimer shutdown_timer;
    OverlayDialog* shutdown_dialog{};
    PerformanceOverlay* perf_overlay = nullptr;
    std::unique_ptr<DesktopTheme::GameSurfaceHost> game_surface;
    DesktopTheme::SurfaceState game_surface_state;
    // Set by ShowFullscreen and cleared by HideFullscreen: fullscreen shows only the game.
    bool game_fullscreen = false;
    PoliciesOverlay* policies_overlay = nullptr;
    // The resolved overlay layer of the current choice (RefreshOverlayTheme).
    DesktopTheme::OverlaySettings overlay_settings = DesktopTheme::FallbackOverlaySettings();
#ifdef HAS_RESHADE
    ConfigurePostProcessing* post_processing_dialog = nullptr;
#endif

    GameListPlaceholder* game_list_placeholder = nullptr;

    std::vector<VkDeviceInfo::Record> vk_device_records;

    // Status bar elements
    QLabel* message_label = nullptr;
    QLabel* shader_building_label = nullptr;
    QLabel* res_scale_label = nullptr;
    QLabel* emu_speed_label = nullptr;
    QLabel* game_fps_label = nullptr;
    QLabel* emu_frametime_label = nullptr;
    QLabel* tas_label = nullptr;
    QLabel* firmware_label = nullptr;
    QPushButton* gpu_accuracy_button = nullptr;
    QPushButton* renderer_status_button = nullptr;
    QPushButton* refresh_button = nullptr;
    QPushButton* dock_status_button = nullptr;
    QPushButton* filter_status_button = nullptr;
    QPushButton* aa_status_button = nullptr;
    QPushButton* post_shader_status_button = nullptr;
    VolumeButton* volume_button = nullptr;
    QWidget* volume_popup = nullptr;
    QSlider* volume_slider = nullptr;
    QTimer status_bar_update_timer;
    // Theme status leaves without a game (clock, controller): 500 ms, only while a leaf shows.
    QTimer theme_status_timer;
    DesktopTheme::HostSampler host_sampler;
    std::optional<DesktopTheme::HostMetrics> host_last;
    std::chrono::steady_clock::time_point host_last_at{};
    std::uint64_t theme_pipeline_waits = 0; // the stall counter at the previous status update
    // The disk shader cache load (LoadingScreen's progress): loading now, pipelines loaded, end.
    bool shader_cache_loading = false;
    std::uint64_t shader_cache_loaded = 0;
    std::optional<std::uint64_t> shader_cache_finished_ns;
    QString theme_game_title;
    std::chrono::steady_clock::time_point theme_game_started{};

    // Stores what suffix to add to the FPS counter, e.g. Unlocked.
    QString m_fpsSuffix{};

    UserDataMigrator user_data_migrator;
    std::unique_ptr<QtConfig> config;

    // Whether emulation is currently running in yuzu.
    bool emulation_running = false;
    // The path to the game currently running
    QString current_game_path;
    // Whether a user was set on the command line (skips UserSelector if it's forced to show up)
    bool user_flag_cmd_line = false;

    bool auto_paused = false;
    bool auto_muted = false;
    QTimer mouse_hide_timer;
    QTimer update_input_timer;

    // Debugger panes
    ControllerDialog* controller_dialog = nullptr;

    QAction* actions_recent_files[max_recent_files_item];

    HotkeyRegistry hotkey_registry;

    QTranslator translator;

    // Install progress dialog
    QProgressDialog* install_progress = nullptr;

    // Last game booted, used for multi-process apps
    QString last_filename_booted;

    // Applets
    QtAmiiboSettingsDialog* cabinet_applet = nullptr;
    QtControllerSelectorDialog* controller_applet = nullptr;
    QtProfileSelectionDialog* profile_select_applet = nullptr;
    QDialog* error_applet = nullptr;
    QtSoftwareKeyboardDialog* software_keyboard = nullptr;
    QtNXWebEngineView* web_applet = nullptr;

    // True if amiibo file select is visible
    bool is_amiibo_file_select_active{};

    // True if load file select is visible
    bool is_load_file_select_active{};

    // True if TAS recording dialog is visible
    bool is_tas_recording_dialog_active{};

#ifdef __unix__
    QSocketNotifier* sig_interrupt_notifier;
    static std::array<int, 3> sig_interrupt_fds;
#endif

    std::filesystem::path GetEdenCommand();

    void CreateShortcut(const std::string& game_path, const u64 program_id,
                        const std::string& game_title, QtCommon::Game::ShortcutTarget target,
                        std::string arguments, const bool needs_title);

protected:
    void dropEvent(QDropEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
};
