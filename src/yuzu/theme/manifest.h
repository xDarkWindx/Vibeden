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

#include "yuzu/theme/overlay.h"

namespace DesktopTheme {

enum class Kind {
    Row, Column, Stack, Actions, LibraryHost, Collection, Search, Details, Text, Image, Hints,
    // UI layer only, at most one each: where the game renders in the single window (6b) and where the
    // performance overlay sits instead of floating over the game.
    GameSurface, Overlay,
    // UI layer only: a titled container the player collapses, closes and shows again (8.4 item 2).
    Panel,
    // UI layer only: one figure of the running game or the host (8.4 item 3), in `field`.
    Status,
    // UI layer only: one emulator setting the player can change (8.20 item 3), in `key`.
    Setting,
};
// When a UI node shows: with no game, with a game running, or always (6b). It narrows `visible`.
enum class VisibleWhen { Always, Idle, Running };
enum class View { Tree, List, Grid, Carousel };
enum class Presentation { Buttons, Menu, IconButtons };
enum class Fit { Contain, Cover };
enum class Align { Start, Center, End };
enum class Emphasis { Normal, Primary };

struct ImageEffect {
    enum class Type { Fade, Fog, Dim };
    Type type{};
    std::vector<std::string> sides;
    int width{0};
    std::string color;
    double amount{0.0};
};

// Nine-slice frame: the image and the four cut distances in pixels (top, right, bottom, left).
struct Frame {
    std::string image;
    std::array<int, 4> slice{};
};

enum class TextAlign { Left, Center, Right };

// The look of a `status` leaf, an `actions` group or a panel's title (8.6 item 1). Every field is
// optional: an omitted one keeps what the layer's style gives.
struct Look {
    // A family name or a font file of the package, as `style.font`; a file is in the package's
    // resources under "font:" + this text.
    std::string font;
    int size{0}; // points, 6 to 48; 0 keeps the inherited size
    std::optional<std::string> color;
    std::optional<std::string> background;
    std::optional<Frame> frame;
    std::optional<Frame> pressed_frame; // `actions` only: the frame of a pressed or checked button
    std::optional<int> padding;
    std::optional<TextAlign> align;
    // Library `text` only (8.8): where the text sits in a box taller than it (`grow`, `minSize`).
    std::optional<Align> vertical_align;
};

// The title bar of a `panel`; an omitted color keeps the window's.
struct PanelTitleBar {
    std::optional<std::string> background;
    std::optional<std::string> text;
    int height{0}; // 0: the height of the title text and buttons
    // 8.6 item 2: the bar's own nine-slice art (with it, `background` fills only behind the title),
    // the "_" and "x" button images ("package:" paths stored as the relative path; empty: the text
    // glyph) and the title's look.
    std::optional<Frame> frame;
    std::string collapse_glyph;
    std::string close_glyph;
    std::optional<Look> look;
};

struct RowField {
    std::string field;
    int line{1};
    Align align{Align::Start};
    int size{24};
    // 8.8 item 1: font, size and color of the field (the color of an entry that is not selected).
    std::optional<Look> look;
};

inline constexpr int CardSizeFit = -1;

struct Node {
    Kind kind{};
    std::string id;
    std::vector<Node> children;
    int grow{};
    int gap{};
    int padding{};
    std::vector<std::string> items;
    // `actions`: the package's text of each button, parallel to `items`; empty keeps the action's own
    // text (8.9 item 1).
    std::vector<std::string> item_labels;
    Presentation presentation{Presentation::Buttons};
    Emphasis emphasis{Emphasis::Normal};
    View view{View::Tree};
    std::string field;
    std::vector<std::string> sources;
    Fit fit{Fit::Contain};
    std::array<Align, 2> align{Align::Center, Align::Center};
    std::vector<ImageEffect> effects;
    // `image`: the corner radius of the drawn picture (8.8 item 3); 0 keeps square corners.
    int radius{0};
    std::vector<RowField> row_fields;
    bool card_rows{false};
    // `collection` (grid and carousel cards): the corner radius of each card's art (8.8 item 3).
    int art_radius{0};
    // `collection` (8.8 item 4): the width of each card's art in pixels; CardSizeFit (carousel) makes
    // the card as tall as the strip; 0 takes the player's game icon size.
    int card_size{0};
    double focus_anchor{0.5};
    double neighbor_scale{1.0};
    double overlap{};
    int visible_neighbors{5};
    double tilt{0.0};
    double tilt_step{0.0};
    std::array<int, 2> min_size{0, 0};
    std::array<int, 2> max_size{0, 0};
    // False hides the node and its subtree; patches change it to fold a panel away in a narrow window.
    bool visible{true};
    VisibleWhen visible_when{VisibleWhen::Always};
    // `panel` only: the package's title (not translated), its frame and title bar, and its buttons.
    std::string title;
    std::optional<Frame> frame;
    PanelTitleBar title_bar;
    bool collapsible{false};
    bool closable{false};
    // `status` only (its field name is in `field`): the label before the value and, for
    // shaderState, the package's text ("{n}" is the count) and color per ShaderState, in its order.
    std::string label;
    std::array<std::optional<std::string>, 4> state_text;
    std::array<std::optional<std::string>, 4> state_color;
    // shaderState only (8.6 item 3): the package image of the light per state (relative path; empty
    // paints the light).
    std::array<std::string, 4> state_image;
    // `status` and `actions` (8.6 item 1), library `text` (8.8 item 1).
    std::optional<Look> look;
    // Library `text` only (8.18). `stars` (rating only) draws `star_count` glyphs from the rating
    // number instead of its text; `star_glyphs` are full, half (empty: round to whole stars) and
    // empty. `icon` is a package image (relative path) left of the text; `prefix` is the package's
    // text before the value. Both collapse with the field.
    bool stars{false};
    int star_count{5};
    std::array<std::string, 3> star_glyphs{"\xE2\x98\x85", "", "\xE2\x98\x86"}; // U+2605 and U+2606 in UTF-8
    std::string icon;
    std::string prefix;
    // `setting` only (8.20 item 3): the public setting ID (setting_ids.h).
    std::string key;
};

struct Breakpoint {
    std::optional<int> max_width;
    std::optional<double> min_aspect;
    std::optional<double> max_aspect;
    Node layout;
};

struct LayoutSet {
    Node base;
    std::vector<Breakpoint> breakpoints;
};

enum class Density { Compact, Normal, Large };
enum class WidgetStyle { Native, Fusion, Windows };

// The icon sets the build embeds (dist/qt_themes/<qt>/icons, served at :/icons/<qt>). One table: the
// reader accepts only these JSON names, and the applier sets the Qt icon theme from the same row.
enum class IconSet { Default, Colorful, Dark, ColorfulDark, MidnightBlue, ColorfulMidnightBlue };
struct IconSetName {
    IconSet set;
    std::string_view json;
    std::string_view qt;
};
inline constexpr std::array<IconSetName, 6> IconSets{{
    {IconSet::Default, "default", "default"},
    {IconSet::Colorful, "colorful", "colorful"},
    {IconSet::Dark, "dark", "qdarkstyle"},
    {IconSet::ColorfulDark, "colorful-dark", "colorful_dark"},
    {IconSet::MidnightBlue, "midnight-blue", "qdarkstyle_midnight_blue"},
    {IconSet::ColorfulMidnightBlue, "colorful-midnight-blue", "colorful_midnight_blue"},
}};
// The set a UI layer without iconSet uses: colorful reads on light and dark surfaces alike.
inline constexpr IconSet DefaultIconSet = IconSet::Colorful;

// An image the package supplies: "package:<relative path>" is stored as the relative path.
struct Background {
    std::string image;
    Fit fit{Fit::Cover};
};

// Colors of one status bar indicator; an omitted color leaves the application's own.
struct StatusChip {
    std::optional<std::string> border;
    std::optional<std::string> text;
};

struct Style {
    std::map<std::string, std::string, std::less<>> colors;
    std::map<std::string, std::string, std::less<>> icons;
    std::string font;
    std::optional<int> radius;
    std::optional<Density> density;
    // UI layer only: the Qt widget style and text antialiasing of the whole application.
    std::optional<WidgetStyle> widget_style;
    std::optional<bool> font_antialias;
    std::optional<IconSet> icon_set; // UI layer only
    std::optional<Background> background; // UI layer only
    std::optional<Frame> frame;
    std::map<std::string, StatusChip, std::less<>> status_chips; // UI layer only
    std::optional<std::array<std::string, 2>> accent_gradient;
    std::optional<int> focus_glow;
    std::optional<std::string> accent_from;
};

// Image node sources are a closed vocabulary: "cover", "screenshot", "logo" and "icon" name the
// entry media chain, and "package:<relative path>" names a replacement file inside the package.
// A `font` that names a file (8.6 item 1) is listed too, with `font` set: the loader checks it as a
// font, not as an image, and keys it "font:<text>".
struct PackageSource {
    std::string json_path;
    std::string resource;
    bool font{false};
};

struct OptionChoice {
    std::string id;
    std::string name; // the package's label; empty shows the ID
    std::string patches_json;
    std::optional<Style> style;
};

struct OptionGroup {
    std::string id;
    std::string name; // the package's label; empty shows the ID
    std::string default_choice;
    std::vector<OptionChoice> choices;
};

struct Warning {
    std::string json_path;
    std::string raw_value;
    std::string used_value;
    std::string message;
};

struct CachedLayout {
    LayoutSet layout;
    std::vector<Warning> pending_warnings;
};

struct Layer {
    Style style;
    std::vector<PackageSource> package_sources;
    std::optional<LayoutSet> layout;
    std::map<std::string, LayoutSet, std::less<>> variants;
    std::vector<OptionGroup> options;
    std::string base_layout_json;
    std::map<std::string, std::string, std::less<>> variant_layout_json;
    std::string breakpoints_json;
    // UI layer only (8.6 item 4): false hides the window's own status bar while this layer is applied.
    bool native_status_bar{true};
    bool native_menu_bar{true};
    mutable std::map<std::string, CachedLayout, std::less<>> resolved_cache;
};

struct Manifest {
    std::string id;
    std::string name;
    std::optional<Layer> ui;
    std::optional<Layer> library;
    std::optional<OverlayLayer> overlay;
};

struct Error {
    std::string path;
    std::string message;
};

struct ParsedManifest {
    Manifest manifest;
    std::vector<Warning> warnings;
};

struct ResolvedLayout {
    const Node* node = nullptr;
    std::string key;
    std::vector<std::string> fallback_logs;
    std::vector<Warning> warnings;
    std::optional<Error> error;
};

struct ResolvedStyleKeys {
    Style style;
    std::string font_key;
    std::string background_key;
    std::string frame_key;
    std::map<std::string, std::string, std::less<>> icon_keys;
};

[[nodiscard]] std::variant<ParsedManifest, Error> ParseManifest(std::string_view bytes);

// Resolves base -> variant -> declared option groups -> breakpoints -> accessibility.
// Resize probes may defer diagnostics until the combination is applied.
// A null `node` indicates a missing variant, a layer without layout, or a composition error.
[[nodiscard]] ResolvedLayout ResolveLayout(const Layer& layer, std::string_view variant,
                                           const std::map<std::string, std::string>& selected_options,
                                           int width, int height,
                                           bool report_warnings = true);

[[nodiscard]] Style ResolveLayerStyle(const Layer& layer,
                                      const std::map<std::string, std::string>& selected_options);

[[nodiscard]] ResolvedStyleKeys ResolveLayerStyleWithKeys(
    const Layer& layer, std::string_view layer_path,
    const std::map<std::string, std::string>& selected_options);

} // namespace DesktopTheme
