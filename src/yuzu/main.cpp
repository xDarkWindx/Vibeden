// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QApplication>
#include "startup_checks.h"

#if YUZU_ROOM
#include <cstring>
#include "dedicated_room/yuzu_room.h"
#endif
#ifdef __unix__
#include "qt_common/gui_settings.h"
#endif

#ifndef _WIN32
#include <sys/resource.h>
#endif

#if defined(__APPLE__)
#include <climits>
#include <cstdlib>
#include <cstring>
#endif

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "common/fs/path_util.h"
#include "frontend_common/metadata_scraper/https_transport.h"
#include "frontend_common/metadata_scraper/scraper.h"
#include "main_window.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/validate_cli.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// The command-line modes print to the shell that started them.
static void AttachParentConsole() {
#ifdef _WIN32
    // vibeden.exe is a GUI-subsystem program: take the console of the shell that started it, unless
    // the output is already redirected to a file or a pipe. The check must happen BEFORE
    // AttachConsole: on Windows 8+ the attach fills in the standard handles itself, so looking
    // afterwards always finds a valid handle and std::cout would stay silent in an unredirected
    // cmd/PowerShell window.
    const auto std_handle_unusable = [](DWORD which) {
        const HANDLE handle = GetStdHandle(which);
        return handle == nullptr || handle == INVALID_HANDLE_VALUE ||
               GetFileType(handle) == FILE_TYPE_UNKNOWN;
    };
    const bool out_unusable = std_handle_unusable(STD_OUTPUT_HANDLE);
    const bool err_unusable = std_handle_unusable(STD_ERROR_HANDLE);
    if ((out_unusable || err_unusable) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        // The CRT FILE objects still point at the dead handles, so reopen them on the console.
        if (out_unusable && std::freopen("CONOUT$", "w", stdout) != nullptr) {
            std::cout.clear();
        }
        if (err_unusable && std::freopen("CONOUT$", "w", stderr) != nullptr) {
            std::cerr.clear();
        }
    }
#endif
}

// `--validate-theme <folder>` or `--validate-theme=<folder>`: validates a theme package and exits
// before any window, settings or Vulkan check. Returns -1 when the command line does not ask for it.
static int RunValidateTheme(int argc, char* argv[]) {
    constexpr std::string_view option = "--validate-theme";
    bool requested = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        requested = requested || arg == option || arg.starts_with("--validate-theme=");
    }
    if (!requested) {
        return -1;
    }
    AttachParentConsole();
    // The folder is read from the Qt arguments: argv is the ANSI code page on Windows.
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    std::filesystem::path folder;
    for (qsizetype i = 1; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--validate-theme")) {
            if (i + 1 < args.size()) {
                folder = std::filesystem::path(args[i + 1].toStdU16String());
            }
            break;
        }
        if (args[i].startsWith(QLatin1String("--validate-theme="))) {
            folder = std::filesystem::path(
                args[i].mid(static_cast<qsizetype>(option.size()) + 1).toStdU16String());
            break;
        }
    }
    const auto image_validator = +[](const std::filesystem::path& path, std::string& error) {
        return !DesktopTheme::ReadPackageImage(path, error).isNull();
    };
    const int code = DesktopTheme::ValidateThemeFolder(folder, std::cout, image_validator);
    std::cout.flush();
    return code;
}

