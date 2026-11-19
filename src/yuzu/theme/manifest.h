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

namespace DesktopTheme {

enum class Kind {
    Row, Column, Stack, Actions, LibraryHost, Collection, Search, Details, Text, Image, Hints,
};
enum class View { Tree, List, Grid, Carousel };
enum class Presentation { Buttons, Menu, IconButtons };
enum class Fit { Contain, Cover };

struct Node {
    Kind kind{};
    std::string id;
    std::vector<Node> children;
    int grow{};
    int gap{};
    int padding{};
    std::vector<std::string> items;
    Presentation presentation{Presentation::Buttons};
    View view{View::Tree};
    std::string field;
    std::vector<std::string> sources;
    Fit fit{Fit::Contain};
    double focus_anchor{0.5};
    double neighbor_scale{1.0};
    double overlap{};
    int visible_neighbors{5};
};

struct LayoutSet {
    Node base;
    std::map<int, Node> narrow;
};

enum class Density { Compact, Normal, Large };
enum class WidgetStyle { Native, Fusion, Windows };

// An image the package supplies: "package:<relative path>" is stored as the relative path.
struct Background {
    std::string image;
    Fit fit{Fit::Cover};
};

// Nine-slice frame: the image and the four cut distances in pixels (top, right, bottom, left).
struct Frame {
    std::string image;
    std::array<int, 4> slice{};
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
    std::optional<Background> background; // UI layer only
    std::optional<Frame> frame;
    std::map<std::string, StatusChip, std::less<>> status_chips; // UI layer only
};

// Image node sources are a closed vocabulary: "cover", "screenshot" and "icon" name the entry media chain,
// and "package:<relative path>" names a replacement file inside the package.
struct PackageSource {
    std::string json_path;
    std::string resource;
};

struct Layer {
    Style style;
    std::vector<PackageSource> package_sources;
    std::optional<LayoutSet> layout;
    std::map<std::string, LayoutSet, std::less<>> variants;
};

struct Manifest {
    std::string id;
    std::string name;
    std::optional<Layer> ui;
    std::optional<Layer> library;
};

struct Error {
    std::string path;
    std::string message;
};

[[nodiscard]] std::variant<Manifest, Error> ParseManifest(std::string_view bytes);

// A null result indicates a missing variant or a layer that inherits its base layout.
[[nodiscard]] const Node* ResolveLayout(const Layer& layer, std::string_view variant, int width);

} // namespace DesktopTheme
