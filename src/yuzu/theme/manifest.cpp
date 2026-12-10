// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/manifest.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "yuzu/theme/command_ids.h"
#include "yuzu/theme/setting_ids.h"
#include "yuzu/theme/sheet.h"
#include "yuzu/theme/status.h"
#include "yuzu/theme/status_chips.h"

namespace DesktopTheme {
namespace {

using Json = nlohmann::ordered_json;

[[noreturn]] void Fail(const std::string& path, std::string message) {
    throw Error{path, std::move(message)};
}

void Require(bool condition, const std::string& path, const char* message) {
    if (!condition) {
        Fail(path, message);
    }
}

bool ValidId(std::string_view id) {
    return !id.empty() && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

std::string String(const Json& object, const char* key, const std::string& path) {
    const auto it = object.find(key);
    Require(it != object.end() && it->is_string(), path + "." + key, "Expected a string");
    return it->get<std::string>();
}

void CheckKeys(const Json& object, std::initializer_list<std::string_view> keys,
               const std::string& path) {
    Require(object.is_object(), path, "Expected an object");
    for (const auto& [key, _] : object.items()) {
        Require(std::ranges::find(keys, key) != keys.end(), path + "." + key, "Unknown property");
    }
}

template <typename Enum>
Enum ChoiceOf(std::string_view name, const std::string& where,
              std::initializer_list<std::pair<std::string_view, Enum>> choices) {
    for (const auto& [label, value] : choices) {
        if (label == name) {
            return value;
        }
    }
    // Say what is accepted here: an agent fixing a package from the message has no other source.
    std::string message = "Unknown value; accepted: ";
    for (const auto& choice : choices) {
        message += std::string(choice.first) + ", ";
    }
    message.resize(message.size() - 2);
    Fail(where, std::move(message));
}

template <typename Enum>
Enum Choice(const Json& object, const char* key, const std::string& path,
            std::initializer_list<std::pair<std::string_view, Enum>> choices) {
    return ChoiceOf(String(object, key, path), path + "." + key, choices);
}

std::string FormatBound(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

double Number(const Json& object, const char* key, const std::string& path, double minimum,
              double maximum, bool integer) {
    const auto& value = object.at(key);
    Require(value.is_number() && (!integer || value.is_number_integer()), path + "." + key,
            "Expected a number of the required type");
    const auto number = value.get<double>();
    if (number < minimum || number > maximum) {
        Fail(path + "." + key, "Value out of range; accepted: " + FormatBound(minimum) + " to " +
                                   FormatBound(maximum));
    }
    return number;
}

double ClampedNumber(std::vector<Warning>* warnings, const Json& object, const char* key,
                     const std::string& path, double minimum, double maximum, bool integer,
                     const char* message = "Value clamped to safe range") {
    const auto& value = object.at(key);
    const auto prop = path + "." + key;
    Require(value.is_number() && (!integer || value.is_number_integer()), prop,
            "Expected a number of the required type");
    if (integer) {
        std::string raw_str;
        const auto min_i = static_cast<std::int64_t>(minimum);
        const auto max_i = static_cast<std::int64_t>(maximum);
        std::int64_t clamped_i = 0;
        if (value.is_number_unsigned()) {
            const auto uval = value.get<std::uint64_t>();
            raw_str = std::to_string(uval);
            const auto umax = max_i > 0 ? static_cast<std::uint64_t>(max_i) : 0ULL;
            const auto umin = min_i > 0 ? static_cast<std::uint64_t>(min_i) : 0ULL;
            if (uval > umax) {
                clamped_i = max_i;
            } else if (uval < umin) {
                clamped_i = min_i;
            } else {
                clamped_i = static_cast<std::int64_t>(uval);
            }
        } else {
            const auto ival = value.get<std::int64_t>();
            raw_str = std::to_string(ival);
            clamped_i = std::clamp(ival, min_i, max_i);
        }
        const std::string used_str = std::to_string(clamped_i);
        if (raw_str != used_str && warnings != nullptr) {
            warnings->push_back(Warning{prop, raw_str, used_str, message});
        }
        return static_cast<double>(clamped_i);
    }
    const double number = value.get<double>();
    const double clamped = std::clamp(number, minimum, maximum);
    if (clamped != number && warnings != nullptr) {
        warnings->push_back(
            Warning{prop, std::to_string(number), std::to_string(clamped), message});
    }
    return clamped;
}

std::vector<std::string> Strings(const Json& object, const char* key, const std::string& path) {
    const auto it = object.find(key);
    const auto property = path + "." + key;
    Require(it != object.end() && it->is_array() && !it->empty(), property,
            "Expected a nonempty array");
    std::vector<std::string> result;
    for (const auto& value : *it) {
        Require(value.is_string() && !value.get_ref<const std::string&>().empty(),
                property + "[" + std::to_string(result.size()) + "]", "Expected a nonempty string");
        result.push_back(value.get<std::string>());
    }
    return result;
}

bool ValidHexColor(std::string_view color, bool allow_alpha, bool require_alpha = false) {
    const bool length_ok = require_alpha ? color.size() == 9
                                         : (color.size() == 7 || (allow_alpha && color.size() == 9));
    const auto hex = [](char c) {
        return std::string_view("0123456789abcdefABCDEF").find(c) != std::string_view::npos;
    };
    return length_ok && !color.empty() && color.front() == '#' &&
           std::ranges::all_of(color.substr(1), hex);
}

Align ParseAlignValue(const std::string& name, const std::string& path) {
    if (name == "start") {
        return Align::Start;
    }
    if (name == "center") {
        return Align::Center;
    }
    if (name == "end") {
        return Align::End;
    }
    Fail(path, "Unknown align value");
}

std::array<int, 2> ReadSizePair(std::vector<Warning>* warnings, const Json& object, const char* key,
                                const std::string& path) {
    const auto where = path + "." + key;
    const auto it = object.find(key);
    Require(it != object.end() && it->is_array() && it->size() == 2, where,
            "Expected [width, height]");
    std::array<int, 2> out{};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& v = (*it)[i];
        const auto item_path = where + "[" + std::to_string(i) + "]";
        Require(v.is_number_integer(), item_path, "Expected an integer");
        std::string raw_str;
        int clamped = 0;
        if (v.is_number_unsigned()) {
            const auto uval = v.get<std::uint64_t>();
            raw_str = std::to_string(uval);
            clamped = uval > 32767ULL ? 32767 : static_cast<int>(uval);
        } else {
            const auto ival = v.get<std::int64_t>();
            raw_str = std::to_string(ival);
            clamped = static_cast<int>(std::clamp<std::int64_t>(ival, 0, 32767));
        }
        const std::string used_str = std::to_string(clamped);
        if (raw_str != used_str && warnings != nullptr) {
            warnings->push_back(
                Warning{item_path, raw_str, used_str, "Size clamped to [0, 32767]"});
        }
        out[i] = clamped;
    }
    return out;
}

ImageEffect ReadImageEffect(std::vector<Warning>* warnings, const Json& object,
                          const std::string& path) {
    Require(object.is_object(), path, "Expected an effect object");
    ImageEffect effect;
    effect.type = Choice<ImageEffect::Type>(
        object, "type", path,
        {{"fade", ImageEffect::Type::Fade},
         {"fog", ImageEffect::Type::Fog},
         {"dim", ImageEffect::Type::Dim}});
    const auto read_sides = [&]() {
        auto sides = Strings(object, "sides", path);
        for (std::size_t i = 0; i < sides.size(); ++i) {
            const auto& s = sides[i];
            Require(s == "left" || s == "right" || s == "top" || s == "bottom",
                    path + ".sides[" + std::to_string(i) + "]", "Unknown side");
        }
        return sides;
    };
    switch (effect.type) {
    case ImageEffect::Type::Fade:
        CheckKeys(object, {"type", "sides", "width"}, path);
        effect.sides = read_sides();
        Require(object.contains("width"), path + ".width", "Missing width");
        effect.width =
            static_cast<int>(ClampedNumber(warnings, object, "width", path, 0, 512, true));
        break;
    case ImageEffect::Type::Fog:
        CheckKeys(object, {"type", "color", "sides", "width"}, path);
        effect.sides = read_sides();
        Require(object.contains("width"), path + ".width", "Missing width");
        effect.width =
            static_cast<int>(ClampedNumber(warnings, object, "width", path, 0, 512, true));
        effect.color = String(object, "color", path);
        Require(ValidHexColor(effect.color, true), path + ".color", "Invalid hexadecimal color");
        break;
    case ImageEffect::Type::Dim:
        CheckKeys(object, {"type", "amount"}, path);
        Require(object.contains("amount"), path + ".amount", "Missing amount");
        effect.amount = ClampedNumber(warnings, object, "amount", path, 0.0, 1.0, false);
        break;
    }
    return effect;
}

// "package:<relative path>" names a file inside the package; the relative path is returned.
std::string PackageRef(const Json& object, const char* key, const std::string& path) {
    const auto text = String(object, key, path);
    Require(text.starts_with("package:") && text.size() > 8, path + "." + key,
            "Expected package:<relative path>");
    return text.substr(8);
}

// A nine-slice frame object: {"image": "package:<path>", "slice": [top, right, bottom, left]}.
Frame ReadFrame(const Json& frame, const std::string& where) {
    CheckKeys(frame, {"image", "slice"}, where);
    Frame result;
    result.image = PackageRef(frame, "image", where);
    const auto slice = frame.find("slice");
    Require(slice != frame.end() && slice->is_array() && slice->size() == 4, where + ".slice",
            "Expected four distances: top, right, bottom, left");
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& value = (*slice)[i];
        Require(value.is_number_integer() && value.get<int>() >= 0 && value.get<int>() <= 4096,
                where + ".slice[" + std::to_string(i) + "]", "Expected 0 to 4096");
        result.slice[i] = value.get<int>();
    }
    return result;
}

// The 8.18 pieces of a library `text`: the stars format of the rating (`format`, `count`,
// `glyphs`), the package icon left of the text and the fixed prefix. Row fields do not take them.
void ReadTextFormat(std::vector<Warning>* warnings, std::vector<PackageSource>& sources,
                    const Json& object, const std::string& path, Node& node) {
    if (object.contains("format")) {
        const auto format = String(object, "format", path);
        Require(format == "stars" || format == "duration", path + ".format",
                "Unknown format (accepted: stars, duration)");
        if (format == "stars") {
            node.stars = true;
            Require(node.field == "rating", path + ".format", "format \"stars\" requires the rating field");
        } else {
            node.duration = true;
            Require(node.field == "playTime", path + ".format",
                    "format \"duration\" requires the playTime field");
        }
    }
    for (const auto& [key, target] : {std::pair{"fallback", &node.fallback}, std::pair{"suffix", &node.suffix}}) {
        if (object.contains(key)) {
            *target = String(object, key, path);
            Require(!target->empty() && target->size() <= 64, path + "." + key, "Expected 1 to 64 bytes");
        }
    }
    if (object.contains("count")) {
        Require(node.stars, path + ".count", "count requires format \"stars\"");
        node.star_count = static_cast<int>(ClampedNumber(warnings, object, "count", path, 3, 10, true,
                                                         "Star count clamped to [3, 10]"));
    }
    if (const auto glyphs = object.find("glyphs"); glyphs != object.end()) {
        const auto where = path + ".glyphs";
        Require(node.stars, where, "glyphs requires format \"stars\"");
        CheckKeys(*glyphs, {"full", "half", "empty"}, where);
        static constexpr const char* keys[] = {"full", "half", "empty"};
        for (std::size_t i = 0; i < node.star_glyphs.size(); ++i) {
            if (glyphs->contains(keys[i])) {
                node.star_glyphs[i] = String(*glyphs, keys[i], where);
                Require(!node.star_glyphs[i].empty() && node.star_glyphs[i].size() <= 16,
                        where + "." + keys[i], "Expected 1 to 16 bytes");
            }
        }
    }
    if (object.contains("icon")) {
        node.icon = PackageRef(object, "icon", path);
        sources.push_back({path + ".icon", node.icon});
    }
    if (object.contains("prefix")) {
        node.prefix = String(object, "prefix", path);
        Require(node.prefix.size() <= 64, path + ".prefix", "Prefix longer than 64 bytes");
    }
}

// Which keys a look accepts where it is declared.
enum class LookKeys {
    Leaf,     // a status leaf or a panel title (8.6)
    Buttons,  // an actions group: pressed frame, no alignment (buttons center their text)
    Text,     // a library text (8.8): font, size, color and alignment; the panel draws no frame
    RowField, // a row field (8.8): font, size and color; its side is the field's own `align`
};

// The look of a status leaf, an actions group, a panel title (8.6 item 1), a library text or a row
// field (8.8 item 1). Its frames and a font that names a file go to `sources`, so the loader checks
// them like the style's.
Look ReadLook(std::vector<Warning>* warnings, std::vector<PackageSource>& sources, const Json& object,
              const std::string& where, LookKeys keys) {
    switch (keys) {
    case LookKeys::Buttons:
        CheckKeys(object, {"font", "size", "color", "background", "frame", "pressedFrame", "padding"}, where);
        break;
    case LookKeys::Leaf:
        CheckKeys(object, {"font", "size", "color", "background", "frame", "padding", "align"}, where);
        break;
    case LookKeys::Text:
        CheckKeys(object, {"font", "size", "color", "align"}, where);
        break;
    case LookKeys::RowField:
        CheckKeys(object, {"font", "size", "color"}, where);
        break;
    }
    Look look;
    if (object.contains("font")) {
        look.font = String(object, "font", where);
        Require(!look.font.empty(), where + ".font", "Expected a nonempty string");
        sources.push_back({where + ".font", look.font, true});
    }
    if (object.contains("size")) {
        look.size = static_cast<int>(ClampedNumber(warnings, object, "size", where, 6, 48, true));
    }
    for (const auto& [key, color] : {std::pair{"color", &look.color}, std::pair{"background", &look.background}}) {
        if (object.contains(key)) {
            *color = String(object, key, where);
            Require(ValidHexColor(**color, true), where + "." + key, "Invalid hexadecimal color");
        }
    }
    for (const auto& [key, frame] : {std::pair{"frame", &look.frame}, std::pair{"pressedFrame", &look.pressed_frame}}) {
        if (const auto it = object.find(key); it != object.end()) {
            *frame = ReadFrame(*it, where + "." + key);
            sources.push_back({where + "." + key + ".image", (*frame)->image});
        }
    }
    if (object.contains("padding")) {
        look.padding = static_cast<int>(ClampedNumber(warnings, object, "padding", where, 0, 64, true));
    }
    if (const auto align = object.find("align"); align != object.end()) {
        const std::initializer_list<std::pair<std::string_view, TextAlign>> horizontal{
            {"left", TextAlign::Left}, {"center", TextAlign::Center}, {"right", TextAlign::Right}};
        if (keys == LookKeys::Text && align->is_array()) {
            // A text's box can be taller than the text: [horizontal, vertical].
            Require(align->size() == 2 && (*align)[0].is_string() && (*align)[1].is_string(), where + ".align",
                    "Expected left, center, right or [horizontal, vertical]");
            look.align = ChoiceOf((*align)[0].get<std::string>(), where + ".align[0]", horizontal);
            look.vertical_align = ChoiceOf<Align>((*align)[1].get<std::string>(), where + ".align[1]",
                                                  {{"top", Align::Start}, {"center", Align::Center},
                                                   {"bottom", Align::End}});
        } else {
            look.align = Choice<TextAlign>(object, "align", where, horizontal);
        }
    }
    return look;
}

RowField ReadRowField(std::vector<Warning>* warnings, std::vector<PackageSource>& sources,
                      const Json& object, const std::string& path) {
    CheckKeys(object, {"field", "line", "align", "size", "look"}, path);
    RowField rf;
    rf.field = String(object, "field", path);
    static constexpr std::string_view allowed[] = {
        "title", "programId", "fileType", "size", "playTime", "icon", "ordinal",
    };
    Require(std::ranges::find(allowed, rf.field) != std::end(allowed), path + ".field",
            "Unknown row field");
    if (object.contains("line")) {
        rf.line = static_cast<int>(Number(object, "line", path, 1, 2, true));
    }
    if (object.contains("align")) {
        rf.align = Choice<Align>(object, "align", path,
                                 {{"start", Align::Start}, {"end", Align::End}});
    }
    if (object.contains("size")) {
        Require(rf.field == "icon", path + ".size", "Size requires icon row field");
        rf.size = static_cast<int>(ClampedNumber(warnings, object, "size", path, 16, 64, true));
    }
    if (const auto look = object.find("look"); look != object.end()) {
        rf.look = ReadLook(warnings, sources, *look, path + ".look", LookKeys::RowField);
    }
    return rf;
}

// What a layout is read against: its layer, and the library layer's variant names.
struct LayoutScope {
    bool library;
    std::set<std::string, std::less<>> variants;
};

struct LayoutReader {
    bool library;
    // The variant names a `library-variant:<name>` item may name (8.8 item 2).
    const std::set<std::string, std::less<>>* variants = nullptr;
    std::vector<PackageSource>* package_sources;
    std::vector<Warning>* warnings = nullptr;
    int count{};
    int required_nodes{};
    int game_surfaces{};
    int overlays{};
    // Above zero while reading the children of a `details` node, which hold only presentation leaves.
    int details_depth{};
    std::set<std::string> ids;
    // `panel` IDs, and the `panel-toggle:<id>` items (JSON path, panel ID) that must name one of them.
    std::set<std::string, std::less<>> panel_ids;
    std::vector<std::pair<std::string, std::string>> panel_refs;
    // The panels holding a `setting` leaf, and the `settings-menu:<id>` items (JSON path, panel ID)
    // that must name one of them (8.20 item 4).
    std::set<std::string, std::less<>> setting_panels;
    std::vector<std::pair<std::string, std::string>> settings_menu_refs;

