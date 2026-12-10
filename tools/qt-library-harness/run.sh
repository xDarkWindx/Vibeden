#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
cd "$here/../.."
python3 tools/qt-library-harness/qt_lint.py
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 - "$out" <<'PY'
from pathlib import Path
import sys

main = Path("src/yuzu/main_window.cpp").read_text()
properties = Path("src/yuzu/configuration/configure_per_game.cpp").read_text()
output = Path(sys.argv[1])

def method(source, name, owner, fixture):
    begin = source.index(name)
    return source[begin:source.index("\n}", begin) + 2].replace(owner + "::", fixture + "::", 1)

def wiring(signal, fixture):
    line = next(line for line in main.splitlines() if f"connect(game_list, &GameList::{signal}," in line)
    return line.replace("MainWindow::", fixture + "::")

(output / "boot_slot.inc").write_text(
    "BootReceiver::BootReceiver(GameList* list) : game_list(list) {\n"
    + wiring("BootGame", "BootReceiver") + "\n}\n"
    + method(main, "void MainWindow::BootGameFromList", "MainWindow", "BootReceiver") + "\n"
    + method(main, "Service::AM::FrontendAppletParameters MainWindow::ApplicationAppletParameters",
             "MainWindow", "BootReceiver") + "\n"
)
(output / "visibility.inc").write_text(
    "LibraryVisibility::LibraryVisibility(GameList* list, GameListPlaceholder* placeholder)\n"
    "    : game_list(list), game_list_placeholder(placeholder) {\n"
    + wiring("ShowList", "LibraryVisibility") + "\n}\n"
    + method(main, "void MainWindow::OnGameListShowList", "MainWindow", "LibraryVisibility") + "\n"
)
(output / "properties.inc").write_text(
    method(main, "void MainWindow::OnGameListOpenPerGameProperties", "MainWindow", "PropertiesWindow") + "\n"
    + method(properties, "void ConfigurePerGame::LoadFromFile", "ConfigurePerGame", "PropertiesDialog") + "\n"
    + method(properties, "void ConfigurePerGame::LoadConfiguration", "ConfigurePerGame", "PropertiesDialog") + "\n"
)
# 8.20 items 2 and 7 and 8.22 items 1, 4 and 5: the window's registry entries, single write paths and
# native syncs, as written in main_window.cpp.
(output / "native_settings.inc").write_text(
    "".join(method(main, "void MainWindow::" + name, "MainWindow", "NativeSettings") + "\n"
            for name in ("InitializeThemeSettings", "UpdateVSyncOptions", "SetVSyncMode", "SetVolume",
                         "SetAntiAliasing", "UpdateAAText", "UpdateVolumeUI"))
)
(output / "theme_choice.inc").write_text(
    method(main, "static const char* GameListModeName", "MainWindow", "MainWindow") + "\n"
    + method(main, "DesktopTheme::ThemeChoice MainWindow::ReadThemeChoice",
             "MainWindow", "ThemeChoiceReceiver") + "\n"
)

PY

: "${QT_CFLAGS:=$(pkg-config --cflags Qt6Widgets Qt6DBus Qt6Test)}"
: "${QT_LIBS:=$(pkg-config --libs Qt6Widgets Qt6DBus Qt6Test)}"
: "${QT_MOC:=$(pkg-config --variable=libexecdir Qt6Core)/moc}"
: "${QT_UIC:=$(dirname "$QT_MOC")/uic}"
: "${QT_RCC:=$(dirname "$QT_MOC")/rcc}"
# The shipped theme packages, read from ":/themes/" as the app reads them.
"$QT_RCC" -name themes src/yuzu/theme/themes.qrc -o "$out/qrc_themes.cpp"
"$QT_UIC" src/yuzu/configuration/configure_per_game.ui -o "$out/ui_configure_per_game.h"
for header in src/yuzu/render/overlay_view.h src/yuzu/theme/appearance_picker.h src/yuzu/theme/commands.h src/yuzu/theme/setting_registry.h src/yuzu/theme/controller_router.h src/yuzu/theme/media_provider.h src/yuzu/theme/search_keyboard.h src/yuzu/theme/leaves.h src/yuzu/theme/panel.h src/yuzu/theme/status_leaf.h src/yuzu/theme/theme_host.h src/yuzu/game/game_list.h src/yuzu/game/game_tree.h src/yuzu/game/game_grid.h \
    src/yuzu/game/game_card.h src/yuzu/game/game_row.h src/yuzu/game/carousel.h src/yuzu/game/search_field.h \
    src/yuzu/util/controller_navigation.h src/qt_common/game_list/model.h src/qt_common/game_list/worker.h; do
    # shellcheck disable=SC2086
    "$QT_MOC" -Isrc -Isrc/yuzu $QT_CFLAGS "$header" -o "$out/moc_$(basename "$header" .h).cpp"
