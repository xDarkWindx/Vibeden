// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/manifest.h"

#include <algorithm>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "yuzu/theme/status_chips.h"

namespace DesktopTheme {
namespace {

using Json = nlohmann::json;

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
Enum Choice(const Json& object, const char* key, const std::string& path,
            std::initializer_list<std::pair<std::string_view, Enum>> choices) {
    const auto name = String(object, key, path);
    for (const auto& [label, value] : choices) {
        if (label == name) {
            return value;
        }
    }
    Fail(path + "." + key, "Unknown value");
}

double Number(const Json& object, const char* key, const std::string& path, double minimum,
              double maximum, bool integer) {
    const auto& value = object.at(key);
    Require(value.is_number() && (!integer || value.is_number_integer()), path + "." + key,
            "Expected a number of the required type");
    const auto number = value.get<double>();
    Require(number >= minimum && number <= maximum, path + "." + key, "Value out of range");
    return number;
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

struct LayoutReader {
    bool library;
    std::vector<PackageSource>* package_sources;
    int count{};
    int required_nodes{};
    std::set<std::string> ids;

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
             {"hints", Kind::Hints}});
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
        switch (node.kind) {
        case Kind::Row:
        case Kind::Column:
        case Kind::Stack: {
            CheckKeys(object, {"type", "id", "grow", "children", "gap", "padding"}, path);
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
            break;
        }
        case Kind::LibraryHost:
        case Kind::Collection:
            Require(library == (node.kind == Kind::Collection), path + ".type",
                    "Component is not allowed in this layer");
            Require(++required_nodes == 1, path + ".type", "Duplicate required component");
            if (node.kind == Kind::LibraryHost) {
                CheckKeys(object, {"type", "id", "grow"}, path);
                break;
            }
            CheckKeys(object, {"type", "id", "grow", "view", "focusAnchor", "neighborScale",
                               "overlap", "visibleNeighbors"}, path);
            node.view = Choice<View>(object, "view", path, {{"tree", View::Tree}, {"list", View::List},
                                                          {"grid", View::Grid}, {"carousel", View::Carousel}});
            for (const char* field : {"focusAnchor", "neighborScale", "overlap", "visibleNeighbors"}) {
                Require(!object.contains(field) || node.view == View::Carousel, path + "." + field,
                        "Property requires a carousel");
            }
            if (object.contains("focusAnchor")) {
                node.focus_anchor = Number(object, "focusAnchor", path, 0, 1, false);
            }
            if (object.contains("neighborScale")) {
                node.neighbor_scale = Number(object, "neighborScale", path, 0, 1, false);
                Require(node.neighbor_scale > 0, path + ".neighborScale", "Scale must be positive");
            }
            if (object.contains("overlap")) {
                node.overlap = Number(object, "overlap", path, 0, 1, false);
                Require(node.overlap < 1, path + ".overlap", "Overlap must be less than one");
            }
            if (object.contains("visibleNeighbors")) {
                node.visible_neighbors = integer("visibleNeighbors", 12);
            }
            break;
        case Kind::Actions:
            CheckKeys(object, {"type", "id", "grow", "items", "presentation"}, path);
            node.items = Strings(object, "items", path);
            for (std::size_t i = 0; i < node.items.size(); ++i) {
                static constexpr std::string_view commands[] = {
                    "open-file", "add-directory", "settings", "play", "properties",
                    "filter-favorites", "sort-title", "sort-playtime",
                };
                Require(std::ranges::find(commands, node.items[i]) != std::end(commands),
                        path + ".items[" + std::to_string(i) + "]", "Unknown command");
            }
            if (object.contains("presentation")) {
                node.presentation = Choice<Presentation>(
                    object, "presentation", path, {{"buttons", Presentation::Buttons},
                    {"menu", Presentation::Menu}, {"iconButtons", Presentation::IconButtons}});
            }
            break;
        case Kind::Text:
            Require(library, path + ".type", "Text requires a library layer");
            CheckKeys(object, {"type", "id", "grow", "field"}, path);
            node.field = String(object, "field", path);
            Require(node.field == "title" || node.field == "playTime", path + ".field",
                    "Unknown text field");
            break;
        case Kind::Image:
            Require(library, path + ".type", "Image requires a library layer");
            CheckKeys(object, {"type", "id", "grow", "fit", "sources"}, path);
            node.sources = Strings(object, "sources", path);
            for (std::size_t i = 0; i < node.sources.size(); ++i) {
                const auto& source = node.sources[i];
                const auto where = path + ".sources[" + std::to_string(i) + "]";
                if (source.starts_with("package:")) {
                    Require(source.size() > 8, where, "Package source needs a relative path");
                    package_sources->push_back({where, source.substr(8)});
                    continue;
                }
                Require(source == "cover" || source == "screenshot" || source == "icon", where,
                        "Unknown image source");
            }
            if (object.contains("fit")) {
                node.fit = Choice<Fit>(object, "fit", path, {{"contain", Fit::Contain}, {"cover", Fit::Cover}});
            }
            break;
        case Kind::Search:
        case Kind::Details:
            Require(library, path + ".type", "Component requires a library layer");
            [[fallthrough]];
        case Kind::Hints:
            CheckKeys(object, {"type", "id", "grow"}, path);
            break;
        }
        return node;
    }
};