    // `visibleWhen` is read for every node before its kind's keys are checked.
    static void CheckNodeKeys(const Json& object, std::initializer_list<std::string_view> keys,
                              const std::string& path) {
        Require(object.is_object(), path, "Expected an object");
        for (const auto& [key, _] : object.items()) {
            Require(key == "visibleWhen" || std::ranges::find(keys, key) != keys.end(),
                    path + "." + key, "Unknown property");
        }
    }

    static bool HoldsGameSurface(const Node& node) {
        return node.kind == Kind::GameSurface ||
               std::ranges::any_of(node.children, [](const Node& child) { return HoldsGameSurface(child); });
    }

    static bool HoldsSetting(const Node& node) {
        return node.kind == Kind::Setting ||
               std::ranges::any_of(node.children, [](const Node& child) { return HoldsSetting(child); });
    }

    static bool HoldsLibraryHost(const Node& node) {
        return node.kind == Kind::LibraryHost ||
               std::ranges::any_of(node.children, [](const Node& child) { return HoldsLibraryHost(child); });
    }

    // The running game is drawn in the game surface slot, which is hidden whenever the slot or one of
    // its ancestors is. `visible` is the base (patches are applied before the layout is read) and
    // `visibleWhen: idle` hides the node while a game runs, so either would hide the game silently.
    static void RequireShownWhileRunning(const Node& node, const std::string& path) {
        Require(node.visible, path + ".visible",
                "The game surface would be hidden while the game runs (visible false on the game "
                "surface or one of its ancestors)");
        Require(node.visible_when != VisibleWhen::Idle, path + ".visibleWhen",
                "The game surface would be hidden while the game runs (visibleWhen idle on the game "
                "surface or one of its ancestors)");
    }

