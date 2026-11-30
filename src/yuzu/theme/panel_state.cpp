// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/panel_state.h"

#include <algorithm>
#include <array>
#include <utility>

namespace DesktopTheme {
namespace {

constexpr std::array<std::pair<PanelState, std::string_view>, 3> Names{{
    {PanelState::Open, "open"},
    {PanelState::Collapsed, "collapsed"},
    {PanelState::Closed, "closed"},
}};

bool ValidId(std::string_view id) {
    return !id.empty() && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

std::vector<std::string_view> Split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t begin = 0;
    while (true) {
        const auto end = text.find(separator, begin);
        parts.push_back(text.substr(begin, end == std::string_view::npos ? end : end - begin));
        if (end == std::string_view::npos) {
            return parts;
        }
        begin = end + 1;
    }
}

} // namespace

PanelState NextPanelState(PanelState state, PanelEvent event) {
    switch (event) {
    case PanelEvent::Toggle:
        return state == PanelState::Open ? PanelState::Collapsed : PanelState::Open;
    case PanelEvent::Close:
        return PanelState::Closed;
    case PanelEvent::Show:
        break;
    }
    return PanelState::Open;
}

std::string_view PanelStateName(PanelState state) {
    return std::ranges::find(Names, state, &std::pair<PanelState, std::string_view>::first)->second;
}

std::optional<PanelState> PanelStateFromName(std::string_view name) {
    const auto it = std::ranges::find(Names, name, &std::pair<PanelState, std::string_view>::second);
    if (it == Names.end()) {
        return std::nullopt;
    }
    return it->first;
}

PanelStates ParsePanelStates(std::string_view text, std::vector<std::string>& problems) {
    PanelStates out;
    if (text.empty()) {
        return out;
    }
    for (const auto entry : Split(text, '|')) {
        const auto eq = entry.find('=');
        const auto package = entry.substr(0, eq);
        bool ok = eq != std::string_view::npos && ValidId(package) && !out.contains(package);
        PanelIdStates panels;
        if (ok) {
            for (const auto item : Split(entry.substr(eq + 1), '+')) {
                const auto colon = item.find(':');
                const auto id = item.substr(0, colon);
                // "open" is the default and never written; reading it back would be a stale value.
                const auto state = colon == std::string_view::npos
                                       ? std::nullopt
                                       : PanelStateFromName(item.substr(colon + 1));
                if (!ValidId(id) || !state || *state == PanelState::Open || panels.contains(id)) {
                    ok = false;
                    break;
                }
                panels.emplace(std::string(id), *state);
            }
        }
        if (!ok) {
            problems.push_back("theme_panel_states: entry '" + std::string(entry) +
                               "' dropped (expected <package>=<panel>:collapsed|closed+..., once per "
                               "package and panel)");
            continue;
        }
        out.emplace(std::string(package), std::move(panels));
    }
    return out;
}

std::string FormatPanelStates(const PanelStates& states) {
    std::string out;
    for (const auto& [package, panels] : states) {
        std::string list;
        for (const auto& [id, state] : panels) {
            if (state == PanelState::Open) {
                continue;
            }
            if (!list.empty()) {
                list += '+';
            }
            list += id + ':' + std::string(PanelStateName(state));
        }
        if (list.empty()) {
            continue;
        }
        if (!out.empty()) {
            out += '|';
        }
        out += package + '=' + list;
    }
    return out;
}

void StorePanelState(PanelStates& states, std::string_view package, std::string_view panel,
                     PanelState state) {
    auto it = states.find(package);
    if (state == PanelState::Open) {
        if (it != states.end()) {
            if (const auto p = it->second.find(panel); p != it->second.end()) {
                it->second.erase(p);
            }
            if (it->second.empty()) {
                states.erase(it);
            }
        }
        return;
    }
    if (it == states.end()) {
        it = states.emplace(std::string(package), PanelIdStates{}).first;
    }
    it->second.insert_or_assign(std::string(panel), state);
}

PanelState LookupPanelState(const PanelStates& states, std::string_view package,
                            std::string_view panel) {
    const auto it = states.find(package);
    if (it == states.end()) {
        return PanelState::Open;
    }
    const auto p = it->second.find(panel);
    return p == it->second.end() ? PanelState::Open : p->second;
}

} // namespace DesktopTheme