// `--scrape-metadata ...` (8.24): fills the scraper's layer (scraped/) of the library metadata
// from ScreenScraper and TheGamesDB and exits, before settings are loaded (hence --lang). Returns
// -1 when the command line does not ask for it.
static int RunScrapeMetadata(int argc, char* argv[]) {
    bool requested = false;
    for (int i = 1; i < argc; ++i) {
        requested = requested || std::string_view(argv[i]) == "--scrape-metadata";
    }
    if (!requested) {
        return -1;
    }
    AttachParentConsole();
    // Titles and the list path come from the Qt arguments as UTF-8: argv is the ANSI code page
    // on Windows.
    QCoreApplication app(argc, argv);
    const QStringList qt_args = app.arguments();
    std::vector<std::string> args;
    for (qsizetype i = 1; i < qt_args.size(); ++i) {
        args.push_back(qt_args[i].toStdString());
    }
    const auto transport = MetadataScraper::MakeHttpsTransport();
    const auto clock = MetadataScraper::MakeSystemClock();
    const MetadataScraper::Environment environment{
        Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir), *transport, *clock,
        [](const char* name) -> std::optional<std::string> {
            // Read as UTF-16 on Windows and handed over as UTF-8.
            const QString value = qEnvironmentVariable(name);
            if (value.isEmpty()) {
                return std::nullopt;
            }
            return value.toStdString();
        }};
    const int code = MetadataScraper::RunScrapeCommand(args, environment, std::cout);
    std::cout.flush();
    return code;
}

#ifdef _WIN32
#include <QScreen>

static void OverrideWindowsFont() {
    // Qt5 chooses these fonts on Windows and they have fairly ugly alphanumeric/cyrillic characters
    // Asking to use "MS Shell Dlg 2" gives better other chars while leaving the Chinese Characters.
    const QString startup_font = QApplication::font().family();
    const QStringList ugly_fonts = {QStringLiteral("SimSun"), QStringLiteral("PMingLiU")};
    if (ugly_fonts.contains(startup_font)) {
        QApplication::setFont(QFont(QStringLiteral("MS Shell Dlg 2"), 9, QFont::Normal));
    }
}
#endif

static Qt::HighDpiScaleFactorRoundingPolicy GetHighDpiRoundingPolicy() {
#ifdef _WIN32
    // For Windows, we want to avoid scaling artifacts on fractional scaling ratios.
    // This is done by setting the optimal scaling policy for the primary screen.

    // Create a temporary QApplication.
    int temp_argc = 0;
    char** temp_argv = nullptr;
    QApplication temp{temp_argc, temp_argv};

    // Get the current screen geometry.
    const QScreen* primary_screen = QGuiApplication::primaryScreen();
    if (primary_screen == nullptr) {
        return Qt::HighDpiScaleFactorRoundingPolicy::PassThrough;
    }

    const QRect screen_rect = primary_screen->geometry();
    const qreal real_ratio = primary_screen->devicePixelRatio();
    const qreal real_width = std::trunc(screen_rect.width() * real_ratio);
    const qreal real_height = std::trunc(screen_rect.height() * real_ratio);

    // Recommended minimum width and height for proper window fit.
    // Any screen with a lower resolution than this will still have a scale of 1.
    constexpr qreal minimum_width = 1350.0;
    constexpr qreal minimum_height = 900.0;

    const qreal width_ratio = std::max(1.0, real_width / minimum_width);
    const qreal height_ratio = std::max(1.0, real_height / minimum_height);

    // Get the lower of the 2 ratios and truncate, this is the maximum integer scale.
    const qreal max_ratio = std::trunc(std::min(width_ratio, height_ratio));
    return max_ratio > real_ratio ? Qt::HighDpiScaleFactorRoundingPolicy::Round
                                  : Qt::HighDpiScaleFactorRoundingPolicy::Floor;
#else
    // Other OSes should be better than Windows at fractional scaling.
    return Qt::HighDpiScaleFactorRoundingPolicy::PassThrough;
#endif
}

int main(int argc, char* argv[]) {
    if (const int validate_code = RunValidateTheme(argc, argv); validate_code >= 0) {
        return validate_code;
    }
    if (const int scrape_code = RunScrapeMetadata(argc, argv); scrape_code >= 0) {
        return scrape_code;
    }
#if YUZU_ROOM
    bool launch_room = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--room") == 0) {
            launch_room = true;
        }
    }

    if (launch_room) {
        LaunchRoom(argc, argv, true);
        return 0;
    }
#endif

    bool has_broken_vulkan = false;
    bool is_child = false;
    if (CheckEnvVars(&is_child)) {
        return 0;
    }

    if (StartupChecks(argv[0], &has_broken_vulkan,
                      Settings::values.perform_vulkan_check.GetValue())) {
        return 0;
    }

