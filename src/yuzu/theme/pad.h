// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMetaType>

namespace DesktopTheme {

// The buttons menu navigation understands, after the controller style (full controller, Joy-Con held
// sideways) has been mapped: A confirms and B goes back on every style.
enum class PadButton { Up, Down, Left, Right, A, B, X, Y, L, R, Minus, Plus, Count };

} // namespace DesktopTheme

Q_DECLARE_METATYPE(DesktopTheme::PadButton)