    Node Read(const Json& object, const std::string& path, int depth) {
        Require(depth <= 16 && ++count <= 256, path, "Layout exceeds the size limit");
        Require(object.is_object(), path, "Expected a layout node");
        Node node;
        node.kind = Choice<Kind>(
            object, "type", path,
            {{"row", Kind::Row}, {"column", Kind::Column}, {"stack", Kind::Stack},
             {"actions", Kind::Actions}, {"libraryHost", Kind::LibraryHost},
             {"collection", Kind::Collection}, {"search", Kind::Search},
             {"details", Kind::Details}, {"text", Kind::Text}, {"image", Kind::Image},
             {"hints", Kind::Hints}, {"gameSurface", Kind::GameSurface},
             {"overlay", Kind::Overlay}, {"panel", Kind::Panel}, {"status", Kind::Status},
             {"setting", Kind::Setting}, {"gradient", Kind::Gradient}});
        if (details_depth > 0) {
            // A details panel describes the selected entry; it never hosts the library or a collection.
            static constexpr Kind allowed[] = {Kind::Row,  Kind::Column, Kind::Stack,
                                               Kind::Text, Kind::Image,  Kind::Actions};
            Require(std::ranges::find(allowed, node.kind) != std::end(allowed), path + ".type",
                    "Component is not allowed inside details (accepted: row, column, stack, text, "
                    "image, actions)");
        }
        if (object.contains("id")) {
            node.id = String(object, "id", path);
            Require(ValidId(node.id) && ids.insert(node.id).second, path + ".id",
                    "Invalid or duplicate layout ID");
        }
        const auto integer = [&](const char* key, int max) {
            return static_cast<int>(Number(object, key, path, 0, max, true));
        };
        if (object.contains("grow")) {
            node.grow = integer("grow", 32767);
        }
        if (const auto visible = object.find("visible"); visible != object.end()) {
            Require(visible->is_boolean(), path + ".visible", "Expected a boolean");
            node.visible = visible->get<bool>();
        }
        if (object.contains("visibleWhen")) {
            Require(!library, path + ".visibleWhen", "visibleWhen requires the UI layer");
            node.visible_when = Choice<VisibleWhen>(object, "visibleWhen", path,
                                                    {{"always", VisibleWhen::Always},
                                                     {"idle", VisibleWhen::Idle},
                                                     {"running", VisibleWhen::Running}});
        }
        if (object.contains("minSize")) {
            node.min_size = ReadSizePair(warnings, object, "minSize", path);
        }
        if (object.contains("maxSize")) {
            node.max_size = ReadSizePair(warnings, object, "maxSize", path);
        }
        for (std::size_t axis = 0; axis < 2; ++axis) {
            if (node.max_size[axis] > 0 && node.min_size[axis] > node.max_size[axis]) {
                if (warnings != nullptr) {
                    warnings->push_back(Warning{
                        path + ".minSize[" + std::to_string(axis) + "]",
                        std::to_string(node.min_size[axis]),
                        std::to_string(node.max_size[axis]),
                        "minSize exceeds maxSize; clamped to maxSize",
                    });
                }
                node.min_size[axis] = node.max_size[axis];
            }
        }
        switch (node.kind) {
        case Kind::Row:
        case Kind::Column:
        case Kind::Stack: {
            CheckNodeKeys(object,
                      {"type", "id", "grow", "minSize", "maxSize", "visible", "children", "gap",
                       "padding", "dragWindow"},
                      path);
            if (const auto drag = object.find("dragWindow"); drag != object.end()) {
                Require(drag->is_boolean(), path + ".dragWindow", "Expected a boolean");
                node.drag_window = drag->get<bool>();
            }
            const auto children = object.find("children");
            Require(children != object.end() && children->is_array() && !children->empty(),
                    path + ".children", "Expected a nonempty array");
            if (object.contains("gap")) {
                node.gap = integer("gap", 32767);
            }
            if (object.contains("padding")) {
                node.padding = integer("padding", 32767);
            }
            for (const auto& child : *children) {
                const auto child_path = path + ".children[" + std::to_string(node.children.size()) + "]";
                node.children.push_back(Read(child, child_path, depth + 1));
            }
            if (std::ranges::any_of(node.children, HoldsGameSurface)) {
                RequireShownWhileRunning(node, path);
            }
            if (node.kind == Kind::Stack && node.children.size() > 1) {
                // The game is a native window: it covers whatever a stack would draw over or under it.
                for (std::size_t i = 0; i < node.children.size(); ++i) {
                    Require(!HoldsGameSurface(node.children[i]),
                            path + ".children[" + std::to_string(i) + "]",
                            "A game surface cannot share a stack with other children (the native game "
                            "window covers them)");
                }
            }
            break;
        }
        case Kind::GameSurface:
        case Kind::Overlay:
            Require(!library, path + ".type", "Component is not allowed in this layer");
            Require(++(node.kind == Kind::GameSurface ? game_surfaces : overlays) == 1, path + ".type",
                    node.kind == Kind::GameSurface ? "Duplicate game surface" : "Duplicate overlay");
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible"}, path);
            if (node.kind == Kind::GameSurface) {
                RequireShownWhileRunning(node, path);
            }
            break;
        case Kind::LibraryHost:
        case Kind::Collection:
            Require(library == (node.kind == Kind::Collection), path + ".type",
                    "Component is not allowed in this layer");
            Require(++required_nodes == 1, path + ".type", "Duplicate required component");
            if (node.kind == Kind::LibraryHost) {
                CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible"}, path);
                break;
            }
            CheckNodeKeys(object,
                      {"type", "id", "grow", "minSize", "maxSize", "visible", "view", "focusAnchor",
                       "neighborScale", "overlap", "visibleNeighbors", "rowFields", "cardRows",
                       "tilt", "tiltStep", "artRadius", "cardSize", "cardLook"},
                      path);
            node.view = Choice<View>(object, "view", path, {{"tree", View::Tree}, {"list", View::List},
                                                          {"grid", View::Grid}, {"carousel", View::Carousel}});
            for (const char* field :
                 {"focusAnchor", "neighborScale", "overlap", "visibleNeighbors", "tilt",
                  "tiltStep"}) {
                Require(!object.contains(field) || node.view == View::Carousel, path + "." + field,
                        "Property requires a carousel");
            }
            if (object.contains("focusAnchor")) {
                node.focus_anchor =
                    ClampedNumber(warnings, object, "focusAnchor", path, 0.0, 1.0, false);
            }
            if (object.contains("neighborScale")) {
                node.neighbor_scale =
                    ClampedNumber(warnings, object, "neighborScale", path, 0.05, 1.0, false);
            }
            if (object.contains("overlap")) {
                node.overlap =
                    ClampedNumber(warnings, object, "overlap", path, 0.0, 0.95, false);
            }
            if (object.contains("visibleNeighbors")) {
                node.visible_neighbors = static_cast<int>(
                    ClampedNumber(warnings, object, "visibleNeighbors", path, 0, 12, true));
            }
            if (object.contains("tilt")) {
                node.tilt = ClampedNumber(warnings, object, "tilt", path, -45.0, 45.0, false);
            }
            if (object.contains("tiltStep")) {
                node.tilt_step =
                    ClampedNumber(warnings, object, "tiltStep", path, -45.0, 45.0, false);
            }
            if (object.contains("artRadius")) {
                Require(node.view == View::Grid || node.view == View::Carousel, path + ".artRadius",
                        "artRadius requires a grid or a carousel (the views that draw cards)");
                node.art_radius = static_cast<int>(ClampedNumber(warnings, object, "artRadius", path, 0, 64, true));
            }
            if (const auto size = object.find("cardSize"); size != object.end()) {
                const auto where = path + ".cardSize";
                Require(node.view == View::Grid || node.view == View::Carousel, where,
                        "cardSize requires a grid or a carousel (the views that draw cards)");
                if (size->is_string()) {
                    Require(size->get<std::string>() == "fit", where, "Expected \"fit\" or a width in pixels");
                    Require(node.view == View::Carousel, where, "cardSize fit requires a carousel");
                    node.card_size = CardSizeFit;
                } else {
                    Require(size->is_number(), where, "Expected \"fit\" or a width in pixels");
                    node.card_size = static_cast<int>(ClampedNumber(warnings, object, "cardSize", path, 32, 512, true));
                }
            }
            if (const auto look = object.find("cardLook"); look != object.end()) {
                const auto where = path + ".cardLook";
                Require(node.view == View::Grid || node.view == View::Carousel, where,
                        "cardLook requires a grid or a carousel (the views that draw cards)");
                CheckKeys(*look, {"fill", "hoverFill", "selectedFill", "ring", "ringWidth", "glow", "padding"},
                          where);
                CardLookSpec spec;
                const std::pair<const char*, std::optional<std::string>*> colors[] = {
                    {"fill", &spec.fill}, {"hoverFill", &spec.hover_fill},
                    {"selectedFill", &spec.selected_fill}, {"ring", &spec.ring}, {"glow", &spec.glow}};
                for (const auto& [key, target] : colors) {
                    if (look->contains(key)) {
                        const auto color = String(*look, key, where);
                        Require(ValidHexColor(color, true), where + "." + key, "Invalid hexadecimal color");
                        *target = color;
                    }
                }
                if (look->contains("ringWidth")) {
                    spec.ring_width = static_cast<int>(Number(*look, "ringWidth", where, 0, 8, true));
                }
                if (look->contains("padding")) {
                    spec.padding = static_cast<int>(Number(*look, "padding", where, 0, 32, true));
                }
                node.card_look = std::move(spec);
            }
            if (object.contains("cardRows")) {
                const auto& cr = object.at("cardRows");
                Require(cr.is_boolean(), path + ".cardRows", "Expected a boolean");
                node.card_rows = cr.get<bool>();
            }
            if (const auto rfs = object.find("rowFields"); rfs != object.end()) {
                Require(rfs->is_array() && rfs->size() <= 16, path + ".rowFields",
                        "Expected an array of up to 16 row fields");
                for (std::size_t i = 0; i < rfs->size(); ++i) {
                    node.row_fields.push_back(ReadRowField(warnings, *package_sources, (*rfs)[i],
                                                           path + ".rowFields[" + std::to_string(i) + "]"));
                }
            }
            break;
        case Kind::Actions:
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible", "items",
                               "presentation", "emphasis", "look", "buttonLabel", "buttonIcon"}, path);
            if (object.contains("buttonLabel")) {
                node.button_label = String(object, "buttonLabel", path);
                Require(!node.button_label.empty() && node.button_label.size() <= 24,
                        path + ".buttonLabel", "Expected 1 to 24 bytes");
            }
            if (object.contains("buttonIcon")) {
                node.button_icon = PackageRef(object, "buttonIcon", path);
                package_sources->push_back({path + ".buttonIcon", node.button_icon});
            }
            if (const auto look = object.find("look"); look != object.end()) {
                Require(!library, path + ".look", "look requires the UI layer");
                node.look = ReadLook(warnings, *package_sources, *look, path + ".look", LookKeys::Buttons);
            }
            {
                // An item is a command, or {"command", "label"} with the package's text (8.9 item 1).
                const auto list = object.find("items");
                Require(list != object.end() && list->is_array() && !list->empty(), path + ".items",
                        "Expected a nonempty array");
                for (std::size_t i = 0; i < list->size(); ++i) {
                    const auto where = path + ".items[" + std::to_string(i) + "]";
                    const auto& item = (*list)[i];
                    std::string label;
                    if (item.is_object()) {
                        CheckKeys(item, {"command", "label"}, where);
                        label = String(item, "label", where);
                        Require(!label.empty() && label.size() <= 24, where + ".label",
                                "Expected a nonempty label of up to 24 bytes");
                    }
                    const auto command = item.is_object() ? String(item, "command", where)
                                                          : (item.is_string() ? item.get<std::string>()
                                                                              : std::string{});
                    Require(!command.empty(), item.is_object() ? where + ".command" : where,
                            "Expected a nonempty string");
                    node.items.push_back(command);
                    node.item_labels.push_back(std::move(label));
                }
            }
            for (std::size_t i = 0; i < node.items.size(); ++i) {
                const auto where = path + ".items[" + std::to_string(i) + "]";
                Require(IsLayoutCommand(node.items[i]), where, "Unknown command");
                if (const auto panel = PanelToggleTarget(node.items[i])) {
                    Require(!library, where, "panel-toggle requires the UI layer");
                    panel_refs.emplace_back(where, std::string(*panel));
                }
                if (const auto panel = SettingsMenuTarget(node.items[i])) {
                    Require(!library, where, "settings-menu requires the UI layer");
                    settings_menu_refs.emplace_back(where, std::string(*panel));
                }
                if (const auto variant = LibraryVariantTarget(node.items[i])) {
                    Require(library, where, "library-variant requires the library layer");
                    Require(variants != nullptr && variants->contains(*variant), where,
                            "library-variant names no variant of this layer");
                }
            }
            if (object.contains("presentation")) {
                node.presentation = Choice<Presentation>(
                    object, "presentation", path, {{"buttons", Presentation::Buttons},
                    {"menu", Presentation::Menu}, {"iconButtons", Presentation::IconButtons},
                    {"dropdown", Presentation::Dropdown}});
            }
            if ((!node.button_label.empty() || !node.button_icon.empty()) &&
                node.presentation != Presentation::Menu && node.presentation != Presentation::Dropdown) {
                Fail(path + (node.button_label.empty() ? ".buttonIcon" : ".buttonLabel"),
                     "buttonLabel and buttonIcon require presentation menu or dropdown");
            }
            if (object.contains("emphasis")) {
                node.emphasis = Choice<Emphasis>(
                    object, "emphasis", path,
                    {{"normal", Emphasis::Normal}, {"primary", Emphasis::Primary}});
            }
            break;
        case Kind::Text:
            CheckNodeKeys(object,
                          {"type", "id", "grow", "minSize", "maxSize", "visible", "field", "look",
                           "format", "count", "glyphs", "icon", "prefix", "text", "fallback",
                           "suffix"},
                          path);
            if (const auto look = object.find("look"); look != object.end()) {
                node.look = ReadLook(warnings, *package_sources, *look, path + ".look", LookKeys::Text);
            }
            if (object.contains("text")) {
                // The package's fixed text (a heading such as "Library"): no field, no format.
                Require(!object.contains("field") && !object.contains("format") &&
                            !object.contains("fallback"),
                        path + ".text", "text replaces field, format and fallback");
                node.literal = String(object, "text", path);
                Require(!node.literal.empty() && node.literal.size() <= 128, path + ".text",
                        "Expected 1 to 128 bytes");
                ReadTextFormat(warnings, *package_sources, object, path, node);
                break;
            }
            node.field = String(object, "field", path);
            {
                // The last six are the local metadata texts (8.16); they collapse like description.
                static constexpr std::string_view fields[] = {
                    "title",     "description", "playTime", "programId", "fileType",
                    "size",      "ordinal",     "developer", "publisher", "genre",
                    "releaseDate", "players",   "rating",    "platform",  "gameCount",
                };
                Require(std::ranges::find(fields, node.field) != std::end(fields), path + ".field",
                        "Unknown text field (accepted: title, description, playTime, programId, "
                        "fileType, size, ordinal, developer, publisher, genre, releaseDate, "
                        "players, rating, platform, gameCount)");
            }
            ReadTextFormat(warnings, *package_sources, object, path, node);
            break;
        case Kind::Image:
            CheckNodeKeys(object,
                      {"type", "id", "grow", "minSize", "maxSize", "visible", "fit", "sources",
                       "align", "effects", "radius", "opacity", "transition", "whenMissing"},
                      path);
            if (object.contains("whenMissing")) {
                node.when_missing = String(object, "whenMissing", path);
                Require(ValidId(node.when_missing), path + ".whenMissing", "Invalid layout ID");
                Require(node.when_missing != node.id, path + ".whenMissing",
                        "An image cannot stand in for itself");
            }
            if (object.contains("opacity")) {
                node.opacity = Number(object, "opacity", path, 0.0, 1.0, false);
            }
            if (object.contains("transition")) {
                node.transition_ms = static_cast<int>(Number(object, "transition", path, 0, 1000, true));
            }
            if (object.contains("radius")) {
                node.radius = static_cast<int>(ClampedNumber(warnings, object, "radius", path, 0, 64, true));
            }
            node.sources = Strings(object, "sources", path);
            for (std::size_t i = 0; i < node.sources.size(); ++i) {
                const auto& source = node.sources[i];
                const auto where = path + ".sources[" + std::to_string(i) + "]";
                if (source.starts_with("package:")) {
                    Require(source.size() > 8, where, "Package source needs a relative path");
                    package_sources->push_back({where, source.substr(8)});
                    continue;
                }
                Require(source == "cover" || source == "screenshot" || source == "logo" ||
                            source == "icon",
                        where, "Unknown image source");
            }
            if (object.contains("fit")) {
                node.fit = Choice<Fit>(object, "fit", path, {{"contain", Fit::Contain}, {"cover", Fit::Cover}});
            }
            if (const auto align_it = object.find("align"); align_it != object.end()) {
                const auto where = path + ".align";
                if (align_it->is_string()) {
                    const auto a = ParseAlignValue(align_it->get<std::string>(), where);
                    node.align = {a, a};
                } else if (align_it->is_array() && align_it->size() == 2) {
                    for (std::size_t i = 0; i < 2; ++i) {
                        const auto& item = (*align_it)[i];
                        const auto item_path = where + "[" + std::to_string(i) + "]";
                        Require(item.is_string(), item_path, "Expected an align string");
                        node.align[i] = ParseAlignValue(item.get<std::string>(), item_path);
                    }
                } else {
                    Fail(where, "Expected align string or [horizontal, vertical]");
                }
            }
            if (const auto effects_it = object.find("effects"); effects_it != object.end()) {
                const auto where = path + ".effects";
                Require(effects_it->is_array() && effects_it->size() <= 8, where,
                        "Expected an array of up to 8 effects");
                for (std::size_t i = 0; i < effects_it->size(); ++i) {
                    node.effects.push_back(ReadImageEffect(
                        warnings, (*effects_it)[i], where + "[" + std::to_string(i) + "]"));
                }
            }
            break;
        case Kind::Details: {
            CheckNodeKeys(object,
                      {"type", "id", "grow", "minSize", "maxSize", "visible", "children", "gap",
                       "padding"},
                      path);
            if (object.contains("gap")) {
                node.gap = integer("gap", 32767);
            }
            if (object.contains("padding")) {
                node.padding = integer("padding", 32767);
            }
            // Without children the panel shows the v1 set (title, synopsis, play time, play button).
            if (const auto children = object.find("children"); children != object.end()) {
                Require(children->is_array() && !children->empty(), path + ".children",
                        "Expected a nonempty array");
                ++details_depth;
                for (const auto& child : *children) {
                    const auto child_path =
                        path + ".children[" + std::to_string(node.children.size()) + "]";
                    node.children.push_back(Read(child, child_path, depth + 1));
                }
                --details_depth;
            }
            break;
        }
        case Kind::Panel: {
            Require(!library, path + ".type", "Component is not allowed in this layer");
            CheckNodeKeys(object,
                          {"type", "id", "grow", "minSize", "maxSize", "visible", "children", "gap",
                           "padding", "title", "frame", "titleBar", "collapsible", "closable"},
                          path);
            Require(!node.id.empty(), path + ".id", "A panel needs an id (panel-toggle and the saved state name it)");
            panel_ids.insert(node.id);
            if (object.contains("title")) {
                node.title = String(object, "title", path);
                Require(node.title.size() <= 128, path + ".title", "Title longer than 128 bytes");
            }
            for (const auto& [key, flag] : {std::pair{"collapsible", &node.collapsible},
                                            std::pair{"closable", &node.closable}}) {
                if (const auto it = object.find(key); it != object.end()) {
                    Require(it->is_boolean(), path + "." + key, "Expected a boolean");
                    *flag = it->get<bool>();
                }
            }
            if (const auto frame = object.find("frame"); frame != object.end()) {
                node.frame = ReadFrame(*frame, path + ".frame");
                package_sources->push_back({path + ".frame.image", node.frame->image});
            }
            if (const auto bar = object.find("titleBar"); bar != object.end()) {
                const auto where = path + ".titleBar";
                CheckKeys(*bar, {"background", "text", "height", "frame", "glyphs", "look"}, where);
                if (const auto frame = bar->find("frame"); frame != bar->end()) {
                    node.title_bar.frame = ReadFrame(*frame, where + ".frame");
                    package_sources->push_back({where + ".frame.image", node.title_bar.frame->image});
                }
                if (const auto glyphs = bar->find("glyphs"); glyphs != bar->end()) {
                    const auto glyph_path = where + ".glyphs";
                    CheckKeys(*glyphs, {"collapse", "close"}, glyph_path);
                    for (const auto& [key, glyph] : {std::pair{"collapse", &node.title_bar.collapse_glyph},
                                                     std::pair{"close", &node.title_bar.close_glyph}}) {
                        if (glyphs->contains(key)) {
                            *glyph = PackageRef(*glyphs, key, glyph_path);
                            package_sources->push_back({glyph_path + "." + key, *glyph});
                        }
                    }
                }
                if (const auto look = bar->find("look"); look != bar->end()) {
                    node.title_bar.look = ReadLook(warnings, *package_sources, *look, where + ".look", LookKeys::Leaf);
                }
                for (const auto& [key, color] : {std::pair{"background", &node.title_bar.background},
                                                 std::pair{"text", &node.title_bar.text}}) {
                    if (bar->contains(key)) {
                        *color = String(*bar, key, where);
                        Require(ValidHexColor(**color, true), where + "." + key,
                                "Invalid hexadecimal color");
                    }
                }
                if (bar->contains("height")) {
                    node.title_bar.height =
                        static_cast<int>(ClampedNumber(warnings, *bar, "height", where, 12, 96, true));
                }
            }
            const auto children = object.find("children");
            Require(children != object.end() && children->is_array() && !children->empty(),
                    path + ".children", "Expected a nonempty array");
            if (object.contains("gap")) {
                node.gap = integer("gap", 32767);
            }
            if (object.contains("padding")) {
                node.padding = integer("padding", 32767);
            }
            for (const auto& child : *children) {
                const auto child_path = path + ".children[" + std::to_string(node.children.size()) + "]";
                node.children.push_back(Read(child, child_path, depth + 1));
            }
            if (std::ranges::any_of(node.children, HoldsGameSurface)) {
                RequireShownWhileRunning(node, path);
            }
            if (std::ranges::any_of(node.children, HoldsSetting)) {
                setting_panels.insert(node.id);
            }
            // The player can fold a collapsible or closable panel away: the game would go with it,
            // and the library with nothing to bring it back.
            if (node.collapsible || node.closable) {
                Require(!std::ranges::any_of(node.children, HoldsGameSurface) &&
                            !std::ranges::any_of(node.children, HoldsLibraryHost),
                        path + ".children",
                        "A collapsible or closable panel cannot hold the game surface or the library host");
            }
            break;
        }
        case Kind::Status: {
            Require(!library, path + ".type", "Component is not allowed in this layer");
            CheckNodeKeys(object,
                          {"type", "id", "grow", "minSize", "maxSize", "visible", "field", "label", "states",
                           "look"},
                          path);
            if (const auto look = object.find("look"); look != object.end()) {
                node.look = ReadLook(warnings, *package_sources, *look, path + ".look", LookKeys::Leaf);
            }
            node.field = String(object, "field", path);
            if (!StatusFieldFromName(node.field)) {
                std::string message = "Unknown status field; accepted: ";
                for (const auto& [_, name] : StatusFieldNames) {
                    message += std::string(name) + ", ";
                }
                message.resize(message.size() - 2);
                Fail(path + ".field", std::move(message));
            }
            if (object.contains("label")) {
                node.label = String(object, "label", path);
                Require(node.label.size() <= 64, path + ".label", "Label longer than 64 bytes");
            }
            if (const auto states = object.find("states"); states != object.end()) {
                const auto where = path + ".states";
                Require(node.field == "shaderState", where, "states requires the shaderState field");
                CheckKeys(*states, {"stall", "compiling", "cache", "idle"}, where);
                for (const auto& [name, value] : states->items()) {
                    const auto state_path = where + "." + name;
                    const auto index = static_cast<std::size_t>(*ShaderStateFromName(name));
                    CheckKeys(value, {"text", "color", "image"}, state_path);
                    if (value.contains("image")) {
                        node.state_image[index] = PackageRef(value, "image", state_path);
                        package_sources->push_back({state_path + ".image", node.state_image[index]});
                    }
                    if (value.contains("text")) {
                        node.state_text[index] = String(value, "text", state_path);
                        Require(node.state_text[index]->size() <= 64, state_path + ".text",
                                "Text longer than 64 bytes");
                    }
                    if (value.contains("color")) {
                        node.state_color[index] = String(value, "color", state_path);
                        Require(ValidHexColor(*node.state_color[index], true), state_path + ".color",
                                "Invalid hexadecimal color");
                    }
                }
            }
            break;
        }
        case Kind::Setting: {
            Require(!library, path + ".type", "Component is not allowed in this layer");
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible", "key", "look"}, path);
            node.key = String(object, "key", path);
            if (FindSettingId(node.key) == nullptr) {
                std::string message = "Unknown setting; accepted: ";
                for (const auto& setting : SettingIds) {
                    message += std::string(setting.id) + ", ";
                }
                message.resize(message.size() - 2);
                Fail(path + ".key", std::move(message));
            }
            if (const auto look = object.find("look"); look != object.end()) {
                node.look = ReadLook(warnings, *package_sources, *look, path + ".look", LookKeys::RowField);
            }
            break;
        }
        case Kind::Search:
            Require(library, path + ".type", "Component requires a library layer");
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible",
                                   "placeholder", "icon", "shortcutHint"},
                          path);
            if (object.contains("placeholder")) {
                node.placeholder = String(object, "placeholder", path);
                Require(node.placeholder.size() <= 64, path + ".placeholder",
                        "Expected up to 64 bytes");
            }
            if (object.contains("icon")) {
                node.icon = PackageRef(object, "icon", path);
                package_sources->push_back({path + ".icon", node.icon});
            }
            if (const auto hint = object.find("shortcutHint"); hint != object.end()) {
                Require(hint->is_boolean(), path + ".shortcutHint", "Expected a boolean");
                node.shortcut_hint = hint->get<bool>();
            }
            break;
        case Kind::Gradient: {
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible",
                                   "direction", "stops", "dither"},
                          path);
            if (object.contains("direction")) {
                node.gradient_vertical = Choice<bool>(object, "direction", path,
                                                      {{"vertical", true}, {"horizontal", false}});
            }
            const auto stops = object.find("stops");
            Require(stops != object.end() && stops->is_array() && !stops->empty() && stops->size() <= 16,
                    path + ".stops", "Expected 1 to 16 stops [position, color]");
            double last = 0.0;
            for (std::size_t i = 0; i < stops->size(); ++i) {
                const auto where = path + ".stops[" + std::to_string(i) + "]";
                const auto& stop = (*stops)[i];
                Require(stop.is_array() && stop.size() == 2 && stop[0].is_number() && stop[1].is_string(),
                        where, "Expected [position 0 to 1, \"#RRGGBB[AA]\"]");
                const double at = stop[0].get<double>();
                Require(at >= 0.0 && at <= 1.0 && at >= last, where + "[0]",
                        "Expected a position from 0 to 1, not below the previous stop");
                last = at;
                const auto color = stop[1].get<std::string>();
                Require(ValidHexColor(color, true), where + "[1]", "Invalid hexadecimal color");
                node.gradient_stops.emplace_back(at, color);
            }
            if (const auto dither = object.find("dither"); dither != object.end()) {
                Require(dither->is_boolean(), path + ".dither", "Expected a boolean");
                node.dither = dither->get<bool>();
            }
            break;
        }
        case Kind::Hints:
            CheckNodeKeys(object, {"type", "id", "grow", "minSize", "maxSize", "visible"}, path);
            break;
        }
        return node;
    }
};