#ifdef YUZU_CRASH_DUMPS
    Breakpad::InstallCrashHandler();
#endif

    // Init settings params
    QCoreApplication::setOrganizationName(QStringLiteral("eden"));
    QCoreApplication::setApplicationName(QStringLiteral("eden"));

    // Increases the maximum open file limit.
    // TODO: This should be common to all frontends.
#ifdef _WIN32
    // MSVCRT limits this to 2048 for some inexplicable (and likely arcane) reason,
    // so we have to account for that as well.
#ifdef __MSVCRT__
    _setmaxstdio(2048);
#else
    _setmaxstdio(8192);
#endif // __MSVCRT__
#elif defined(__unix__) || defined(__APPLE__)
    // Set the max open file limit to 8192, or the hard limit.
    // Most sane systems should not hit the hard limit here.
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        rl.rlim_cur = std::min<rlim_t>(8192, rl.rlim_max);
        setrlimit(RLIMIT_NOFILE, &rl);
    }
#endif // _WIN32

#if defined(__APPLE__)
    // Convert the relative path to an absolute path before the chdir
    char resolved[PATH_MAX];
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-u") == 0 || strcmp(argv[i], "-input-profile") == 0) {
            ++i;
        } else if (argv[i][0] != '-' && argv[i][0] != '/' && realpath(argv[i], resolved)) {
            argv[i] = strdup(resolved);
        }
    }

    // If you start a bundle (binary) on OSX without the Terminal, the working directory is "/".
    // But since we require the working directory to be the executable path for the location of
    // the user folder in the Qt Frontend, we need to cd into that working directory
    const auto bin_path = Common::FS::GetBundleDirectory() / "..";
    chdir(Common::FS::PathToUTF8String(bin_path).c_str());
#endif

#ifdef __unix__
    // Set the DISPLAY variable in order to open web browsers
    // TODO (lat9nq): Find a better solution for AppImages to start external applications
    if (QString::fromLocal8Bit(qgetenv("DISPLAY")).isEmpty()) {
        qputenv("DISPLAY", ":0");
    }

    if (GraphicsBackend::GetForceX11() && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "xcb");

    // Fix the Wayland appId. This needs to match the name of the .desktop file without the .desktop
    // suffix.
    QGuiApplication::setDesktopFileName(QStringLiteral("dev.eden_emu.eden"));
#endif

    auto rounding_policy = GetHighDpiRoundingPolicy();
    QApplication::setHighDpiScaleFactorRoundingPolicy(rounding_policy);

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Disables the "?" button on all dialogs. Disabled by default on Qt6.
    QCoreApplication::setAttribute(Qt::AA_DisableWindowContextHelpButton);
#endif

    // Enables the core to make the qt created contexts current on std::threads
    QCoreApplication::setAttribute(Qt::AA_DontCheckOpenGLContextThreadAffinity);

#ifdef _WIN32
    QApplication::setStyle(QStringLiteral("windowsvista"));
#endif

    QApplication app(argc, argv);

#ifdef _WIN32
    OverrideWindowsFont();
#endif

    // Workaround for QTBUG-85409, for Suzhou numerals the number 1 is actually \u3021
    // so we can see if we get \u3008 instead
    // TL;DR all other number formats are consecutive in unicode code points
    // This bug is fixed in Qt6, specifically 6.0.0-alpha1
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    const QLocale locale = QLocale::system();
    if (QStringLiteral("\u3008") == locale.toString(1)) {
        QLocale::setDefault(QLocale::system().name());
    }
#endif

    // Qt changes the locale and causes issues in float conversion using std::to_string() when
    // generating shaders
    setlocale(LC_ALL, "C");

    MainWindow main_window{has_broken_vulkan};
    // After settings have been loaded by GMainWindow, apply the filter
    main_window.show();

    app.connect(&app, &QGuiApplication::applicationStateChanged, &main_window, &MainWindow::OnAppFocusStateChanged);
    return app.exec();
}