Node ReadLayout(const Json& json, const std::string& path, bool library,
                std::vector<PackageSource>& package_sources) {
    LayoutReader reader{.library = library, .package_sources = &package_sources, .ids = {}};
    auto root = reader.Read(json, path, 1);
    Require(reader.required_nodes == 1, path, "Missing collection or library host");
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

// "package:<relative path>" names a file inside the package; the relative path is returned.
std::string PackageRef(const Json& object, const char* key, const std::string& path) {
    const auto text = String(object, key, path);
    Require(text.starts_with("package:") && text.size() > 8, path + "." + key,
            "Expected package:<relative path>");
    return text.substr(8);
}

Style ReadStyle(const Json& object, const std::string& path, bool library) {
    std::vector<std::string_view> keys{"surface", "text", "accent", "focus", "surfaceAlt", "border",
                                       "textMuted", "scrim", "radius", "font", "density", "icons",
                                       "frame"};
    if (!library) {
        keys.insert(keys.end(), {"widgetStyle", "fontAntialias", "background", "statusChips"});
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
        const bool length_ok = name == "scrim" ? color.size() == 9
                                               : (color.size() == 7 || (alpha_ok && color.size() == 9));
        const auto hex = [](char c) {
            return std::string_view("0123456789abcdefABCDEF").find(c) != std::string_view::npos;
        };
        Require(length_ok && color.front() == '#' &&
                    std::ranges::all_of(std::string_view(color).substr(1), hex),
                path + "." + role, "Invalid hexadecimal color");
        style.colors.emplace(role, color);
    }
    if (const auto frame = object.find("frame"); frame != object.end()) {
        const auto where = path + ".frame";
        CheckKeys(*frame, {"image", "slice"}, where);
        Frame result;
        result.image = PackageRef(*frame, "image", where);
        const auto slice = frame->find("slice");
        Require(slice != frame->end() && slice->is_array() && slice->size() == 4, where + ".slice",
                "Expected four distances: top, right, bottom, left");
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& value = (*slice)[i];
            Require(value.is_number_integer() && value.get<int>() >= 0 && value.get<int>() <= 4096,
                    where + ".slice[" + std::to_string(i) + "]", "Expected 0 to 4096");
            result.slice[i] = value.get<int>();
        }
        style.frame = std::move(result);
    }
    if (const auto chips = object.find("statusChips"); chips != object.end()) {
        const auto where = path + ".statusChips";
        Require(chips->is_object(), where, "Expected an object");
        const auto hex = [](char c) {
            return std::string_view("0123456789abcdefABCDEF").find(c) != std::string_view::npos;
        };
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
                Require((color.size() == 7 || color.size() == 9) && color.front() == '#' &&
                            std::ranges::all_of(std::string_view(color).substr(1), hex),
                        chip_path + "." + key, "Invalid hexadecimal color");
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
    if (object.contains("radius")) {
        style.radius = static_cast<int>(Number(object, "radius", path, 0, 32767, true));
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

Layer ReadLayer(const Json& object, const std::string& path, bool library) {
    CheckKeys(object, {"layout", "variants", "breakpoints", "style"}, path);
    Layer layer;
    if (object.contains("style")) {
        layer.style = ReadStyle(object.at("style"), path + ".style", library);
    }
    const auto layout = object.find("layout");
    if (layout == object.end()) {
        Require(!object.contains("variants") && !object.contains("breakpoints"), path,
                "Variants and breakpoints require a base layout");
        return layer;
    }
    const auto build = [&](const Json& base, const std::string& where) {
        LayoutSet result{ReadLayout(base, where, library, layer.package_sources), {}};
        if (const auto points = object.find("breakpoints"); points != object.end()) {
            Require(points->is_array() && points->size() <= 8, path + ".breakpoints",
                    "Expected up to eight breakpoints");
            for (std::size_t i = 0; i < points->size(); ++i) {
                const auto point_path = path + ".breakpoints[" + std::to_string(i) + "]";
                const auto& point = (*points)[i];
                CheckKeys(point, {"maxWidth", "patches"}, point_path);
                Require(point.contains("maxWidth"), point_path + ".maxWidth", "Missing width");
                const auto width = static_cast<int>(Number(point, "maxWidth", point_path, 1, 32767, true));
                Require(!result.narrow.contains(width), point_path + ".maxWidth", "Duplicate width");
                Require(point.contains("patches"), point_path + ".patches", "Missing patches");
                auto adjusted = base;
                ApplyPatches(adjusted, point.at("patches"), point_path + ".patches");
                result.narrow.emplace(width, ReadLayout(adjusted, point_path, library, layer.package_sources));
            }
        }
        return result;
    };
    layer.layout = build(*layout, path + ".layout");
    if (const auto variants = object.find("variants"); variants != object.end()) {
        Require(variants->is_object() && variants->size() <= 16, path + ".variants",
                "Expected an object with up to sixteen variants");
        for (const auto& [key, value] : variants->items()) {
            const auto where = path + ".variants." + key;
            Require(ValidId(key), where, "Invalid variant ID");
            if (value.is_array()) {
                auto adjusted = *layout;
                ApplyPatches(adjusted, value, where);
                layer.variants.emplace(key, build(adjusted, where));
            } else {
                CheckKeys(value, {"layout"}, where);
                Require(value.contains("layout"), where + ".layout", "Missing variant layout");
                layer.variants.emplace(key, build(value.at("layout"), where + ".layout"));
            }
        }
    }
    return layer;
}

} // namespace

std::variant<Manifest, Error> ParseManifest(std::string_view bytes) {
    if (bytes.size() > 1024 * 1024) {
        return Error{"$", "Manifest exceeds 1 MiB"};
    }
    try {
        const auto json = Json::parse(bytes, [](int depth, Json::parse_event_t, Json&) {
            Require(depth <= 64, "$", "JSON exceeds the nesting limit");
            return true;
        });
        CheckKeys(json, {"formatVersion", "id", "name", "ui", "library"}, "$");
        const auto version = json.find("formatVersion");
        Require(version != json.end() && version->is_number_integer() && *version == 1,
                "$.formatVersion", "Unsupported format version");
        Manifest manifest{String(json, "id", "$"), String(json, "name", "$"), {}, {}};
        Require(ValidId(manifest.id), "$.id", "Invalid package ID");
        Require(!manifest.name.empty(), "$.name", "Missing package name");
        if (json.contains("ui")) {
            manifest.ui = ReadLayer(json.at("ui"), "$.ui", false);
        }
        if (json.contains("library")) {
            manifest.library = ReadLayer(json.at("library"), "$.library", true);
        }
        Require(manifest.ui || manifest.library, "$", "Missing theme layer");
        return manifest;
    } catch (Error& problem) {
        return std::move(problem);
    } catch (const Json::exception& problem) {
        return Error{"$", problem.what()};
    }
}

const Node* ResolveLayout(const Layer& layer, std::string_view variant, int width) {
    const LayoutSet* layouts = layer.layout ? &*layer.layout : nullptr;
    if (!variant.empty()) {
        const auto selected = layer.variants.find(variant);
        if (selected == layer.variants.end()) {
            return nullptr;
        }
        layouts = &selected->second;
    }
    if (!layouts) {
        return nullptr;
    }
    const auto narrow = layouts->narrow.lower_bound(width);
    return narrow == layouts->narrow.end() ? &layouts->base : &narrow->second;
}

} // namespace DesktopTheme