Node ReadLayout(const Json& json, const std::string& path, const LayoutScope& scope,
                std::vector<PackageSource>& package_sources,
                std::vector<Warning>* warnings = nullptr) {
    LayoutReader reader{
        .library = scope.library, .variants = &scope.variants, .package_sources = &package_sources, .warnings = warnings, .ids = {}, .panel_ids = {}, .panel_refs = {}, .setting_panels = {}, .settings_menu_refs = {}};
    auto root = reader.Read(json, path, 1);
    Require(reader.required_nodes == 1, path, "Missing collection or library host");
    for (const auto& [where, panel] : reader.panel_refs) {
        Require(reader.panel_ids.contains(panel), where, "panel-toggle names no panel of this layout");
    }
    for (const auto& [where, panel] : reader.settings_menu_refs) {
        Require(reader.ids.contains(panel), where, "settings-menu names no node of this layout");
        Require(reader.panel_ids.contains(panel), where, "settings-menu names a node that is not a panel");
        Require(reader.setting_panels.contains(panel), where, "settings-menu names a panel without a setting leaf");
    }
    return root;
}

Json* FindNode(Json& node, const std::string& id) {
    if (node.value("id", std::string{}) == id) {
        return &node;
    }
    if (auto children = node.find("children"); children != node.end()) {
        for (auto& child : *children) {
            if (auto* found = FindNode(child, id)) {
                return found;
            }
        }
    }
    return nullptr;
}

