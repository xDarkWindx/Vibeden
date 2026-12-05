// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The player's state of each `panel` node (desenho-tecnico-ui-temas.md 8.4 item 2), kept per UI
// package like the overlay's hidden blocks. Nothing here uses Qt.
namespace DesktopTheme {

// Open shows the panel; Collapsed only its title bar; Closed hides it until View -> Themes -> Panels.
enum class PanelState { Open, Collapsed, Closed };
// Toggle: the `panel-toggle:<id>` command and the "_" button. Close: the "x" button. Show: the menu.
enum class PanelEvent { Toggle, Close, Show };

// Toggle opens a collapsed or closed panel and collapses an open one; Close and Show set the state.
[[nodiscard]] PanelState NextPanelState(PanelState state, PanelEvent event);

[[nodiscard]] std::string_view PanelStateName(PanelState state);
[[nodiscard]] std::optional<PanelState> PanelStateFromName(std::string_view name);

// Per package, per panel ID; an open panel is not stored (it is the default).
using PanelIdStates = std::map<std::string, PanelState, std::less<>>;
using PanelStates = std::map<std::string, PanelIdStates, std::less<>>;

// UISettings theme_panel_states, one line that survives the ini transforms:
//   "emuamp=perf:collapsed+controls:closed|other=side:closed"
// The parse keeps every entry it can read and returns one message per entry it dropped.
[[nodiscard]] PanelStates ParsePanelStates(std::string_view text, std::vector<std::string>& problems);
[[nodiscard]] std::string FormatPanelStates(const PanelStates& states);

// Records `state` for one panel; an open one is erased, and so is a package left without entries.
void StorePanelState(PanelStates& states, std::string_view package, std::string_view panel,
                     PanelState state);
[[nodiscard]] PanelState LookupPanelState(const PanelStates& states, std::string_view package,
                                          std::string_view panel);

} // namespace DesktopTheme