done

# shellcheck disable=SC2086
"${CXX:-c++}" -std=c++23 -O0 -g0 -fPIC -pthread -DFMT_HEADER_ONLY -DCANNOT_EXPLICITLY_INSTANTIATE -DQT_NO_CAST_FROM_ASCII -DQT_NO_CAST_TO_ASCII -ffunction-sections \
    -fdata-sections -Wl,--gc-sections -Isrc -Isrc/yuzu -I"$out" -I"${JSON_INCLUDE:-/usr/include}" $QT_CFLAGS \
    src/yuzu/game/game_list.cpp src/yuzu/game/game_tree.cpp src/yuzu/game/game_grid.cpp \
    src/yuzu/game/game_card.cpp src/yuzu/game/game_list_projection.cpp \
    src/yuzu/game/carousel.cpp src/yuzu/game/game_row.cpp src/yuzu/game/search_field.cpp \
    src/qt_common/game_list/library_metadata.cpp src/qt_common/game_list/model.cpp \
    src/frontend_common/metadata_scraper/metadata_writer.cpp src/frontend_common/metadata_scraper/text.cpp \
    src/common/settings_common.cpp src/common/fs/fs_util.cpp src/qt_common/util/vk_modes.cpp \
    src/yuzu/theme/appearance_picker.cpp src/yuzu/theme/commands.cpp src/yuzu/theme/setting_registry.cpp src/yuzu/theme/controller_router.cpp src/yuzu/theme/media_provider.cpp src/yuzu/theme/search_keyboard.cpp src/yuzu/theme/host.cpp src/yuzu/theme/look.cpp src/yuzu/theme/panel.cpp src/yuzu/theme/panel_state.cpp src/yuzu/theme/status.cpp src/yuzu/theme/status_bar_gate.cpp src/yuzu/theme/status_leaf.cpp src/yuzu/theme/leaves.cpp src/yuzu/theme/image.cpp src/yuzu/theme/style.cpp src/yuzu/theme/style_apply.cpp src/yuzu/theme/theme_host.cpp src/yuzu/theme/game_surface.cpp src/yuzu/theme/catalog.cpp src/yuzu/theme/choice.cpp src/yuzu/theme/package.cpp src/yuzu/theme/sheet.cpp src/yuzu/theme/manifest.cpp src/yuzu/theme/overlay.cpp src/yuzu/theme/validate_cli.cpp src/yuzu/render/overlay_view.cpp src/yuzu/util/scroll_page.cpp \
    "$here/library.cpp" "$here/properties.cpp" "$here/theme.cpp" "$here/validate_cli.cpp" "$here/overlay.cpp" "$here/status.cpp" "$out"/moc_*.cpp "$out/qrc_themes.cpp" $QT_LIBS -o "$out/library"
QT_QPA_PLATFORM=offscreen "$out/library" "$@"
# The same cases at a 150% screen scale: breakpoints, frames and backgrounds are in logical pixels.
QT_SCALE_FACTOR=1.5 QT_QPA_PLATFORM=offscreen "$out/library" "$@"