void ApplyPatches(Json& layout, const Json& patches, const std::string& path) {
    Require(patches.is_array(), path, "Expected an array of patches");
    for (std::size_t index = 0; index < patches.size(); ++index) {
        const auto where = path + "[" + std::to_string(index) + "]";
        const auto& patch = patches[index];
        CheckKeys(patch, {"target", "set"}, where);
        const auto id = String(patch, "target", where);
        Require(ValidId(id), where + ".target", "Invalid target ID");
        auto* node = FindNode(layout, id);
        Require(node != nullptr, where + ".target", "Unknown target");
        const auto changes = patch.find("set");
        Require(changes != patch.end() && changes->is_object(), where + ".set", "Expected an object");
        for (const auto& [key, value] : changes->items()) {
            const auto field = where + ".set." + key;
            Require(key != "id" && key != "type" && key != "children", field,
                    "Patch cannot change node identity or structure");
            if (key == "order") {
                auto children = node->find("children");
                Require(children != node->end(), field, "Order requires a container");
                const auto order = Strings(*changes, "order", where + ".set");
                Require(order.size() == children->size(), field, "Order must name every child once");
                Json reordered = Json::array();
                std::set<std::string> seen;
                for (const auto& child_id : order) {
                    const auto child = std::ranges::find_if(*children, [&](const Json& candidate) {
                        return candidate.value("id", std::string{}) == child_id;
                    });
                    Require(child != children->end() && seen.insert(child_id).second, field,
                            "Order must name every child once");
                    reordered.push_back(*child);
                }
                *children = std::move(reordered);
            } else {
                (*node)[key] = value;
            }
        }
    }
}

Style ReadStyle(const Json& object, const std::string& path, bool library,
                std::vector<Warning>* warnings = nullptr) {
    std::vector<std::string_view> keys{"surface", "text", "accent", "focus", "surfaceAlt", "border",
                                       "textMuted", "scrim", "radius", "font", "density", "icons",
                                       "frame", "accentGradient", "focusGlow", "accentFrom",
                                       "sheet", "sheetTokens"};
    if (!library) {
        keys.insert(keys.end(),
                    {"widgetStyle", "fontAntialias", "background", "statusChips", "iconSet"});
    }
    Require(object.is_object(), path, "Expected an object");
    for (const auto& [key, _] : object.items()) {
        Require(std::ranges::find(keys, key) != keys.end(), path + "." + key, "Unknown property");
    }
    Style style;
    for (const char* role : {"surface", "text", "accent", "focus", "surfaceAlt", "border",
                             "textMuted", "scrim"}) {
        if (!object.contains(role)) {
            continue;
        }
        const auto color = String(object, role, path);
        // The surfaces may be translucent (#RRGGBBAA); the scrim always carries its alpha.
        const std::string_view name = role;
        const bool alpha_ok = name == "surface" || name == "surfaceAlt" || name == "border";
        Require(ValidHexColor(color, alpha_ok, name == "scrim"), path + "." + role,
                "Invalid hexadecimal color");
        style.colors.emplace(role, color);
    }
    if (const auto grad = object.find("accentGradient"); grad != object.end()) {
        const auto where = path + ".accentGradient";
        Require(grad->is_array() && grad->size() == 2, where, "Expected two hex colors");
        std::array<std::string, 2> pair;
        for (std::size_t i = 0; i < 2; ++i) {
            const auto& c = (*grad)[i];
            const auto item_path = where + "[" + std::to_string(i) + "]";
            Require(c.is_string(), item_path, "Expected a color string");
            pair[i] = c.get<std::string>();
            Require(ValidHexColor(pair[i], false), item_path, "Invalid hexadecimal color");
        }
        style.accent_gradient = std::move(pair);
    }
    if (object.contains("focusGlow")) {
        style.focus_glow =
            static_cast<int>(ClampedNumber(warnings, object, "focusGlow", path, 0, 64, true));
    }
    if (object.contains("accentFrom")) {
        const auto from = String(object, "accentFrom", path);
        Require(from == "cover", path + ".accentFrom", "Unknown accentFrom source");
        style.accent_from = from;
    }
    if (const auto frame = object.find("frame"); frame != object.end()) {
        style.frame = ReadFrame(*frame, path + ".frame");
    }
    if (const auto chips = object.find("statusChips"); chips != object.end()) {
        const auto where = path + ".statusChips";
        Require(chips->is_object(), where, "Expected an object");
        for (const auto& [id, value] : chips->items()) {
            const auto chip_path = where + "." + id;
            Require(std::ranges::find(StatusChipIds, std::string_view(id)) != StatusChipIds.end(),
                    chip_path, "Unknown status indicator ID");
            CheckKeys(value, {"border", "text"}, chip_path);
            StatusChip chip;
            for (const char* key : {"border", "text"}) {
                if (!value.contains(key)) {
                    continue;
                }
                const auto color = String(value, key, chip_path);
                Require(ValidHexColor(color, true), chip_path + "." + key,
                        "Invalid hexadecimal color");
                (std::string_view(key) == "border" ? chip.border : chip.text) = color;
            }
            Require(chip.border || chip.text, chip_path, "Expected a border or a text color");
            style.status_chips.emplace(id, std::move(chip));
        }
    }
    if (const auto background = object.find("background"); background != object.end()) {
        const auto where = path + ".background";
        CheckKeys(*background, {"image", "fit"}, where);
        Background result;
        result.image = PackageRef(*background, "image", where);
        if (background->contains("fit")) {
            result.fit = Choice<Fit>(*background, "fit", where,
                                     {{"contain", Fit::Contain}, {"cover", Fit::Cover}});
        }
        style.background = std::move(result);
    }
    if (object.contains("sheet")) {
        style.sheet = PackageRef(object, "sheet", path);
        Require(style.sheet.size() > 4 && style.sheet.ends_with(".qss"), path + ".sheet",
                "Expected package:<relative path>.qss");
    }
    if (const auto tokens = object.find("sheetTokens"); tokens != object.end()) {
        const auto where = path + ".sheetTokens";
        Require(tokens->is_object() && tokens->size() <= 256, where,
                "Expected an object of up to 256 token names and colors");
        for (const auto& [name, value] : tokens->items()) {
            const auto token_path = where + "." + name;
            Require(ValidSheetTokenName(name), token_path,
                    "Token names are 1 to 64 letters, digits or -");
            Require(value.is_string() && ValidHexColor(value.get<std::string>(), true), token_path,
                    "Expected #RRGGBB or #RRGGBBAA");
            style.sheet_tokens.emplace(name, value.get<std::string>());
        }
    }
    if (object.contains("radius")) {
        style.radius =
            static_cast<int>(ClampedNumber(warnings, object, "radius", path, 0, 64, true));
    }
    if (object.contains("density")) {
        style.density = Choice<Density>(object, "density", path,
            {{"compact", Density::Compact}, {"normal", Density::Normal}, {"large", Density::Large}});
    }
    if (object.contains("widgetStyle")) {
        style.widget_style = Choice<WidgetStyle>(object, "widgetStyle", path,
            {{"native", WidgetStyle::Native}, {"fusion", WidgetStyle::Fusion},
             {"windows", WidgetStyle::Windows}});
    }
    if (object.contains("iconSet")) {
        const auto name = String(object, "iconSet", path);
        const auto row = std::ranges::find(IconSets, std::string_view(name), &IconSetName::json);
        Require(row != IconSets.end(), path + ".iconSet", "Unknown icon set");
        style.icon_set = row->set;
    }
    if (object.contains("fontAntialias")) {
        const auto& value = object.at("fontAntialias");
        Require(value.is_boolean(), path + ".fontAntialias", "Expected a boolean");
        style.font_antialias = value.get<bool>();
    }
    if (object.contains("font")) {
        style.font = String(object, "font", path);
        Require(!style.font.empty(), path + ".font", "Expected a nonempty string");
    }
    if (const auto icons = object.find("icons"); icons != object.end()) {
        Require(icons->is_object(), path + ".icons", "Expected an object");
        for (const auto& [id, value] : icons->items()) {
            const auto where = path + ".icons." + id;
            Require(ValidId(id) && value.is_string() && !value.get_ref<const std::string&>().empty(),
                    where, "Invalid icon ID or resource");
            style.icons.emplace(id, value.get<std::string>());
        }
    }
    return style;
}

