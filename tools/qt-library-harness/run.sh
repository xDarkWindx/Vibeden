#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
cd "$here/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 - "$out" <<'PY'
from pathlib import Path
import sys

source = Path("src/yuzu/main_window.cpp").read_text()
output = Path(sys.argv[1])

def method(name):
    begin = source.index(name)
    return source[begin:source.index("\n}", begin) + 2].replace("MainWindow::", "BootReceiver::")

wiring = next(line for line in source.splitlines() if "connect(game_list, &GameList::BootGame," in line)
(output / "boot_slot.inc").write_text(
    "BootReceiver::BootReceiver(GameList* list) : game_list(list) {\n"
    + wiring.replace("MainWindow::", "BootReceiver::") + "\n}\n"
    + method("void MainWindow::BootGameFromList") + "\n"
    + method("Service::AM::FrontendAppletParameters MainWindow::ApplicationAppletParameters") + "\n"
)
PY

: "${QT_CFLAGS:=$(pkg-config --cflags Qt6Widgets Qt6DBus Qt6Test)}"
: "${QT_LIBS:=$(pkg-config --libs Qt6Widgets Qt6DBus Qt6Test)}"
: "${QT_MOC:=$(pkg-config --variable=libexecdir Qt6Core)/moc}"
for header in src/yuzu/game/game_list.h src/yuzu/game/game_tree.h src/yuzu/game/game_grid.h \
    src/yuzu/game/game_card.h src/yuzu/game/carousel.h src/yuzu/game/search_field.h \
    src/yuzu/util/controller_navigation.h src/qt_common/game_list/model.h src/qt_common/game_list/worker.h; do
    # shellcheck disable=SC2086
    "$QT_MOC" -Isrc -Isrc/yuzu $QT_CFLAGS "$header" -o "$out/moc_$(basename "$header" .h).cpp"
done

# shellcheck disable=SC2086
"${CXX:-c++}" -std=c++23 -O0 -g0 -fPIC -pthread -DFMT_HEADER_ONLY -DCANNOT_EXPLICITLY_INSTANTIATE -ffunction-sections \
    -fdata-sections -Wl,--gc-sections -Isrc -Isrc/yuzu -I"$out" $QT_CFLAGS \
    src/yuzu/game/game_list.cpp src/yuzu/game/game_tree.cpp src/yuzu/game/game_grid.cpp \
    src/yuzu/game/game_card.cpp src/yuzu/game/game_list_projection.cpp \
    src/yuzu/game/carousel.cpp src/yuzu/game/search_field.cpp src/qt_common/game_list/model.cpp src/common/settings_common.cpp \
    "$here/library.cpp" "$out"/moc_*.cpp $QT_LIBS -o "$out/library"
QT_QPA_PLATFORM=offscreen "$out/library" "$@"
