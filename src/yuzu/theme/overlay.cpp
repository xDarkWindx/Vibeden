// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/overlay.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>

namespace DesktopTheme {
namespace {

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

std::optional<int> ParseInt(std::string_view text) {
    int value = 0;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (text.empty() || ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

void MergeStyle(OverlayStyle& target, const OverlayStyle& over) {
    if (over.background) {
        target.background = over.background;
    }
    if (over.border) {
        target.border = over.border;
    }
    if (over.radius) {
        target.radius = over.radius;
    }
    if (over.glow) {
        target.glow = over.glow;
    }
    if (over.padding) {
        target.padding = over.padding;
    }
    if (over.gap) {
        target.gap = over.gap;
    }
    for (const auto& [role, color] : over.colors) {
        target.colors.insert_or_assign(role, color);
    }
}

void ApplyPatch(OverlaySettings& settings, const OverlayPatch& patch) {
    if (patch.blocks) {
        settings.blocks = *patch.blocks;
    }
    if (patch.columns) {
        settings.columns = *patch.columns;
    }
    if (patch.graph_position) {
        settings.graph_position = *patch.graph_position;
    }
    if (patch.anchor) {
        settings.anchor = *patch.anchor;
    }
    if (patch.margin) {
        settings.margin = *patch.margin;
    }
    if (patch.scale) {
        settings.scale = *patch.scale;
    }
    if (patch.font) {
        settings.font = *patch.font;
    }
    MergeStyle(settings.style, patch.style);
}

} // namespace

std::string_view OverlayBlockName(OverlayBlock block) {
    return std::ranges::find(OverlayBlockNames, block, &std::pair<OverlayBlock, std::string_view>::first)
        ->second;
}

std::optional<OverlayBlock> OverlayBlockFromName(std::string_view name) {
    const auto it =
        std::ranges::find(OverlayBlockNames, name, &std::pair<OverlayBlock, std::string_view>::second);
    if (it == OverlayBlockNames.end()) {
        return std::nullopt;
    }
    return it->first;
}

std::string_view OverlayAnchorName(OverlayAnchor anchor) {
    return std::ranges::find(OverlayAnchorNames, anchor,
                             &std::pair<OverlayAnchor, std::string_view>::first)
        ->second;
}

std::optional<OverlayAnchor> OverlayAnchorFromName(std::string_view name) {
    const auto it = std::ranges::find(OverlayAnchorNames, name,
                                      &std::pair<OverlayAnchor, std::string_view>::second);
    if (it == OverlayAnchorNames.end()) {
        return std::nullopt;
    }
    return it->first;
}

std::string_view OverlayGraphPositionName(OverlayGraphPosition position) {
    return std::ranges::find(OverlayGraphPositionNames, position,
                             &std::pair<OverlayGraphPosition, std::string_view>::first)
        ->second;
}

std::optional<OverlayGraphPosition> OverlayGraphPositionFromName(std::string_view name) {
    const auto it =
        std::ranges::find(OverlayGraphPositionNames, name,
                          &std::pair<OverlayGraphPosition, std::string_view>::second);
    if (it == OverlayGraphPositionNames.end()) {
        return std::nullopt;
    }
    return it->first;
}

std::variant<OverlaySettings, OverlayResolveError> ResolveOverlay(
    std::string_view package, const OverlayLayer& layer, std::string_view variant,
    const std::map<std::string, std::string>& options) {
    OverlaySettings settings;
    ApplyPatch(settings, layer.base);
    if (!variant.empty()) {
        const auto it = layer.variants.find(variant);
        if (it == layer.variants.end()) {
            return OverlayResolveError{std::string(package),
                                       "$.overlay.variants." + std::string(variant),
                                       "Overlay variant is not declared"};
        }
        ApplyPatch(settings, it->second);
    }
    for (const auto& group : layer.options) {
        const auto picked = options.find(group.id);
        const std::string& id = picked != options.end() ? picked->second : group.default_choice;
        const auto choice = std::ranges::find(group.choices, id, &OverlayOptionChoice::id);
        if (choice == group.choices.end()) {
            return OverlayResolveError{std::string(package),
                                       "$.overlay.options." + group.id + ".choices." + id,
                                       "Overlay option choice is not declared"};
        }
        ApplyPatch(settings, choice->patch);
    }
    for (const auto& [group, value] : options) {
        if (std::ranges::find(layer.options, group, &OverlayOptionGroup::id) == layer.options.end()) {
            return OverlayResolveError{std::string(package), "$.overlay.options." + group,
                                       "Overlay option group is not declared"};
        }
    }
    return settings;
}

OverlaySettings FallbackOverlaySettings() {
    OverlaySettings settings;
    settings.blocks = {OverlayBlock::Frametime, OverlayBlock::Fps,      OverlayBlock::Graph,
                       OverlayBlock::Threads,   OverlayBlock::Policies, OverlayBlock::Stats,
                       OverlayBlock::Header,    OverlayBlock::Tail,     OverlayBlock::Settling,
                       OverlayBlock::Shaders,   OverlayBlock::Vram};
    return settings;
}

std::vector<OverlayRow> LayoutOverlayRows(const std::vector<OverlayBlock>& blocks, int columns,
                                          const std::vector<OverlayBlock>& hidden) {
    std::vector<OverlayBlock> shown;
    for (const auto block : blocks) {
        if (std::ranges::find(hidden, block) == hidden.end()) {
            shown.push_back(block);
        }
    }
    const bool pair = columns >= 2 && std::ranges::find(shown, OverlayBlock::Fps) != shown.end() &&
                      std::ranges::find(shown, OverlayBlock::Frametime) != shown.end();
    std::vector<OverlayRow> rows;
    bool paired = false;
    for (const auto block : shown) {
        const bool figure = block == OverlayBlock::Fps || block == OverlayBlock::Frametime;
        if (pair && figure) {
            if (!paired) {
                // The pair keeps the order the package declared them in.
                const auto first = std::ranges::find_if(shown, [](OverlayBlock b) {
                    return b == OverlayBlock::Fps || b == OverlayBlock::Frametime;
                });
                const auto second = *first == OverlayBlock::Fps ? OverlayBlock::Frametime
                                                                 : OverlayBlock::Fps;
                rows.push_back(OverlayRow{{*first, second}});
                paired = true;
            }
            continue;
        }
        rows.push_back(OverlayRow{{block}});
    }
    return rows;
}

OverlayPoint ClampOverlayPoint(OverlayPoint at, int width, int height, OverlayRect bounds, int keep) {
    const auto axis = [keep](int pos, int size, int start, int length) {
        const int kept = std::min(keep, std::max(size, 0));
        const int low = start + kept - size; // the far edge `kept` inside the start
        const int high = std::max(low, start + length - kept); // the near edge `kept` inside the end
        return std::clamp(pos, low, high);
    };
    return OverlayPoint{axis(at.x, width, bounds.x, bounds.width),
                        axis(at.y, height, bounds.y, bounds.height)};
}

OverlayPoint OverlayPosition(OverlayAnchor anchor, int margin, OverlayRect area, int width,
                             int height, OverlayPoint offset) {
    enum class Side { Start, Center, End };
    Side h = Side::Start;
    Side v = Side::Start;
    switch (anchor) {
    case OverlayAnchor::TopLeft:
        break;
    case OverlayAnchor::Top:
        h = Side::Center;
        break;
    case OverlayAnchor::TopRight:
        h = Side::End;
        break;
    case OverlayAnchor::Left:
        v = Side::Center;
        break;
    case OverlayAnchor::Right:
        h = Side::End;
        v = Side::Center;
        break;
    case OverlayAnchor::BottomLeft:
        v = Side::End;
        break;
    case OverlayAnchor::Bottom:
        h = Side::Center;
        v = Side::End;
        break;
    case OverlayAnchor::BottomRight:
        h = Side::End;
        v = Side::End;
        break;
    }
    const auto place = [margin](Side side, int start, int room, int size) {
        switch (side) {
        case Side::Start:
            return start + margin;
        case Side::Center:
            return start + (room - size) / 2;
        case Side::End:
            break;
        }
        return start + room - size - margin;
    };
    return OverlayPoint{place(h, area.x, area.width, width) + offset.x,
                        place(v, area.y, area.height, height) + offset.y};
}

OverlayHiddenBlocks ParseOverlayHiddenBlocks(std::string_view text,
                                             std::vector<std::string>& problems) {
    OverlayHiddenBlocks out;
    if (text.empty()) {
        return out;
    }
    for (const auto entry : Split(text, '|')) {
        const auto eq = entry.find('=');
        const auto package = entry.substr(0, eq);
        if (eq == std::string_view::npos || !ValidId(package) || out.contains(package)) {
            problems.push_back("overlay_hidden_blocks: entry '" + std::string(entry) +
                               "' dropped (expected <package>=<block>+<block>, once per package)");
            continue;
        }
        std::vector<OverlayBlock> blocks;
        bool ok = true;
        const auto list = entry.substr(eq + 1);
        if (!list.empty()) {
            for (const auto name : Split(list, '+')) {
                const auto block = OverlayBlockFromName(name);
                if (!block || std::ranges::find(blocks, *block) != blocks.end()) {
                    ok = false;
                    break;
                }
                blocks.push_back(*block);
            }
        }
        if (!ok) {
            problems.push_back("overlay_hidden_blocks: entry '" + std::string(entry) +
                               "' dropped (unknown or repeated block)");
            continue;
        }
        out.emplace(std::string(package), std::move(blocks));
    }
    return out;
}

std::string FormatOverlayHiddenBlocks(const OverlayHiddenBlocks& hidden) {
    std::string out;
    for (const auto& [package, blocks] : hidden) {
        if (blocks.empty()) {
            continue;
        }
        if (!out.empty()) {
            out += '|';
        }
        out += package + '=';
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            if (i != 0) {
                out += '+';
            }
            out += OverlayBlockName(blocks[i]);
        }
    }
    return out;
}

OverlayPositions ParseOverlayPositions(std::string_view text, std::vector<std::string>& problems) {
    OverlayPositions out;
    if (text.empty()) {
        return out;
    }
    for (const auto entry : Split(text, '|')) {
        const auto eq = entry.find('=');
        const auto package = entry.substr(0, eq);
        const auto fields = eq == std::string_view::npos ? std::vector<std::string_view>{}
                                                         : Split(entry.substr(eq + 1), ',');
        OverlayPlayerPosition position;
        bool ok = ValidId(package) && !out.contains(package) && fields.size() == 3;
        if (ok && !fields[0].empty()) {
            position.anchor = OverlayAnchorFromName(fields[0]);
            ok = position.anchor.has_value();
        }
        // A screen is far smaller than this; a bigger offset is a corrupted value, not a position.
        constexpr int Limit = 32767;
        const auto x = ok ? ParseInt(fields[1]) : std::nullopt;
        const auto y = ok ? ParseInt(fields[2]) : std::nullopt;
        ok = ok && x && y && std::abs(*x) <= Limit && std::abs(*y) <= Limit;
        if (!ok) {
            problems.push_back("overlay_positions: entry '" + std::string(entry) +
                               "' dropped (expected <package>=<anchor or empty>,<x>,<y>, once per "
                               "package)");
            continue;
        }
        position.offset = OverlayPoint{*x, *y};
        out.emplace(std::string(package), position);
    }
    return out;
}

std::string FormatOverlayPositions(const OverlayPositions& positions) {
    std::string out;
    for (const auto& [package, position] : positions) {
        if (position == OverlayPlayerPosition{}) {
            continue;
        }
        if (!out.empty()) {
            out += '|';
        }
        out += package + '=' +
               (position.anchor ? std::string(OverlayAnchorName(*position.anchor)) : std::string{}) +
               ',' + std::to_string(position.offset.x) + ',' + std::to_string(position.offset.y);
    }
    return out;
}

} // namespace DesktopTheme