std::vector<Breakpoint> ReadBreakpoints(const Json& points, const Json& base,
                                        const std::string& path, const LayoutScope& scope,
                                        std::vector<PackageSource>& package_sources,
                                        std::vector<Warning>* warnings = nullptr) {
    std::vector<Breakpoint> result;
    Require(points.is_array() && points.size() <= 8, path, "Expected up to eight breakpoints");
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto point_path = path + "[" + std::to_string(i) + "]";
        const auto& point = points[i];
        CheckKeys(point, {"maxWidth", "minAspect", "maxAspect", "patches"}, point_path);
        Breakpoint bp;
        if (point.contains("maxWidth")) {
            bp.max_width = static_cast<int>(Number(point, "maxWidth", point_path, 1, 32767, true));
        }
        if (point.contains("minAspect")) {
            bp.min_aspect = Number(point, "minAspect", point_path, 0.01, 1000.0, false);
        }
        if (point.contains("maxAspect")) {
            bp.max_aspect = Number(point, "maxAspect", point_path, 0.01, 1000.0, false);
        }
        Require(bp.max_width || bp.min_aspect || bp.max_aspect, point_path,
                "Breakpoint requires maxWidth, minAspect, or maxAspect");
        if (bp.min_aspect && bp.max_aspect) {
            Require(*bp.min_aspect <= *bp.max_aspect, point_path + ".minAspect",
                    "minAspect exceeds maxAspect");
        }
        Require(point.contains("patches"), point_path + ".patches", "Missing patches");
        auto adjusted = base;
        ApplyPatches(adjusted, point.at("patches"), point_path + ".patches");
        bp.layout = ReadLayout(adjusted, point_path, scope, package_sources, warnings);
        result.push_back(std::move(bp));
    }
    return result;
}

LayoutSet BuildLayoutSet(const Json& base, const Json* breakpoints, const std::string& where,
                         const std::string& bp_path, const LayoutScope& scope,
                         std::vector<PackageSource>& package_sources,
                         std::vector<Warning>* warnings = nullptr) {
    LayoutSet result{ReadLayout(base, where, scope, package_sources, warnings), {}};
    if (breakpoints != nullptr) {
        result.breakpoints =
            ReadBreakpoints(*breakpoints, base, bp_path, scope, package_sources, warnings);
    }
    return result;
}

// `settings`: see SettingsSpec. Images are package files, checked with the layer's other sources.
SettingsSpec ReadSettings(const Json& object, const std::string& path,
                          std::vector<PackageSource>& sources) {
    CheckKeys(object, {"cover", "sidebarWidth", "title", "back", "search", "categories"}, path);
    SettingsSpec spec;
    const auto flag = [&](const char* key, bool& out) {
        if (const auto it = object.find(key); it != object.end()) {
            Require(it->is_boolean(), path + "." + key, "Expected a boolean");
            out = it->get<bool>();
        }
    };
    const auto image = [&](const Json& owner, const char* key, const std::string& where,
                           std::string& out) {
        if (owner.contains(key)) {
            out = PackageRef(owner, key, where);
            sources.push_back({where + "." + key, out});
        }
    };
    flag("cover", spec.cover);
    if (object.contains("sidebarWidth")) {
        spec.sidebar_width = static_cast<int>(Number(object, "sidebarWidth", path, 120, 480, true));
    }
    if (object.contains("title")) {
        spec.title = String(object, "title", path);
    }
    if (const auto back = object.find("back"); back != object.end()) {
        const auto where = path + ".back";
        CheckKeys(*back, {"label", "icon"}, where);
        if (back->contains("label")) {
            spec.back_label = String(*back, "label", where);
        }
        image(*back, "icon", where, spec.back_icon);
        Require(!spec.back_label.empty() || !spec.back_icon.empty(), where,
                "A back button needs a label or an icon");
    }
    if (const auto search = object.find("search"); search != object.end()) {
        const auto where = path + ".search";
        CheckKeys(*search, {"placeholder", "icon"}, where);
        spec.search = true;
        if (search->contains("placeholder")) {
            spec.search_placeholder = String(*search, "placeholder", where);
        }
        image(*search, "icon", where, spec.search_icon);
    }
    if (const auto categories = object.find("categories"); categories != object.end()) {
        const auto where = path + ".categories";
        Require(categories->is_object(), where, "Expected an object");
        for (const auto& [id, value] : categories->items()) {
            const auto at = where + "." + id;
            if (std::ranges::find(SettingsCategoryIds, id) == SettingsCategoryIds.end()) {
                std::string message = "Unknown category; accepted: ";
                for (const auto known : SettingsCategoryIds) {
                    message += std::string(known) + ", ";
                }
                message.resize(message.size() - 2);
                Fail(at, std::move(message));
            }
            CheckKeys(value, {"label", "subtitle", "icon"}, at);
            SettingsCategory category;
            if (value.contains("label")) {
                category.label = String(value, "label", at);
            }
            if (value.contains("subtitle")) {
                category.subtitle = String(value, "subtitle", at);
            }
            image(value, "icon", at, category.icon);
            spec.categories.emplace(id, std::move(category));
        }
    }
    return spec;
}

Layer ReadLayer(const Json& object, const std::string& path, bool library,
                std::vector<Warning>* warnings = nullptr) {
    CheckKeys(object,
              {"layout", "variants", "breakpoints", "options", "style", "nativeStatusBar", "nativeMenuBar",
               "nativeFrame", "settings"},
              path);
    Layer layer;
    if (const auto native = object.find("nativeStatusBar"); native != object.end()) {
        Require(!library, path + ".nativeStatusBar", "nativeStatusBar requires the UI layer");
        Require(native->is_boolean(), path + ".nativeStatusBar", "Expected a boolean");
        layer.native_status_bar = native->get<bool>();
    }
    if (const auto native_menu = object.find("nativeMenuBar"); native_menu != object.end()) {
        Require(!library, path + ".nativeMenuBar", "nativeMenuBar requires the UI layer");
        Require(native_menu->is_boolean(), path + ".nativeMenuBar", "Expected a boolean");
        layer.native_menu_bar = native_menu->get<bool>();
    }
    if (const auto native_frame = object.find("nativeFrame"); native_frame != object.end()) {
        Require(!library, path + ".nativeFrame", "nativeFrame requires the UI layer");
        Require(native_frame->is_boolean(), path + ".nativeFrame", "Expected a boolean");
        layer.native_frame = native_frame->get<bool>();
    }
    if (const auto settings = object.find("settings"); settings != object.end()) {
        Require(!library, path + ".settings", "settings requires the UI layer");
        layer.settings = ReadSettings(*settings, path + ".settings", layer.package_sources);
    }
    if (object.contains("style")) {
        layer.style = ReadStyle(object.at("style"), path + ".style", library, warnings);
    }
    // The variant names are known before any layout is read: a `library-variant:<name>` item in the
    // base layout, a variant, a breakpoint or an option must name one of them.
    LayoutScope scope{library, {}};
    if (const auto variants = object.find("variants"); variants != object.end() && variants->is_object()) {
        for (const auto& [key, _] : variants->items()) {
            scope.variants.insert(key);
        }
    }
    const auto layout = object.find("layout");
    if (layout == object.end()) {
        Require(!object.contains("variants") && !object.contains("breakpoints") &&
                    !object.contains("options"),
                path, "Variants, breakpoints and options require a base layout");
        return layer;
    }
    const Json* breakpoints = nullptr;
    if (const auto bp_it = object.find("breakpoints"); bp_it != object.end()) {
        breakpoints = &(*bp_it);
        layer.breakpoints_json = breakpoints->dump();
    }
    layer.base_layout_json = layout->dump();
    layer.layout = BuildLayoutSet(*layout, breakpoints, path + ".layout", path + ".breakpoints",
                                  scope, layer.package_sources, warnings);

    std::vector<std::pair<std::string, Json>> variant_layouts;
    std::vector<std::pair<std::string, Json>> custom_variant_layouts;
    if (const auto variants = object.find("variants"); variants != object.end()) {
        Require(variants->is_object() && variants->size() <= 16, path + ".variants",
                "Expected an object with up to sixteen variants");
        for (const auto& [key, value] : variants->items()) {
            const auto where = path + ".variants." + key;
            Require(ValidId(key), where, "Invalid variant ID");
            if (value.is_array()) {
                auto adjusted = *layout;
                ApplyPatches(adjusted, value, where);
                layer.variant_layout_json.emplace(key, adjusted.dump());
                variant_layouts.emplace_back(key, adjusted);
                layer.variants.emplace(
                    key, BuildLayoutSet(adjusted, breakpoints, where, path + ".breakpoints",
                                        scope, layer.package_sources, warnings));
            } else {
                CheckKeys(value, {"layout"}, where);
                Require(value.contains("layout"), where + ".layout", "Missing variant layout");
                const auto& vlayout = value.at("layout");
                layer.variant_layout_json.emplace(key, vlayout.dump());
                custom_variant_layouts.emplace_back(key, vlayout);
                variant_layouts.emplace_back(key, vlayout);
                layer.variants.emplace(
                    key, BuildLayoutSet(vlayout, breakpoints, where + ".layout",
                                        path + ".breakpoints", scope, layer.package_sources,
                                        warnings));
            }
        }
    }

    if (const auto opts = object.find("options"); opts != object.end()) {
        const auto opts_path = path + ".options";
        Require(opts->is_object() && opts->size() <= 16, opts_path,
                "Expected an object with up to 16 option groups");
        std::map<std::pair<std::string, std::string>, std::string> claimed_patches;
        std::map<std::string, std::string> claimed_style_keys;

        for (const auto& [group_id, group_val] : opts->items()) {
            const auto group_path = opts_path + "." + group_id;
            Require(ValidId(group_id), group_path, "Invalid option group ID");
            CheckKeys(group_val, {"name", "default", "choices"}, group_path);
            const auto choices_it = group_val.find("choices");
            Require(choices_it != group_val.end() && choices_it->is_object() &&
                        !choices_it->empty() && choices_it->size() <= 16,
                    group_path + ".choices", "Expected 1 to 16 choices");

            OptionGroup group;
            group.id = group_id;
            if (group_val.contains("name")) {
                group.name = String(group_val, "name", group_path);
                Require(!group.name.empty(), group_path + ".name", "Expected a nonempty string");
            }
            std::map<std::pair<std::string, std::string>, std::string> group_patches;
            std::map<std::string, std::string> group_style_keys;

            for (const auto& [choice_id, choice_val] : choices_it->items()) {
                const auto choice_path = group_path + ".choices." + choice_id;
                Require(ValidId(choice_id), choice_path, "Invalid option choice ID");
                CheckKeys(choice_val, {"name", "patches", "style"}, choice_path);
                OptionChoice choice;
                choice.id = choice_id;
                if (choice_val.contains("name")) {
                    choice.name = String(choice_val, "name", choice_path);
                    Require(!choice.name.empty(), choice_path + ".name",
                            "Expected a nonempty string");
                }

                if (const auto p_it = choice_val.find("patches"); p_it != choice_val.end()) {
                    const auto patches_path = choice_path + ".patches";
                    auto base_copy = *layout;
                    ApplyPatches(base_copy, *p_it, patches_path);
                    (void)BuildLayoutSet(base_copy, breakpoints, patches_path,
                                         path + ".breakpoints", scope, layer.package_sources,
                                         warnings);
                    for (const auto& [vname, vlayout] : custom_variant_layouts) {
                        auto vcopy = vlayout;
                        ApplyPatches(vcopy, *p_it,
                                     patches_path + " (variant " + vname + ")");
                        (void)ReadLayout(vcopy, patches_path, scope, layer.package_sources);
                    }
                    for (std::size_t pi = 0; pi < p_it->size(); ++pi) {
                        const auto& patch = (*p_it)[pi];
                        const auto target = patch.at("target").get<std::string>();
                        const auto& set = patch.at("set");
                        for (const auto& [prop, _] : set.items()) {
                            const auto key = std::make_pair(target, prop);
                            const auto field_path =
                                patches_path + "[" + std::to_string(pi) + "].set." + prop;
                            if (const auto prev = claimed_patches.find(key);
                                prev != claimed_patches.end()) {
                                Fail(field_path, "Option conflicts with " + prev->second);
                            }
                            group_patches.try_emplace(key, field_path);
                        }
                    }
                    choice.patches_json = p_it->dump();
                }

                if (const auto s_it = choice_val.find("style"); s_it != choice_val.end()) {
                    const auto style_path = choice_path + ".style";
                    choice.style = ReadStyle(*s_it, style_path, library, warnings);
                    for (const auto& [sk, _] : s_it->items()) {
                        const auto sk_path = style_path + "." + sk;
                        if (const auto prev = claimed_style_keys.find(sk);
                            prev != claimed_style_keys.end()) {
                            Fail(sk_path, "Option style conflicts with " + prev->second);
                        }
                        group_style_keys.try_emplace(sk, sk_path);
                    }
                }
                group.choices.push_back(std::move(choice));
            }

            for (auto& [k, v] : group_patches) {
                claimed_patches.try_emplace(std::move(k), std::move(v));
            }
            for (auto& [k, v] : group_style_keys) {
                claimed_style_keys.try_emplace(std::move(k), std::move(v));
            }

            if (group_val.contains("default")) {
                group.default_choice = String(group_val, "default", group_path);
                const bool found = std::ranges::any_of(
                    group.choices,
                    [&](const OptionChoice& c) { return c.id == group.default_choice; });
                Require(found, group_path + ".default", "Default choice does not exist");
            } else {
                group.default_choice = group.choices.front().id;
            }
            layer.options.push_back(std::move(group));
        }

        // Validate default option composition on base and every variant before any live swap.
        const auto validate_defaults = [&](const Json& start_layout, const std::string& where) {
            auto composed = start_layout;
            for (const auto& g : layer.options) {
                const auto it = std::ranges::find_if(
                    g.choices, [&](const OptionChoice& c) { return c.id == g.default_choice; });
                if (it != g.choices.end() && !it->patches_json.empty()) {
                    const auto parsed = Json::parse(it->patches_json);
                    ApplyPatches(composed, parsed, where + ".options." + g.id);
                }
            }
            (void)BuildLayoutSet(composed, breakpoints, where, path + ".breakpoints", scope,
                                 layer.package_sources);
        };
        validate_defaults(*layout, path + ".layout");
        for (const auto& [vname, vlayout] : variant_layouts) {
            validate_defaults(vlayout, path + ".variants." + vname);
        }
    }
    return layer;
}

