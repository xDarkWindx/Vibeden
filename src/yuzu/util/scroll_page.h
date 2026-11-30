// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

class QScrollArea;
class QWidget;

namespace Util {

// Returns the frameless, resizable scroll area that hosts `page`, creating it on first use.
// Settings pages are taller than a 720-logical-pixel screen (4K at 300%), so a tab widget that
// holds them directly forces a dialog minimum height the screen cannot show.
// The page keeps its owner: deleting it removes it from the area, which then stays empty.
QScrollArea* ScrollPage(QWidget* page);

// Clamps `window` to the available geometry of the screen showing `anchor` (or `window`'s own
// screen when `anchor` is null), keeping it resizable below its content size. The cap is the
// window's maximumSize: available area minus the frame, estimated from the style until the native
// window exists. The window is fitted again, and moved back onto the screen, each time it is
// shown and when it changes screen. The first show logs the geometry once (Frontend, info).
void ClampToScreen(QWidget* window, const QWidget* anchor);

} // namespace Util
