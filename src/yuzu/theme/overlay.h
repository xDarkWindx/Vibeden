// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The overlay layer of a theme package (desenho-tecnico-ui-temas.md 8.2): which blocks of the
// performance overlay show, in what order and where, and how they look. The overlay owns the
// metrics and what they mean; a package only selects and styles them. Nothing here uses Qt.
namespace DesktopTheme {

enum class OverlayBlock {
    Header, Fps, Frametime, Graph, Threads, Tail, Settling, Shaders, Vram, Policies, Stats,
    // Host figures (8.4 item 4): process memory, free system memory, process CPU share, free video
    // memory (budget less use).
    Ram, RamFree, Cpu, VramFree,
};
inline constexpr std::array<std::pair<OverlayBlock, std::string_view>, 15> OverlayBlockNames{{
    {OverlayBlock::Header, "header"},
    {OverlayBlock::Fps, "fps"},
    {OverlayBlock::Frametime, "frametime"},
    {OverlayBlock::Graph, "graph"},
    {OverlayBlock::Threads, "threads"},
    {OverlayBlock::Tail, "tail"},
    {OverlayBlock::Settling, "settling"},
    {OverlayBlock::Shaders, "shaders"},
    {OverlayBlock::Vram, "vram"},
    {OverlayBlock::Policies, "policies"},
    {OverlayBlock::Stats, "stats"},
    {OverlayBlock::Ram, "ram"},
    {OverlayBlock::RamFree, "ramFree"},
    {OverlayBlock::Cpu, "cpu"},
    {OverlayBlock::VramFree, "vramFree"},
}};

enum class OverlayAnchor { TopLeft, Top, TopRight, Left, Right, BottomLeft, Bottom, BottomRight };
inline constexpr std::array<std::pair<OverlayAnchor, std::string_view>, 8> OverlayAnchorNames{{
    {OverlayAnchor::TopLeft, "topLeft"},
    {OverlayAnchor::Top, "top"},
    {OverlayAnchor::TopRight, "topRight"},
    {OverlayAnchor::Left, "left"},
    {OverlayAnchor::Right, "right"},
    {OverlayAnchor::BottomLeft, "bottomLeft"},
    {OverlayAnchor::Bottom, "bottom"},
    {OverlayAnchor::BottomRight, "bottomRight"},
}};

enum class OverlayGraphPosition { Inline, Left, Right };
inline constexpr std::array<std::pair<OverlayGraphPosition, std::string_view>, 3>
    OverlayGraphPositionNames{{
        {OverlayGraphPosition::Inline, "inline"},
        {OverlayGraphPosition::Left, "left"},
        {OverlayGraphPosition::Right, "right"},
    }};

[[nodiscard]] std::string_view OverlayBlockName(OverlayBlock block);
[[nodiscard]] std::optional<OverlayBlock> OverlayBlockFromName(std::string_view name);
[[nodiscard]] std::string_view OverlayAnchorName(OverlayAnchor anchor);
[[nodiscard]] std::optional<OverlayAnchor> OverlayAnchorFromName(std::string_view name);
[[nodiscard]] std::string_view OverlayGraphPositionName(OverlayGraphPosition position);
[[nodiscard]] std::optional<OverlayGraphPosition> OverlayGraphPositionFromName(std::string_view name);

struct OverlayBorder {
    std::string color;
    int width{1};
    bool operator==(const OverlayBorder&) const = default;
};

struct OverlayGlow {
    std::string color;
    int radius{0};
    bool operator==(const OverlayGlow&) const = default;
};

// Every field optional: an omitted one keeps what the layer below set, and at the end the overlay's
// own default (the panel takes the window palette, as before the themes).
struct OverlayStyle {
    std::optional<std::string> background;
    std::optional<OverlayBorder> border;
    std::optional<int> radius;
    std::optional<OverlayGlow> glow;
    std::optional<int> padding;
    std::optional<int> gap;
    // Color roles: text, label, graph (the graph's panel), fps, frametime, good, warn, bad.
    std::map<std::string, std::string, std::less<>> colors;
    bool operator==(const OverlayStyle&) const = default;
};
inline constexpr std::array<std::string_view, 8> OverlayColorRoles{
    "text", "label", "graph", "fps", "frametime", "good", "warn", "bad",
};

// What the base, a variant or an option choice declares; omitted fields leave the previous value.
struct OverlayPatch {
    std::optional<std::vector<OverlayBlock>> blocks;
    std::optional<int> columns;
    std::optional<OverlayGraphPosition> graph_position;
    std::optional<OverlayAnchor> anchor;
    std::optional<int> margin;
    std::optional<double> scale;
    std::optional<std::string> font;
    OverlayStyle style;
};

struct OverlayOptionChoice {
    std::string id;
    std::string name; // empty shows the ID
    OverlayPatch patch;
};

struct OverlayOptionGroup {
    std::string id;
    std::string name; // empty shows the ID
    std::string default_choice;
    std::vector<OverlayOptionChoice> choices;
};

struct OverlayLayer {
    OverlayPatch base; // its blocks are always present
    std::map<std::string, OverlayPatch, std::less<>> variants;
    std::vector<OverlayOptionGroup> options;
};

// The overlay as it is drawn: base -> variant -> option groups in declared order.
struct OverlaySettings {
    std::vector<OverlayBlock> blocks;
    int columns{1};
    OverlayGraphPosition graph_position{OverlayGraphPosition::Inline};
    OverlayAnchor anchor{OverlayAnchor::TopLeft};
    int margin{10};
    double scale{1.0};
    std::string font;
    OverlayStyle style;
    bool operator==(const OverlaySettings&) const = default;
};

// The built-in overlay package every saved choice without one uses, and the fallback of the layer.
inline constexpr std::string_view DefaultOverlayPackage = "overlay-padrao";

// What the overlay shows when even the default package did not load (a build defect, logged by the
// caller): every block of the overlay before the themes, in its order, on the window colors (the
// host blocks of 8.4 are opt-in, as in the default package).
[[nodiscard]] OverlaySettings FallbackOverlaySettings();

struct OverlayResolveError {
    std::string package;
    std::string json_path;
    std::string message;
};

// An unknown variant or option value is an error (named by its JSON path); an omitted option takes
// the group's default.
[[nodiscard]] std::variant<OverlaySettings, OverlayResolveError> ResolveOverlay(
    std::string_view package, const OverlayLayer& layer, std::string_view variant,
    const std::map<std::string, std::string>& options);

// One row of the overlay: one block, or two side by side.
struct OverlayRow {
    std::vector<OverlayBlock> cells;
    bool operator==(const OverlayRow&) const = default;
};

// The rows the overlay lays out: the declared blocks less the hidden ones, in order; with two columns
// `fps` and `frametime` share one row, at the place of the first of the two.
[[nodiscard]] std::vector<OverlayRow> LayoutOverlayRows(const std::vector<OverlayBlock>& blocks,
                                                        int columns,
                                                        const std::vector<OverlayBlock>& hidden);

struct OverlayRect {
    int x{0};
    int y{0};
    int width{0};
    int height{0};
};
struct OverlayPoint {
    int x{0};
    int y{0};
    bool operator==(const OverlayPoint&) const = default;
};

// Top-left corner of a panel of `width` x `height` at `anchor` inside `area`, `margin` from the edges it
// touches (centered on the other axis for top, bottom, left and right), moved by the player's `offset`.
[[nodiscard]] OverlayPoint OverlayPosition(OverlayAnchor anchor, int margin, OverlayRect area,
                                           int width, int height, OverlayPoint offset);

// How much of the panel a placement keeps inside the area, whatever the saved drag offset (6b item 4).
inline constexpr int OverlayKeepVisible = 48;
// Moves `at` (top-left of a `width` x `height` panel) so at least `keep` pixels of the panel (all of it
// when smaller) stay inside `bounds` on each axis; a point already that far inside is returned as is.
[[nodiscard]] OverlayPoint ClampOverlayPoint(OverlayPoint at, int width, int height, OverlayRect bounds,
                                             int keep = OverlayKeepVisible);

// The player's per-package settings over what the package declares (UISettings overlay_hidden_blocks
// and overlay_positions). Both are one line of IDs and separators that survive the ini transforms:
//   hidden blocks: "overlay-padrao=graph+threads|neon=vram"
//   positions:     "overlay-padrao=topRight,12,-30|neon=,0,40" (an empty anchor keeps the package's)
struct OverlayPlayerPosition {
    std::optional<OverlayAnchor> anchor;
    OverlayPoint offset;
    bool operator==(const OverlayPlayerPosition&) const = default;
};
using OverlayHiddenBlocks = std::map<std::string, std::vector<OverlayBlock>, std::less<>>;
using OverlayPositions = std::map<std::string, OverlayPlayerPosition, std::less<>>;

// Each parse keeps every entry it can read and returns one message per entry it dropped (the caller
// logs them).
[[nodiscard]] OverlayHiddenBlocks ParseOverlayHiddenBlocks(std::string_view text,
                                                           std::vector<std::string>& problems);
[[nodiscard]] std::string FormatOverlayHiddenBlocks(const OverlayHiddenBlocks& hidden);
[[nodiscard]] OverlayPositions ParseOverlayPositions(std::string_view text,
                                                     std::vector<std::string>& problems);
[[nodiscard]] std::string FormatOverlayPositions(const OverlayPositions& positions);

} // namespace DesktopTheme