// The overlay layer (8.2): closed block and anchor names, numbers clamped with a warning (4.0e).
OverlayStyle ReadOverlayStyle(const Json& object, const std::string& path,
                              std::vector<Warning>* warnings) {
    std::vector<std::string_view> keys{"background", "border", "radius", "glow", "padding", "gap"};
    keys.insert(keys.end(), OverlayColorRoles.begin(), OverlayColorRoles.end());
    Require(object.is_object(), path, "Expected an object");
    for (const auto& [key, _] : object.items()) {
        Require(std::ranges::find(keys, key) != keys.end(), path + "." + key, "Unknown property");
    }
    const auto color = [&](const Json& owner, const char* key, const std::string& where) {
        const auto text = String(owner, key, where);
        Require(ValidHexColor(text, true), where + "." + key,
                "Invalid hexadecimal color; accepted: #RRGGBB or #RRGGBBAA");
        return text;
    };
    OverlayStyle style;
    if (object.contains("background")) {
        style.background = color(object, "background", path);
    }
    for (const auto role : OverlayColorRoles) {
        const std::string key(role);
        if (object.contains(key)) {
            style.colors.emplace(key, color(object, key.c_str(), path));
        }
    }
    if (const auto border = object.find("border"); border != object.end()) {
        const auto where = path + ".border";
        CheckKeys(*border, {"color", "width"}, where);
        OverlayBorder result;
        result.color = color(*border, "color", where);
        if (border->contains("width")) {
            result.width =
                static_cast<int>(ClampedNumber(warnings, *border, "width", where, 0, 8, true));
        }
        style.border = std::move(result);
    }
    if (const auto glow = object.find("glow"); glow != object.end()) {
        const auto where = path + ".glow";
        CheckKeys(*glow, {"color", "radius"}, where);
        Require(glow->contains("radius"), where + ".radius", "Missing glow radius");
        OverlayGlow result;
        result.color = color(*glow, "color", where);
        result.radius = static_cast<int>(ClampedNumber(warnings, *glow, "radius", where, 0, 32, true));
        style.glow = std::move(result);
    }
    for (const auto& [key, field] :
         {std::pair{"radius", &OverlayStyle::radius}, std::pair{"padding", &OverlayStyle::padding},
          std::pair{"gap", &OverlayStyle::gap}}) {
        if (object.contains(key)) {
            style.*field = static_cast<int>(ClampedNumber(warnings, object, key, path, 0, 32, true));
        }
    }
    return style;
}

OverlayPatch ReadOverlayPatch(const Json& object, const std::string& path,
                              std::vector<Warning>* warnings,
                              std::initializer_list<std::string_view> extra_keys) {
    std::vector<std::string_view> keys{"blocks", "columns", "graphPosition", "anchor",
                                       "margin", "scale",   "font",          "style"};
    keys.insert(keys.end(), extra_keys.begin(), extra_keys.end());
    Require(object.is_object(), path, "Expected an object");
    for (const auto& [key, _] : object.items()) {
        Require(std::ranges::find(keys, key) != keys.end(), path + "." + key, "Unknown property");
    }
    OverlayPatch patch;
    if (const auto blocks = object.find("blocks"); blocks != object.end()) {
        const auto where = path + ".blocks";
        Require(blocks->is_array() && !blocks->empty(), where, "Expected a nonempty array");
        std::vector<OverlayBlock> list;
        for (std::size_t i = 0; i < blocks->size(); ++i) {
            const auto& value = (*blocks)[i];
            const auto item = where + "[" + std::to_string(i) + "]";
            Require(value.is_string(), item, "Expected a block ID");
            const auto block = OverlayBlockFromName(value.get_ref<const std::string&>());
            if (!block) {
                std::string message = "Unknown overlay block; accepted: ";
                for (const auto& [_, name] : OverlayBlockNames) {
                    message += std::string(name) + ", ";
                }
                message.resize(message.size() - 2);
                Fail(item, std::move(message));
            }
            Require(std::ranges::find(list, *block) == list.end(), item, "Repeated overlay block");
            list.push_back(*block);
        }
        patch.blocks = std::move(list);
    }
    if (object.contains("columns")) {
        patch.columns = static_cast<int>(ClampedNumber(warnings, object, "columns", path, 1, 2, true));
    }
    if (object.contains("graphPosition")) {
        const auto name = String(object, "graphPosition", path);
        const auto position = OverlayGraphPositionFromName(name);
        if (!position) {
            std::string message = "Unknown value; accepted: ";
            for (const auto& [_, label] : OverlayGraphPositionNames) {
                message += std::string(label) + ", ";
            }
            message.resize(message.size() - 2);
            Fail(path + ".graphPosition", std::move(message));
        }
        patch.graph_position = *position;
    }
    if (object.contains("anchor")) {
        const auto name = String(object, "anchor", path);
        const auto anchor = OverlayAnchorFromName(name);
        if (!anchor) {
            std::string message = "Unknown value; accepted: ";
            for (const auto& [_, label] : OverlayAnchorNames) {
                message += std::string(label) + ", ";
            }
            message.resize(message.size() - 2);
            Fail(path + ".anchor", std::move(message));
        }
        patch.anchor = *anchor;
    }
    if (object.contains("margin")) {
        patch.margin = static_cast<int>(ClampedNumber(warnings, object, "margin", path, 0, 256, true));
    }
    if (object.contains("scale")) {
        patch.scale = ClampedNumber(warnings, object, "scale", path, 0.5, 2.0, false);
    }
    if (object.contains("font")) {
        patch.font = String(object, "font", path);
        Require(!patch.font->empty(), path + ".font", "Expected a nonempty font family name");
    }
    if (object.contains("style")) {
        patch.style = ReadOverlayStyle(object.at("style"), path + ".style", warnings);
    }
    return patch;
}

// The keys a patch sets, for the rule that two option groups may not change the same one.
std::vector<std::string> OverlayPatchKeys(const Json& object) {
    std::vector<std::string> out;
    for (const auto& [key, value] : object.items()) {
        if (key == "name") {
            continue;
        }
        if (key == "style") {
            for (const auto& [style_key, _] : value.items()) {
                out.push_back("style." + style_key);
            }
        } else {
            out.push_back(key);
        }
    }
    return out;
}

OverlayLayer ReadOverlayLayer(const Json& object, const std::string& path,
                              std::vector<Warning>* warnings) {
    OverlayLayer layer;
    layer.base = ReadOverlayPatch(object, path, warnings, {"variants", "options"});
    Require(layer.base.blocks.has_value(), path + ".blocks", "Missing overlay blocks");
    if (const auto variants = object.find("variants"); variants != object.end()) {
        Require(variants->is_object() && variants->size() <= 16, path + ".variants",
                "Expected an object with up to sixteen variants");
        for (const auto& [key, value] : variants->items()) {
            const auto where = path + ".variants." + key;
            Require(ValidId(key), where, "Invalid variant ID");
            layer.variants.emplace(key, ReadOverlayPatch(value, where, warnings, {}));
        }
    }
    if (const auto opts = object.find("options"); opts != object.end()) {
        const auto opts_path = path + ".options";
        Require(opts->is_object() && opts->size() <= 16, opts_path,
                "Expected an object with up to 16 option groups");
        std::map<std::string, std::string> claimed;
        for (const auto& [group_id, group_val] : opts->items()) {
            const auto group_path = opts_path + "." + group_id;
            Require(ValidId(group_id), group_path, "Invalid option group ID");
            CheckKeys(group_val, {"name", "default", "choices"}, group_path);
            const auto choices = group_val.find("choices");
            Require(choices != group_val.end() && choices->is_object() && !choices->empty() &&
                        choices->size() <= 16,
                    group_path + ".choices", "Expected 1 to 16 choices");
            OverlayOptionGroup group;
            group.id = group_id;
            if (group_val.contains("name")) {
                group.name = String(group_val, "name", group_path);
                Require(!group.name.empty(), group_path + ".name", "Expected a nonempty string");
            }
            std::map<std::string, std::string> group_keys;
            for (const auto& [choice_id, choice_val] : choices->items()) {
                const auto choice_path = group_path + ".choices." + choice_id;
                Require(ValidId(choice_id), choice_path, "Invalid option choice ID");
                OverlayOptionChoice choice;
                choice.id = choice_id;
                choice.patch = ReadOverlayPatch(choice_val, choice_path, warnings, {"name"});
                if (choice_val.contains("name")) {
                    choice.name = String(choice_val, "name", choice_path);
                    Require(!choice.name.empty(), choice_path + ".name",
                            "Expected a nonempty string");
                }
                for (const auto& key : OverlayPatchKeys(choice_val)) {
                    if (const auto prev = claimed.find(key); prev != claimed.end()) {
                        Fail(choice_path + "." + key, "Option conflicts with " + prev->second);
                    }
                    group_keys.try_emplace(key, choice_path + "." + key);
                }
                group.choices.push_back(std::move(choice));
            }
            claimed.merge(group_keys);
            if (group_val.contains("default")) {
                group.default_choice = String(group_val, "default", group_path);
                Require(std::ranges::find(group.choices, group.default_choice,
                                          &OverlayOptionChoice::id) != group.choices.end(),
                        group_path + ".default", "Default choice does not exist");
            } else {
                group.default_choice = group.choices.front().id;
            }
            layer.options.push_back(std::move(group));
        }
    }
    return layer;
}

const Node& SelectBreakpoint(const LayoutSet& set, int width, int height, std::size_t& out_index) {
    const double aspect =
        static_cast<double>(std::max(width, 1)) / static_cast<double>(std::max(height, 1));
    std::optional<std::size_t> best_idx;
    int best_width = std::numeric_limits<int>::max();
    double best_span = std::numeric_limits<double>::infinity();

    for (std::size_t i = 0; i < set.breakpoints.size(); ++i) {
        const auto& bp = set.breakpoints[i];
        if (bp.max_width && width > *bp.max_width) {
            continue;
        }
        if (bp.min_aspect && aspect < *bp.min_aspect) {
            continue;
        }
        if (bp.max_aspect && aspect > *bp.max_aspect) {
            continue;
        }
        const int w = bp.max_width.value_or(std::numeric_limits<int>::max());
        const double span = (bp.min_aspect && bp.max_aspect)
                                ? (*bp.max_aspect - *bp.min_aspect)
                                : std::numeric_limits<double>::infinity();
        if (!best_idx || w < best_width || (w == best_width && span < best_span)) {
            best_idx = i;
            best_width = w;
            best_span = span;
        }
    }
    if (!best_idx) {
        out_index = std::numeric_limits<std::size_t>::max();
        return set.base;
    }
    out_index = *best_idx;
    return set.breakpoints[*best_idx].layout;
}

void MergeStyle(Style& target, const Style& overlay) {
    for (const auto& [k, v] : overlay.colors) {
        target.colors[k] = v;
    }
    for (const auto& [k, v] : overlay.icons) {
        target.icons[k] = v;
    }
    if (!overlay.font.empty()) {
        target.font = overlay.font;
    }
    if (overlay.radius) {
        target.radius = overlay.radius;
    }
    if (overlay.density) {
        target.density = overlay.density;
    }
    if (overlay.widget_style) {
        target.widget_style = overlay.widget_style;
    }
    if (overlay.font_antialias) {
        target.font_antialias = overlay.font_antialias;
    }
    if (overlay.icon_set) {
        target.icon_set = overlay.icon_set;
    }
    if (overlay.background) {
        target.background = overlay.background;
    }
    if (overlay.frame) {
        target.frame = overlay.frame;
    }
    for (const auto& [k, v] : overlay.status_chips) {
        target.status_chips[k] = v;
    }
    if (overlay.accent_gradient) {
        target.accent_gradient = overlay.accent_gradient;
    }
    if (overlay.focus_glow) {
        target.focus_glow = overlay.focus_glow;
    }
    if (!overlay.sheet.empty()) {
        target.sheet = overlay.sheet;
    }
    for (const auto& [k, v] : overlay.sheet_tokens) {
        target.sheet_tokens[k] = v;
    }
    if (overlay.accent_from) {
        target.accent_from = overlay.accent_from;
    }
}

} // namespace

std::variant<ParsedManifest, Error> ParseManifest(std::string_view bytes) {
    if (bytes.size() > 1024 * 1024) {
        return Error{"$", "Manifest exceeds 1 MiB"};
    }
    try {
        const auto json = Json::parse(bytes, [](int depth, Json::parse_event_t, Json&) {
            Require(depth <= 64, "$", "JSON exceeds the nesting limit");
            return true;
        });
        CheckKeys(json, {"formatVersion", "id", "name", "ui", "library", "overlay"}, "$");
        const auto version = json.find("formatVersion");
        Require(version != json.end() && version->is_number_integer() && *version == 1,
                "$.formatVersion", "Unsupported format version");
        ParsedManifest out;
        out.manifest = Manifest{String(json, "id", "$"), String(json, "name", "$"), {}, {}, {}};
        Require(ValidId(out.manifest.id), "$.id", "Invalid package ID");
        Require(!out.manifest.name.empty(), "$.name", "Missing package name");
        if (json.contains("ui")) {
            out.manifest.ui = ReadLayer(json.at("ui"), "$.ui", false, &out.warnings);
        }
        if (json.contains("library")) {
            out.manifest.library = ReadLayer(json.at("library"), "$.library", true, &out.warnings);
        }
        if (json.contains("overlay")) {
            out.manifest.overlay = ReadOverlayLayer(json.at("overlay"), "$.overlay", &out.warnings);
        }
        Require(out.manifest.ui || out.manifest.library || out.manifest.overlay, "$",
                "Missing theme layer");
        return out;
    } catch (Error& problem) {
        return std::move(problem);
    } catch (const Json::exception& problem) {
        return Error{"$", problem.what()};
    }
}

ResolvedLayout ResolveLayout(const Layer& layer, std::string_view variant,
                             const std::map<std::string, std::string>& selected_options,
                             int width, int height, bool report_warnings) {
    ResolvedLayout out;
    const LayoutSet* base_set = layer.layout ? &*layer.layout : nullptr;
    if (!variant.empty()) {
        const auto selected = layer.variants.find(variant);
        if (selected == layer.variants.end()) {
            return out;
        }
        base_set = &selected->second;
    }
    if (!base_set) {
        return out;
    }

    if (layer.options.empty()) {
        std::size_t bp_idx = 0;
        out.node = &SelectBreakpoint(*base_set, width, height, bp_idx);
        out.key = std::string(variant) + "|" + std::to_string(bp_idx);
        return out;
    }

    std::string combo_key(variant);
    combo_key.push_back('|');
    std::vector<const OptionChoice*> active_choices;
    active_choices.reserve(layer.options.size());

    for (const auto& group : layer.options) {
        std::string wanted = group.default_choice;
        if (const auto it = selected_options.find(group.id); it != selected_options.end()) {
            const bool exists = std::ranges::any_of(
                group.choices, [&](const OptionChoice& c) { return c.id == it->second; });
            if (exists) {
                wanted = it->second;
            } else {
                out.fallback_logs.push_back("Option '" + group.id + "' choice '" + it->second +
                                            "' not found, using default '" + group.default_choice +
                                            "'");
            }
        }
        combo_key.append(group.id);
        combo_key.push_back('=');
        combo_key.append(wanted);
        combo_key.push_back(';');
        const auto choice_it = std::ranges::find_if(
            group.choices, [&](const OptionChoice& c) { return c.id == wanted; });
        if (choice_it != group.choices.end()) {
            active_choices.push_back(&(*choice_it));
        }
    }

    auto cache_it = layer.resolved_cache.find(combo_key);
    if (cache_it == layer.resolved_cache.end()) {
        try {
            const std::string* start_json = &layer.base_layout_json;
            if (!variant.empty()) {
                if (const auto v_it = layer.variant_layout_json.find(variant);
                    v_it != layer.variant_layout_json.end()) {
                    start_json = &v_it->second;
                }
            }
            auto composed = Json::parse(*start_json);
            for (const auto* choice : active_choices) {
                if (!choice->patches_json.empty()) {
                    ApplyPatches(composed, Json::parse(choice->patches_json), "$.options");
                }
            }
            std::optional<Json> bps;
            const Json* bps_ptr = nullptr;
            if (!layer.breakpoints_json.empty()) {
                bps = Json::parse(layer.breakpoints_json);
                bps_ptr = &(*bps);
            }
            std::vector<PackageSource> ignored_sources;
            // `ReadLayout` needs `library` flag; infer from whether base has `libraryHost`.
            const bool has_library_host =
                layer.base_layout_json.find("\"libraryHost\"") != std::string::npos;
            const std::string layer_path = has_library_host ? "$.ui" : "$.library";
            const auto layout_path = variant.empty()
                                         ? layer_path + ".layout"
                                         : layer_path + ".variants." + std::string(variant);
            std::vector<Warning> warnings;
            LayoutScope scope{!has_library_host, {}};
            for (const auto& [name, _] : layer.variants) {
                scope.variants.insert(name);
            }
            auto built = BuildLayoutSet(composed, bps_ptr, layout_path, layer_path + ".breakpoints",
                                        scope, ignored_sources, &warnings);
            cache_it = layer.resolved_cache
                           .emplace(combo_key, CachedLayout{std::move(built), std::move(warnings)})
                           .first;
        } catch (Error& e) {
            out.node = nullptr;
            out.error = std::move(e);
            return out;
        } catch (const Json::exception& e) {
            out.node = nullptr;
            out.error = Error{"$.options", e.what()};
            return out;
        }
    }

    std::size_t bp_idx = 0;
    auto& cached = cache_it->second;
    out.node = &SelectBreakpoint(cached.layout, width, height, bp_idx);
    if (report_warnings) {
        out.warnings = std::exchange(cached.pending_warnings, {});
    }
    out.key = combo_key + "#" + std::to_string(bp_idx);
    return out;
}

Style ResolveLayerStyle(const Layer& layer,
                        const std::map<std::string, std::string>& selected_options) {
    return ResolveLayerStyleWithKeys(layer, "$", selected_options).style;
}

ResolvedStyleKeys ResolveLayerStyleWithKeys(
    const Layer& layer, std::string_view layer_path,
    const std::map<std::string, std::string>& selected_options) {
    ResolvedStyleKeys out;
    out.style = layer.style;
    const std::string base_prefix = std::string(layer_path) + ".style";
    if (!layer.style.font.empty()) {
        out.font_key = base_prefix + ".font";
    }
    if (layer.style.background) {
        out.background_key = base_prefix + ".background.image";
    }
    if (layer.style.frame) {
        out.frame_key = base_prefix + ".frame.image";
    }
    if (!layer.style.sheet.empty()) {
        out.sheet_key = base_prefix + ".sheet";
    }
    for (const auto& [cmd, _] : layer.style.icons) {
        out.icon_keys[cmd] = base_prefix + ".icons." + cmd;
    }

    for (const auto& group : layer.options) {
        std::string wanted = group.default_choice;
        if (const auto it = selected_options.find(group.id); it != selected_options.end()) {
            const bool exists = std::ranges::any_of(
                group.choices, [&](const OptionChoice& c) { return c.id == it->second; });
            if (exists) {
                wanted = it->second;
            }
        }
        const auto choice_it = std::ranges::find_if(
            group.choices, [&](const OptionChoice& c) { return c.id == wanted; });
        if (choice_it != group.choices.end() && choice_it->style) {
            const std::string opt_prefix = std::string(layer_path) + ".options." + group.id +
                                           ".choices." + choice_it->id + ".style";
            MergeStyle(out.style, *choice_it->style);
            if (!choice_it->style->font.empty()) {
                out.font_key = opt_prefix + ".font";
            }
            if (choice_it->style->background) {
                out.background_key = opt_prefix + ".background.image";
            }
            if (choice_it->style->frame) {
                out.frame_key = opt_prefix + ".frame.image";
            }
            if (!choice_it->style->sheet.empty()) {
                out.sheet_key = opt_prefix + ".sheet";
            }
            for (const auto& [cmd, _] : choice_it->style->icons) {
                out.icon_keys[cmd] = opt_prefix + ".icons." + cmd;
            }
        }
    }
    return out;
}

} // namespace DesktopTheme
