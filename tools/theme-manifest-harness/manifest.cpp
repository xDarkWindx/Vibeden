// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "yuzu/theme/catalog.h"
#include "yuzu/theme/choice.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"
#include "yuzu/theme/host_metrics.h"
#include "yuzu/theme/overlay.h"
#include "yuzu/theme/panel_state.h"
#include "yuzu/theme/status.h"
#include "yuzu/theme/path_util.h"
#include "yuzu/theme/status_chips.h"
#include "yuzu/theme/sheet.h"
#include "yuzu/theme/style.h"

using namespace DesktopTheme;
using Json = nlohmann::json;

namespace {

void WriteFile(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void WritePng(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height) {
    std::filesystem::create_directories(path.parent_path());
    const unsigned char bytes[24] = {
        0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n',
        0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R',
        static_cast<unsigned char>((width >> 24) & 0xFF),
        static_cast<unsigned char>((width >> 16) & 0xFF),
        static_cast<unsigned char>((width >> 8) & 0xFF),
        static_cast<unsigned char>(width & 0xFF),
        static_cast<unsigned char>((height >> 24) & 0xFF),
        static_cast<unsigned char>((height >> 16) & 0xFF),
        static_cast<unsigned char>((height >> 8) & 0xFF),
        static_cast<unsigned char>(height & 0xFF),
    };
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        path = std::filesystem::temp_directory_path() / "vibeden-theme-harness";
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

int main() {
    int checks = 0;
    const auto check = [&](bool passed, std::string_view description) {
        ++checks;
        if (!passed) {
            std::cerr << description << '\n';
            std::exit(1);
        }
    };
    {
        const auto composed = ParseManifest(R"json({
          "formatVersion": 1, "id": "composed-clamp", "name": "Clamp",
          "library": {
            "layout": {"type": "collection", "id": "games", "view": "grid", "minSize": [120, 0]},
            "options": {
              "minimum": {"default": "off", "choices": {"off": {},
                "on": {"patches": [{"target": "games", "set": {"minSize": [200, 0]}}]}}},
              "maximum": {"default": "off", "choices": {"off": {},
                "on": {"patches": [{"target": "games", "set": {"maxSize": [150, 0]}}]}}}
            }
          }
        })json");
        check(std::holds_alternative<ParsedManifest>(composed), "composed clamp fixture parses");
        const auto& doc = std::get<ParsedManifest>(composed);
        check(doc.warnings.empty(), "the individual options are valid");
        const std::map<std::string, std::string> chosen{{"minimum", "on"}, {"maximum", "on"}};
        const auto probe = ResolveLayout(*doc.manifest.library, "", chosen, 800, 600, false);
        check(probe.node && probe.node->min_size[0] == 150 && probe.warnings.empty(),
              "resize probe does not consume a composed clamp warning");
        const auto applied = ResolveLayout(*doc.manifest.library, "", chosen, 800, 600);
        check(applied.warnings.size() == 1, "composed clamp warning is reported");
        const auto& warning = applied.warnings.front();
        check(warning.json_path == "$.library.layout.minSize[0]" &&
                  warning.raw_value == "200" && warning.used_value == "150",
              "composed clamp warning includes path, requested and effective values");
        const auto resized = ResolveLayout(*doc.manifest.library, "", chosen, 500, 600);
        check(resized.warnings.empty(), "composed clamp warning is not repeated on resize");
    }
    const auto fixture = Json::parse(R"json({
        "formatVersion": 1, "id": "lateral", "name": "Lateral",
        "ui": {"style": {"surface": "#121212", "density": "large"}, "layout": {
            "type": "row", "children": [
                {"id": "quick", "type": "actions", "items": ["settings"], "presentation": "menu"},
                {"id": "host", "type": "libraryHost"}
            ]
        }},
        "library": {
            "layout": {"type": "column", "id": "root", "children": [
                {"type": "collection", "view": "grid", "id": "games"},
                {"type": "search", "id": "find"}
            ]},
            "variants": {
                "text": [{"target": "games", "set": {"view": "list"}}],
                "compact-alt": {"layout": {"type": "column", "id": "root", "children": [
                    {"type": "collection", "view": "tree", "id": "games"}
                ]}}
            },
            "breakpoints": [
                {"maxWidth": 600, "patches": [{"target": "root", "set": {"order": ["find", "games"]}}]},
                {"maxWidth": 400, "patches": [{"target": "root", "set": {"gap": 4}}]}
            ]
        }
    })json");
    // Note: compact-alt has only 1 child, so breakpoint 600's order ["find", "games"] would fail;
    // keep compact-alt compatible with breakpoints by including both children.
    auto valid_fixture = fixture;
    valid_fixture["library"]["variants"]["compact-alt"]["layout"]["children"].push_back(
        Json{{"type", "search"}, {"id", "find"}});

    const auto parsed = ParseManifest(valid_fixture.dump());
    if (const auto* err = std::get_if<Error>(&parsed)) {
        std::cerr << err->path << ' ' << err->message << '\n';
    }
    check(std::holds_alternative<ParsedManifest>(parsed), "fixture parses");
    const auto& package = std::get<ParsedManifest>(parsed).manifest;
    check(package.ui->style.density == Density::Large, "typed style");
    check(ResolveLayout(*package.ui, "", {}, 800, 800).node->children[0].presentation ==
              Presentation::Menu,
          "context menu layout");
    check(ResolveLayout(*package.library, "", {}, 800, 800).node->children[0].view == View::Grid,
          "wide default");
    check(ResolveLayout(*package.library, "text", {}, 600, 600).node->children[1].view ==
              View::List,
          "variant survives breakpoint reorder");
    check(ResolveLayout(*package.library, "text", {}, 400, 400).node->gap == 4,
          "smallest applicable width");
    check(ResolveLayout(*package.library, "compact-alt", {}, 800, 800).node->children[0].view ==
              View::Tree,
          "full-layout variant");
    check(ResolveLayout(*package.library, "absent", {}, 600, 600).node == nullptr,
          "missing variant");

    const auto style_only = ParseManifest(R"json({
        "formatVersion": 1, "id": "style-only", "name": "Style Only",
        "ui": {"style": {"surface": "#101010", "accent": "#336699"}}
    })json");
    check(std::holds_alternative<ParsedManifest>(style_only), "style-only layer parses");
    check(ResolveLayout(*std::get<ParsedManifest>(style_only).manifest.ui, "", {}, 800, 800).node ==
              nullptr,
          "style-only layer inherits base layout");

    const auto reject = [&](const Json& input, std::string_view path) {
        const auto result = ParseManifest(input.dump());
        check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path, path);
    };
    auto bad = valid_fixture;
    bad["formatVersion"] = 2;
    reject(bad, "$.formatVersion");
    bad = valid_fixture;
    bad["ui"]["layout"]["children"][1]["id"] = "quick";
    reject(bad, "$.ui.layout.children[1].id");
    bad = valid_fixture;
    bad["ui"]["layout"]["children"][0] = {{"type", "libraryHost"}};
    reject(bad, "$.ui.layout.children[1].type");
    bad = valid_fixture;
    bad["library"]["layout"]["children"][0]["view"] = "invalid";
    reject(bad, "$.library.layout.children[0].view");
    bad = valid_fixture;
    bad["library"]["breakpoints"][0]["patches"][0]["set"]["order"] = Json::array({"find"});
    reject(bad, "$.library.breakpoints[0].patches[0].set.order");
    bad = valid_fixture;
    bad["ui"]["layout"]["children"][0]["items"] = Json::array({"settings", "nope"});
    reject(bad, "$.ui.layout.children[0].items[1]");
    bad = valid_fixture;
    bad["ui"]["style"]["surface"] = "#12345";
    reject(bad, "$.ui.style.surface");
    bad = valid_fixture;
    bad["ui"]["style"]["font"] = "";
    reject(bad, "$.ui.style.font");
    bad = valid_fixture;
    bad["ui"]["style"]["icons"] = Json::object({{"play", ""}});
    reject(bad, "$.ui.style.icons.play");
    const auto carousel_doc = [](const char* prop, double val) {
        return Json{{"formatVersion", 1},
                    {"id", "car"},
                    {"name", "Car"},
                    {"library",
                     {{"layout",
                       {{"type", "column"},
                        {"children",
                         Json::array({{{"type", "collection"},
                                       {"view", "carousel"},
                                       {"id", "games"},
                                       {prop, val}}})}}}}}};
    };
    {
        const auto clamped = ParseManifest(carousel_doc("neighborScale", 0.0).dump());
        check(std::holds_alternative<ParsedManifest>(clamped) &&
                  std::get<ParsedManifest>(clamped).manifest.library->layout->base.children[0]
                          .neighbor_scale == 0.05 &&
                  !std::get<ParsedManifest>(clamped).warnings.empty() &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path ==
                      "$.library.layout.children[0].neighborScale",
              "4.0e clamps neighborScale 0 to 0.05 with warning");
    }
    {
        const auto clamped = ParseManifest(carousel_doc("overlap", 1.0).dump());
        check(std::holds_alternative<ParsedManifest>(clamped) &&
                  std::get<ParsedManifest>(clamped).manifest.library->layout->base.children[0]
                          .overlap == 0.95 &&
                  !std::get<ParsedManifest>(clamped).warnings.empty() &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path ==
                      "$.library.layout.children[0].overlap",
              "4.0e clamps overlap 1 to 0.95 with warning");
    }
    bad = valid_fixture;
    std::string path = "$.ui.layout";
    for (int i = 0; i < 16; ++i) {
        auto previous = bad["ui"]["layout"];
        bad["ui"]["layout"] = {{"type", "row"}, {"children", Json::array({previous})}};
        path += ".children[0]";
    }
    reject(bad, path);
    const auto image_manifest = [](const char* sources) {
        return Json::parse(std::string(R"json({"formatVersion": 1, "id": "art", "name": "Art",
            "library": {"layout": {"type": "column", "children": [
                {"type": "collection", "view": "grid", "id": "games"},
                {"type": "image", "id": "art", "sources": )json") + sources + "}]}}}");
    };
    const auto art = ParseManifest(image_manifest(R"(["cover", "screenshot", "icon", "package:art/x.png"])").dump());
    check(std::holds_alternative<ParsedManifest>(art) &&
              std::get<ParsedManifest>(art).manifest.library->package_sources.size() == 1 &&
              std::get<ParsedManifest>(art).manifest.library->package_sources[0].resource == "art/x.png",
          "closed image source vocabulary parses");
    reject(image_manifest(R"(["cover", "wallpaper"])"), "$.library.layout.children[1].sources[1]");
    reject(image_manifest(R"(["package:"])"), "$.library.layout.children[1].sources[0]");
    {
        auto variant = image_manifest(R"(["cover"])");
        variant["library"]["variants"] = {{"v", Json::array({Json{{"target", "art"},
            {"set", {{"sources", Json::array({"Cover"})}}}}})}};
        reject(variant, "$.library.variants.v.children[1].sources[0]");
        auto point = image_manifest(R"(["cover"])");
        point["library"]["breakpoints"] = Json::array({Json{{"maxWidth", 500}, {"patches",
            Json::array({Json{{"target", "art"}, {"set", {{"sources", Json::array({"package:"})}}}}})}}});
        reject(point, "$.library.breakpoints[0].children[1].sources[0]");
    }
    reject(image_manifest("[]"), "$.library.layout.children[1].sources");
    const auto too_large = ParseManifest(std::string(1024 * 1024 + 1, ' '));
    check(std::holds_alternative<Error>(too_large) && std::get<Error>(too_large).path == "$",
          "byte limit");
    // Every variant and option combination of a manifest resolves at each width, with no error.
    const auto resolves_everywhere = [&](const Manifest& manifest, const std::string& id) {
        for (const auto* layer : {manifest.ui ? &*manifest.ui : nullptr,
                                  manifest.library ? &*manifest.library : nullptr}) {
            if (layer == nullptr) {
                continue;
            }
            std::vector<std::string> variants{""};
            for (const auto& [name, _] : layer->variants) {
                variants.push_back(name);
            }
            for (const auto& variant : variants) {
                std::vector<std::map<std::string, std::string>> combos{{}};
                for (const auto& group : layer->options) {
                    std::vector<std::map<std::string, std::string>> next;
                    for (const auto& combo : combos) {
                        for (const auto& choice : group.choices) {
                            auto with = combo;
                            with[group.id] = choice.id;
                            next.push_back(std::move(with));
                        }
                    }
                    combos = std::move(next);
                }
                for (const auto& combo : combos) {
                    for (const int width : {500, 900, 1600}) {
                        const auto resolved = ResolveLayout(*layer, variant, combo, width, 700);
                        check(resolved.node != nullptr && !resolved.error,
                              id + " resolves variant '" + variant + "' at every option and width");
                    }
                }
            }
        }
    };
    // 4b.3 items 6 and 7: the three shipped packages and the Vitrine fixture load with no error and no
    // clamp warning, and every variant and option combination they declare resolves.
    for (const std::string id : {"classic", "studio", "lounge", "vitrine"}) {
        std::ifstream file(id == "vitrine"   ? std::string("tools/theme-manifest-harness/fixtures/vitrine.json")
                           : id == "classic" ? std::string("src/yuzu/theme/packages/classic/theme.json")
                                             : "dist/themes/" + id + "/theme.json");
        const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto official = ParseManifest(bytes);
        if (const auto* error = std::get_if<Error>(&official)) {
            std::cerr << id << ": " << error->path << " " << error->message << '\n';
        }
        check(std::holds_alternative<ParsedManifest>(official) &&
                  std::get<ParsedManifest>(official).manifest.id == id &&
                  std::get<ParsedManifest>(official).warnings.empty() &&
                  std::get<ParsedManifest>(official).manifest.library,
              id);
        const auto& manifest = std::get<ParsedManifest>(official).manifest;
        check(id == "vitrine" || manifest.ui, id + " has a UI layer");
        // Shipped packages label every option group and choice: the picker shows the raw ID otherwise.
        if (id != "vitrine") {
            for (const auto* layer : {manifest.ui ? &*manifest.ui : nullptr,
                                      manifest.library ? &*manifest.library : nullptr}) {
                for (const auto& group : layer ? layer->options : std::vector<OptionGroup>{}) {
                    check(!group.name.empty(), id + " option " + group.id + " has a name");
                    for (const auto& choice : group.choices) {
                        check(!choice.name.empty(),
                              id + " option " + group.id + "." + choice.id + " has a name");
                    }
                }
            }
        }
        resolves_everywhere(manifest, id);
    }

    // 5c item 3: the three complete examples of dist/themes/THEMES.md, the text an agent is given, are
    // read by the real reader with no error and no warning, and every combination they declare resolves.
    // A block that disappears, or one that stops loading, fails here.
    {
        std::ifstream guide_file("dist/themes/THEMES.md");
        check(guide_file.is_open(), "dist/themes/THEMES.md opens");
        const std::string guide{std::istreambuf_iterator<char>(guide_file), std::istreambuf_iterator<char>()};
        std::vector<std::string> blocks;
        constexpr std::string_view open = "\n```json\n";
        constexpr std::string_view close = "\n```";
        for (auto at = guide.find(open); at != std::string::npos;) {
            const auto body = at + open.size();
            const auto stop = guide.find(close, body);
            check(stop != std::string::npos, "a json block in THEMES.md is closed");
            blocks.push_back(guide.substr(body, stop - body));
            at = guide.find(open, stop);
        }
        check(blocks.size() == 3, "THEMES.md has the three json example blocks");
        const std::vector<std::string> want_ids{"left-rail-demo", "vitrine-demo", "classic-colors"};
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const auto parsed = ParseManifest(blocks[i]);
            if (const auto* error = std::get_if<Error>(&parsed)) {
                std::cerr << "THEMES.md example " << i + 1 << ": " << error->path << " " << error->message << '\n';
            }
            check(std::holds_alternative<ParsedManifest>(parsed), "THEMES.md example " + std::to_string(i + 1) + " parses");
            const auto& doc = std::get<ParsedManifest>(parsed);
            check(doc.manifest.id == want_ids[i] && doc.warnings.empty(),
                  "THEMES.md example " + std::to_string(i + 1) + " is " + want_ids[i] + " with no warning");
            check(!IsBuiltinId(doc.manifest.id), want_ids[i] + " does not take a built-in ID");
            resolves_everywhere(doc.manifest, want_ids[i]);
        }
    }

    // Package discovery & local resource validation
    TempDir tmp;
    const auto themes_dir = tmp.path / "themes";
    const auto outside_dir = tmp.path / "outside";
    WritePng(outside_dir / "escape.png", 64, 64);
    WriteFile(themes_dir / "README.txt", "ignored non-directory");

    // 1. Valid external package with local PNG icon and local TTF font
    const auto valid_pkg = themes_dir / "my-theme";
    WritePng(valid_pkg / "icons" / "play.png", 128, 128);
    WriteFile(valid_pkg / "fonts" / "custom.ttf", std::string("\x00\x01\x00\x00-font", 9));
    WriteFile(valid_pkg / "icons" / "doctype.svg",
              "<?xml version=\"1.0\"?>\n<!DOCTYPE svg PUBLIC \"-//W3C//DTD SVG 1.1//EN\" "
              "\"http://www.w3.org/Graphics/SVG/1.1/DTD/svg11.dtd\">\n<svg/>");
    WriteFile(valid_pkg / "icons" / "ok.svg",
              "\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<!-- c -->\n  <svg width=\"1\"/>");
    WriteFile(valid_pkg / "theme.json", R"json({
        "formatVersion": 1, "id": "my-theme", "name": "My Theme",
        "ui": {
            "style": {"font": "fonts/custom.ttf",
                      "icons": {"play": "icons/play.png", "mark": "icons/ok.svg",
                                "doc": "icons/doctype.svg"},
                      "background": {"image": "package:art/cover.png", "fit": "contain"}},
            "layout": {"type": "libraryHost"}
        },
        "library": {"style": {"frame": {"image": "package:art/cover.png", "slice": [4, 4, 4, 4]}},
            "layout": {"type": "column", "children": [
            {"type": "collection", "view": "grid", "id": "games"},
            {"type": "image", "id": "art", "sources": ["cover", "package:art/cover.png"]}
        ]}}
    })json");
    WritePng(valid_pkg / "art" / "cover.png", 64, 64);

    const auto svg_media = tmp.path / "svg-media";
    WriteFile(svg_media / "art.svg", R"(<svg xmlns="http://www.w3.org/2000/svg"/>)");
    WriteFile(svg_media / "theme.json", R"json({
        "formatVersion": 1, "id": "svg-media", "name": "SVG media",
        "library": {"layout": {"type": "column", "children": [
            {"type": "collection", "view": "grid"},
            {"type": "image", "sources": ["package:art.svg"]}
        ]}}
    })json");
    const auto rejected_svg = LoadPackage(svg_media);
    const auto* svg_problem = std::get_if<PackageProblem>(&rejected_svg);
    check(svg_problem && svg_problem->json_path.ends_with(".sources[0]") &&
              svg_problem->message.find("SVG is only supported for icons") != std::string::npos,
          "a valid SVG is rejected as required package media");

    // 2. Reserved builtin ID
    WriteFile(themes_dir / "fake-classic" / "theme.json", R"json({
        "formatVersion": 1, "id": "classic", "name": "Fake Classic",
        "ui": {"layout": {"type": "libraryHost"}}
    })json");

    // 3. Path traversal in icon
    WriteFile(themes_dir / "traversal" / "theme.json", R"json({
        "formatVersion": 1, "id": "traversal", "name": "Traversal",
        "ui": {
            "style": {"icons": {"play": "../outside/escape.png"}},
            "layout": {"type": "libraryHost"}
        }
    })json");

    // 4. Symlink escaping package root
    const auto sym_pkg = themes_dir / "symlink-escape";
    std::filesystem::create_directories(sym_pkg / "icons");
    std::filesystem::create_symlink(outside_dir / "escape.png", sym_pkg / "icons" / "play.png");
    WriteFile(sym_pkg / "theme.json", R"json({
        "formatVersion": 1, "id": "symlink-escape", "name": "Symlink Escape",
        "ui": {
            "style": {"icons": {"play": "icons/play.png"}},
            "layout": {"type": "libraryHost"}
        }
    })json");

    // 5. Image exceeding 4096 pixels
    const auto big_img_pkg = themes_dir / "oversized-img";
    WritePng(big_img_pkg / "icons" / "play.png", 4097, 64);
    WriteFile(big_img_pkg / "theme.json", R"json({
        "formatVersion": 1, "id": "oversized-img", "name": "Oversized",
        "ui": {
            "style": {"icons": {"play": "icons/play.png"}},
            "layout": {"type": "libraryHost"}
        }
    })json");

    // 6. External ID collision (both must produce diagnostics and neither exposed)
    WriteFile(themes_dir / "dup-a" / "theme.json", R"json({
        "formatVersion": 1, "id": "shared-id", "name": "Dup A",
        "ui": {"layout": {"type": "libraryHost"}}
    })json");
    WriteFile(themes_dir / "dup-b" / "theme.json", R"json({
        "formatVersion": 1, "id": "shared-id", "name": "Dup B",
        "ui": {"layout": {"type": "libraryHost"}}
    })json");

    // 6b. A package folder that is a link: listed under themes/, resolved to its real root (2.3-D5)
    WriteFile(outside_dir / "linked-target" / "theme.json", R"json({
        "formatVersion": 1, "id": "linked-theme", "name": "Linked",
        "ui": {"layout": {"type": "libraryHost"}}
    })json");
    std::filesystem::create_directory_symlink(outside_dir / "linked-target", themes_dir / "linked");

    // 7. Image sources that traverse or point at a missing file
    for (const auto& [dir, source] : {std::pair{"src-traversal", "package:../../outside/escape.png"},
                                      std::pair{"src-missing", "package:art/none.png"}}) {
        WriteFile(themes_dir / dir / "theme.json",
                  std::string(R"json({"formatVersion": 1, "id": ")json") + dir +
                      R"json(", "name": "X", "library": {"layout": {"type": "column", "children": [
                {"type": "collection", "view": "grid", "id": "games"},
                {"type": "image", "id": "art", "sources": [")json" + source + R"json("]}]}}})json");
    }

    // 8. Font and SVG content checks (extension and signature; shape of the first 4 KiB)
    const auto write_style_package = [&](const std::string& dir, const std::string& style,
                                         const std::string& file, const std::string& bytes) {
        WriteFile(themes_dir / dir / file, bytes);
        WriteFile(themes_dir / dir / "theme.json",
                  R"json({"formatVersion": 1, "id": ")json" + dir +
                      R"json(", "name": "X", "ui": {"style": )json" + style +
                      R"json(, "layout": {"type": "libraryHost"}}})json");
    };
    write_style_package("font-text", R"({"font": "notes.ttf"})", "notes.ttf", "just some text");
    write_style_package("font-ext", R"({"font": "notes.txt"})", "notes.txt",
                        std::string("OTTO-signature-but-wrong-extension"));
    write_style_package("svg-html", R"({"icons": {"a": "a.svg"}})", "a.svg",
                        "<html><body>not an svg</body></html>");
    write_style_package("svg-late", R"({"icons": {"a": "a.svg"}})", "a.svg",
                        std::string(5000, ' ') + "<svg/>");

    write_style_package("svg-subset", R"({"icons": {"a": "a.svg"}})", "a.svg",
                        "<!DOCTYPE svg [ ]><svg/>");
    for (const auto& [dir, where] : {std::pair{"var-source", R"("variants": {"v": [{"target": "art", "set": {"sources": ["package:../../outside/escape.png"]}}]})"},
                                     std::pair{"bp-source", R"("breakpoints": [{"maxWidth": 500, "patches": [{"target": "art", "set": {"sources": ["package:../../outside/escape.png"]}}]}])"}}) {
        WriteFile(themes_dir / dir / "theme.json",
                  std::string(R"json({"formatVersion": 1, "id": ")json") + dir +
                      R"json(", "name": "X", "library": {"layout": {"type": "column", "children": [
                {"type": "collection", "view": "grid", "id": "games"},
                {"type": "image", "id": "art", "sources": ["cover"]}]}, )json" + where + "}}");
    }

    write_style_package("bg-missing", R"({"background": {"image": "package:art/none.png"}})", "keep.txt", "x");
    write_style_package("frame-traversal",
                        R"({"frame": {"image": "package:../../outside/escape.png", "slice": [1, 1, 1, 1]}})",
                        "keep.txt", "x");

    // 9. A family name that coincides with a file in the folder gets its own message
    write_style_package("font-clash", R"({"font": "Roboto"})", "Roboto", "text");

    const auto discovered = DiscoverPackages(themes_dir);
    check(discovered.packages.size() == 2 && discovered.packages[0].manifest.id == "linked-theme" &&
              discovered.packages[1].manifest.id == "my-theme",
          "only valid external packages are exposed");
    check(discovered.packages[0].listed_dir == themes_dir / "linked" &&
              discovered.packages[0].root == std::filesystem::canonical(outside_dir / "linked-target"),
          "a linked package folder keeps the listed path and the resolved root");
    check(discovered.packages[1].listed_dir == themes_dir / "my-theme" &&
              discovered.packages[1].root == std::filesystem::canonical(themes_dir / "my-theme"),
          "a plain package folder lists and resolves alike");
    const auto& mine = discovered.packages[1];
    const auto canonical_pkg = std::filesystem::canonical(valid_pkg);
    check(mine.resources.size() == 7 &&
              mine.resources.at("$.ui.style.background.image") == canonical_pkg / "art" / "cover.png" &&
              mine.resources.at("$.library.style.frame.image") == canonical_pkg / "art" / "cover.png" &&
              mine.resources.at("$.ui.style.icons.doc") == canonical_pkg / "icons" / "doctype.svg" &&
              mine.resources.at("$.ui.style.icons.mark") == canonical_pkg / "icons" / "ok.svg" &&
              mine.resources.at("$.ui.style.icons.play") == canonical_pkg / "icons" / "play.png" &&
              mine.resources.at("$.ui.style.font") == canonical_pkg / "fonts" / "custom.ttf" &&
              mine.resources.at("package:art/cover.png") == canonical_pkg / "art" / "cover.png",
          "resolved resource map holds canonical icon and font paths");
    check(discovered.problems.size() == 18, "all 18 invalid/colliding packages report problems");
    const auto has_problem = [&](std::string_view pkg, std::string_view jpath) {
        return std::ranges::any_of(discovered.problems, [&](const PackageProblem& p) {
            return p.package == pkg && p.json_path == jpath;
        });
    };
    check(has_problem("classic", "$.id"), "reserved builtin id rejected");
    check(has_problem("traversal", "$.ui.style.icons.play"), "relative traversal rejected");
    check(has_problem("symlink-escape", "$.ui.style.icons.play"), "symlink escape rejected");
    check(has_problem("oversized-img", "$.ui.style.icons.play"), "oversized icon rejected");
    check(has_problem("src-traversal", "$.library.layout.children[1].sources[0]"),
          "package image source traversal rejected");
    check(has_problem("src-missing", "$.library.layout.children[1].sources[0]"),
          "missing package image source rejected");
    check(has_problem("font-text", "$.ui.style.font"), "font with a text signature rejected");
    check(has_problem("font-ext", "$.ui.style.font"), "font with a wrong extension rejected");
    check(has_problem("svg-html", "$.ui.style.icons.a"), "svg icon that is HTML rejected");
    check(has_problem("svg-late", "$.ui.style.icons.a"), "svg icon starting after 4 KiB rejected");
    check(std::ranges::any_of(discovered.problems, [](const PackageProblem& p) {
              return p.package == "font-clash" && p.json_path == "$.ui.style.font" &&
                     p.message.starts_with("Font family name matches a file");
          }),
          "font family clashing with a file says so");
    check(has_problem("svg-subset", "$.ui.style.icons.a"), "svg with an internal DOCTYPE subset rejected");
    check(std::ranges::any_of(discovered.problems, [](const PackageProblem& p) {
              return p.package == "svg-subset" && p.message.find("svg document") != std::string::npos &&
                     p.message.find("4096") == std::string::npos;
          }),
          "svg refusal has its own message");
    check(has_problem("var-source", "$.library.variants.v.children[1].sources[0]"),
          "package source traversal in a variant rejected");
    check(has_problem("bp-source", "$.library.breakpoints[0].children[1].sources[0]"),
          "package source traversal in a breakpoint rejected");
    check(has_problem("bg-missing", "$.ui.style.background.image"), "missing background image rejected");
    check(has_problem("frame-traversal", "$.ui.style.frame.image"), "frame image traversal rejected");
    int shared_problems = 0;
    for (const auto& p : discovered.problems) {
        if (p.package == "shared-id" && p.json_path == "$.id") {
            ++shared_problems;
        }
    }
    check(shared_problems == 2, "both colliding external packages report diagnostic");

    // Appearance preference and catalog (3a item 5)
    const auto default_choice = ParseChoice("");
    check(std::holds_alternative<ThemeChoice>(default_choice) &&
              std::get<ThemeChoice>(default_choice) == ThemeChoice{},
          "empty preference is the default Classic");
    const ThemeChoice saved{"studio", "wide", "lounge", "carousel"};
    const auto round_trip = ParseChoice(FormatChoice(saved));
    check(std::holds_alternative<ThemeChoice>(round_trip) && std::get<ThemeChoice>(round_trip) == saved,
          "preference round trip");
    for (const char* bad : {"not json", "[]", R"({"v":2,"ui":"a","library":"a","uiVariant":"","libraryVariant":""})",
                            R"({"v":1,"ui":"A b","library":"a","uiVariant":"","libraryVariant":""})",
                            R"({"v":1,"ui":"a","library":"a","uiVariant":""})",
                            R"({"v":1,"ui":"a","library":"a","uiVariant":3,"libraryVariant":""})",
                            R"({"v":1,"ui":"a","library":"a","uiVariant":"","libraryVariant":"Bad Variant"})"}) {
        const auto result = ParseChoice(bad);
        check(std::holds_alternative<ChoiceError>(result), bad);
    }

    std::ifstream classic_file("src/yuzu/theme/packages/classic/theme.json");
    const std::string classic_bytes{std::istreambuf_iterator<char>(classic_file),
                                    std::istreambuf_iterator<char>()};
    const auto catalog = BuildCatalog(classic_bytes, themes_dir);
    check(!catalog.builtin_error && !catalog.manifests.empty() && catalog.manifests[0].id == "classic" &&
              catalog.manifests.size() == 1 + catalog.externals.size() &&
              catalog.externals.size() == 2 && catalog.manifests[2].id == "my-theme",
          "catalog lists Classic first, then the valid external packages");
    check(catalog.problems.size() == discovered.problems.size(), "catalog carries the discovery problems");
    const auto broken = BuildCatalog("{", themes_dir);
    check(broken.builtin_error && broken.manifests.size() == 2 && broken.manifests[1].id == "my-theme",
          "a broken built-in is reported, not hidden");
    const auto missing_dir = BuildCatalog(classic_bytes, themes_dir / "none");
    check(missing_dir.manifests.size() == 1 && missing_dir.problems.empty(), "absent themes folder is fine");

    // 8.12 item 3: the player's themes/ folder first, then the one shipped next to the executable.
    {
        const auto player_dir = tmp.path / "lookup-player";
        const auto shipped_dir = tmp.path / "lookup-shipped";
        const auto write = [](const std::filesystem::path& dir, const std::string& id, const std::string& name) {
            WriteFile(dir / "theme.json", R"({"formatVersion": 1, "id": ")" + id + R"(", "name": ")" + name +
                                              R"(", "library": {"layout": {"type": "collection", "view": "grid"}}})");
        };
        write(player_dir / "same", "same", "Player");
        write(shipped_dir / "same", "same", "Shipped");
        write(shipped_dir / "only-shipped", "only-shipped", "Shipped only");
        write(player_dir / "only-player", "only-player", "Player only");
        // Invalid in one folder, valid in the other: the valid one is listed, the other is a problem.
        WriteFile(player_dir / "half" / "theme.json", "{");
        write(shipped_dir / "half", "half", "Shipped half");
        write(player_dir / "other-half", "other-half", "Player other half");
        WriteFile(shipped_dir / "other-half" / "theme.json", R"({"formatVersion": 1, "id": "other-half"})");
        const auto both = BuildCatalog({BuiltinSource{"classic", classic_bytes}}, player_dir, shipped_dir);
        const auto named = [&](const std::string& id) {
            return std::ranges::count(both.manifests, id, &Manifest::id);
        };
        const auto same = std::ranges::find(both.manifests, std::string("same"), &Manifest::id);
        check(named("same") == 1 && same != both.manifests.end() && same->name == "Player",
              "8.12: on the same ID the player's package wins over the shipped one");
        check(both.overrides.size() == 1 && both.overrides[0].id == "same" &&
                  both.overrides[0].player_manifest == std::filesystem::canonical(player_dir / "same" / "theme.json") &&
                  both.overrides[0].shipped_manifest == std::filesystem::canonical(shipped_dir / "same" / "theme.json"),
              "8.12: the override names the player's and the shipped manifest");
        check(named("only-shipped") == 1 && named("only-player") == 1 && both.shipped.size() == 2 &&
                  both.externals.size() == 3 && both.manifests.size() == 6 && both.manifests[0].id == "classic",
              "8.12: packages of both folders are listed, built-in first");
        check(named("half") == 1 && named("other-half") == 1 && both.problems.size() == 2,
              "8.12: a package invalid in one folder does not hide the valid one in the other");
        const auto index = ResourceIndex(both);
        check(index.contains("only-shipped") && index.contains("only-player"),
              "8.12: the resource index lists shipped and player packages");
        const auto no_shipped = BuildCatalog({BuiltinSource{"classic", classic_bytes}}, player_dir,
                                             tmp.path / "lookup-none");
        check(no_shipped.shipped.empty() && no_shipped.overrides.empty() && no_shipped.externals.size() == 3 &&
                  no_shipped.problems.size() == 1,
              "8.12: a missing shipped folder still lists the player's packages");
        check(no_shipped.missing_shipped_dir && *no_shipped.missing_shipped_dir == tmp.path / "lookup-none" &&
                  !both.missing_shipped_dir,
              "8.12-B1: a missing shipped folder is reported with its path, a present one is not");
        const auto no_player = BuildCatalog({BuiltinSource{"classic", classic_bytes}}, tmp.path / "lookup-none",
                                            shipped_dir);
        check(no_player.externals.empty() && no_player.overrides.empty() && no_player.shipped.size() == 3 &&
                  std::ranges::find(no_player.manifests, std::string("Shipped"), &Manifest::name) !=
                      no_player.manifests.end(),
              "8.12: a missing player folder lists the shipped packages");
    }

    // 4b.3 item 6 (4b-B6): the shipped packages load through the same reader with their resources
    // validated in the resource system; an external package cannot take a shipped ID.
    {
        const auto read = [](const std::string& path) {
            std::ifstream file(path);
            return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        };
        std::vector<BuiltinSource> shipped;
        for (const auto id : BuiltinIds) {
            shipped.push_back({std::string(id), read("src/yuzu/theme/packages/" + std::string(id) + "/theme.json")});
        }
        // The harness has no Qt decoder: this one accepts every resource path except "missing" ones.
        const ImageDecodeValidator decoder = +[](const std::filesystem::path& file, std::string& error) {
            if (Utf8FromPath(file).find("missing") != std::string::npos) {
                error = "no such resource";
                return false;
            }
            return true;
        };
        // 8.12: the built-ins from the resources, then the packages of dist/themes/ (what the build copies
        // next to the executable) through the external loader.
        const auto with_builtins = BuildCatalog(shipped, themes_dir, "dist/themes", decoder);
        check(!with_builtins.builtin_error && with_builtins.builtins.size() == BuiltinIds.size() &&
                  with_builtins.manifests[0].id == "classic" && with_builtins.manifests[1].id == "overlay-padrao" &&
                  with_builtins.shipped.size() == 7 && with_builtins.overrides.empty() &&
                  with_builtins.warning_counts.empty() &&
                  with_builtins.problems.size() == discovered.problems.size(),
              "the built-in and the dist/themes packages load, without warnings or problems");
        {
            const auto elem = std::ranges::find(with_builtins.shipped, std::string("terialemen"),
                                                [](const PackageEntry& e) { return e.manifest.id; });
            check(elem != with_builtins.shipped.end() && elem->manifest.ui && elem->manifest.library &&
                      elem->manifest.overlay && elem->manifest.library->variants.contains("flat"),
                  "terialemen package loads with all three layers and variants");
            if (elem != with_builtins.shipped.end() && elem->manifest.overlay) {
                check(std::holds_alternative<OverlaySettings>(
                          ResolveOverlay("terialemen", *elem->manifest.overlay, "", {})),
                      "terialemen overlay resolves");
            }
        }
        {
            // 8.6: EmuAmp carries the three layers, its own status bar, art and two font files.
            const auto emuamp = std::ranges::find(with_builtins.shipped, std::string("emuamp"),
                                                  [](const PackageEntry& e) { return e.manifest.id; });
            check(emuamp != with_builtins.shipped.end() && emuamp->manifest.ui && emuamp->manifest.library &&
                      emuamp->manifest.overlay && !emuamp->manifest.ui->native_status_bar &&
                      emuamp->resources.contains("font:fonts/VT323-Regular.ttf") &&
                      emuamp->resources.contains("font:fonts/DSEG7Classic-Regular.ttf") &&
                      emuamp->resources.contains("$.library.style.font") &&
                      emuamp->resources.contains("package:art/title-bar.png") &&
                      emuamp->resources.contains("package:art/led-orange.png"),
                  "8.6: the EmuAmp package loads with its layers, art and fonts");
            if (emuamp != with_builtins.shipped.end() && emuamp->manifest.overlay) {
                check(std::holds_alternative<OverlaySettings>(ResolveOverlay("emuamp", *emuamp->manifest.overlay, "", {})),
                      "8.6: the EmuAmp overlay resolves");
            }
        }
        // 8.2 item 3: the five overlay packages are overlay-only, load with no warning and resolve with
        // their defaults; overlay-padrao keeps today's blocks (every block but none new).
        for (const auto id : {"overlay-padrao", "neon", "flat", "compacto", "vidro"}) {
            const auto it = std::ranges::find(with_builtins.manifests, std::string(id), &Manifest::id);
            check(it != with_builtins.manifests.end() && it->overlay && !it->ui && !it->library &&
                      !it->name.empty(),
                  std::string("built-in overlay ") + id + " is listed with only an overlay layer");
            if (it == with_builtins.manifests.end()) {
                continue;
            }
            const auto resolved = ResolveOverlay(id, *it->overlay, "", {});
            check(std::holds_alternative<OverlaySettings>(resolved),
                  std::string("built-in overlay ") + id + " resolves with its defaults");
            for (const auto& group : it->overlay->options) {
                for (const auto& choice : group.choices) {
                    check(std::holds_alternative<OverlaySettings>(
                              ResolveOverlay(id, *it->overlay, "", {{group.id, choice.id}})),
                          std::string("built-in overlay ") + id + " resolves option " + choice.id);
                }
            }
        }
        {
            const auto padrao = std::ranges::find(with_builtins.manifests, std::string("overlay-padrao"),
                                                  &Manifest::id);
            const auto settings = std::get<OverlaySettings>(ResolveOverlay("overlay-padrao", *padrao->overlay, "", {}));
            // Every block but the host ones of 8.4 (ram, ramFree, cpu, vramFree), which a package opts into.
            check(settings.blocks.size() == OverlayBlockNames.size() - 4 && settings.columns == 1 &&
                      settings.anchor == OverlayAnchor::TopLeft && settings.scale == 1.0 &&
                      !settings.style.background && settings.style.colors.at("fps") == "#ff0000" &&
                      settings.style.colors.at("frametime") == "#0000ff",
                  "overlay-padrao shows every block before 8.4 on the window colors with today's labels");
            const auto compact = std::ranges::find(with_builtins.manifests, std::string("compacto"), &Manifest::id);
            check(std::get<OverlaySettings>(ResolveOverlay("compacto", *compact->overlay, "", {})).columns == 2,
                  "compacto has two columns");
        }
        const auto index = ResourceIndex(with_builtins);
        check(index.contains("classic") && index.contains("studio") && index.contains("emuamp") &&
                  index.contains("my-theme"),
              "the resource index lists built-in, shipped and external packages");

        auto art = Json::parse(read("dist/themes/lounge/theme.json"));
        art["id"] = "art-builtin";
        art["library"]["layout"]["children"][0]["sources"] = Json::array({"package:art/back.png", "cover"});
        art["ui"]["style"]["icons"] = {{"settings", "icons/gear.png"}};
        const auto good = LoadBuiltinPackage(art.dump(), "art-builtin", decoder);
        const auto* good_entry = std::get_if<PackageEntry>(&good);
        check(good_entry && good_entry->resources.size() == 2 &&
                  Utf8FromPath(good_entry->resources.at("package:art/back.png")) ==
                      ":/themes/art-builtin/art/back.png" &&
                  good_entry->resources.contains("$.ui.style.icons.settings"),
              "built-in resources are listed under the same keys as an external package's");
        art["library"]["layout"]["children"][0]["sources"] = Json::array({"package:art/missing.png"});
        const auto missing = LoadBuiltinPackage(art.dump(), "art-builtin", decoder);
        const auto* missing_problem = std::get_if<PackageProblem>(&missing);
        check(missing_problem && missing_problem->json_path == "$.library.layout.children[0].sources[0]" &&
                  missing_problem->message.find("missing or cannot be decoded") != std::string::npos,
              "a missing built-in image is a problem with its JSON path");
        check(std::holds_alternative<PackageProblem>(LoadBuiltinPackage(art.dump(), "art-builtin", nullptr)),
              "without a decoder built-in images are not taken on trust");
        const auto misnamed =
            LoadBuiltinPackage(read("src/yuzu/theme/packages/neon/theme.json"), "vidro", decoder);
        const auto* misnamed_problem = std::get_if<PackageProblem>(&misnamed);
        check(misnamed_problem && misnamed_problem->json_path == "$.id",
              "a built-in must be named by its resource folder");
        // A broken later built-in is left out with a problem; Classic and the rest stay.
        auto with_broken = shipped;
        with_broken.push_back({"art-builtin", art.dump()});
        const auto partial = BuildCatalog(with_broken, themes_dir, {}, decoder);
        check(!partial.builtin_error && partial.builtins.size() == BuiltinIds.size() &&
                  std::ranges::any_of(partial.problems, [](const PackageProblem& p) {
                      return p.package == "art-builtin";
                  }),
              "a failing built-in other than the fallback is skipped with a problem");
        // An external package that takes the ID of a shipped one is refused, for each of them.
        for (const auto id : BuiltinIds) {
            const auto dir = tmp.path / ("taken-" + std::string(id));
            WriteFile(dir / "theme.json", R"({"formatVersion": 1, "id": ")" + std::string(id) +
                                              R"(", "name": "Copy", "ui": {"layout": {"type": "libraryHost"}}})");
            const auto taken = LoadPackage(dir);
            const auto* problem = std::get_if<PackageProblem>(&taken);
            check(problem && problem->json_path == "$.id" &&
                      problem->message.find("reserved") != std::string::npos,
                  std::string(id) + " is reserved");
        }
    }

    // Without a saved variant, the list mode picks one that the package defines.
    const auto& classic = catalog.manifests;
    check(ChoiceForMode(ThemeChoice{}, "grid", classic).library_variant == "grid", "grid mode variant");
    check(ChoiceForMode(ThemeChoice{}, "carousel", classic).library_variant == "carousel", "carousel mode variant");
    check(ChoiceForMode(ThemeChoice{}, "tree", classic).library_variant.empty(), "tree mode is the base layout");
    check(ChoiceForMode(ThemeChoice{"classic", "", "my-theme", ""}, "grid", classic).library_variant.empty(),
          "a package without that variant keeps the base layout");
    ThemeChoice explicit_choice;
    explicit_choice.library_variant = "carousel";
    check(ChoiceForMode(explicit_choice, "grid", classic).library_variant == "carousel",
          "a saved variant wins over the list mode");

    // Style resolution (3b item 1)
    check(ParseHex("#112233") == Rgba{0x11, 0x22, 0x33, 255} && ParseHex("#11223344") == Rgba{0x11, 0x22, 0x33, 0x44},
          "hex with and without alpha");
    for (const char* bad : {"", "#12345", "#1234567", "112233", "#11223G"}) {
        check(!ParseHex(bad), bad);
    }
    check(Mix(Rgba{0, 0, 0, 255}, Rgba{200, 100, 50, 0}, 0.5) == Rgba{100, 50, 25, 255}, "mix keeps base alpha");
    check(RelativeLuminance(Rgba{0, 0, 0}) == 0.0 && std::abs(RelativeLuminance(Rgba{255, 255, 255}) - 1.0) < 1e-9,
          "luminance bounds");
    const StyleBase base{Rgba{255, 255, 255}, Rgba{0, 0, 0}, Rgba{0, 0, 255}, Rgba{0, 128, 255}};
    check(!DeclaresLook(Style{}), "an empty style declares no look");
    Style radius_only;
    radius_only.radius = 0;
    check(DeclaresLook(radius_only), "radius alone declares a look");
    const auto defaults = ResolveStyle(Style{}, base);
    check(defaults.surface == base.surface && defaults.radius == 6 && !defaults.dark &&
              defaults.scrim == Rgba{0, 0, 0, 140} && defaults.density == Density::Normal,
          "omitted roles fall back to the base, radius 6 and scrim 55%");
    check(defaults.surface_alt == Mix(base.surface, base.text, 0.08) &&
              defaults.border == Mix(base.surface, base.text, 0.24) &&
              defaults.text_muted == Mix(base.surface, base.text, 0.70),
          "derived roles mix 8, 24 and 70 percent");
    Style dark;
    dark.colors = {{"surface", "#101010"}, {"text", "#F0F0F0"}, {"border", "#FF0000"}};
    dark.density = Density::Large;
    const auto resolved_dark = ResolveStyle(dark, base);
    check(resolved_dark.dark && resolved_dark.border == Rgba{255, 0, 0} &&
              resolved_dark.surface_alt == Mix(Rgba{16, 16, 16}, Rgba{240, 240, 240}, 0.08) &&
              resolved_dark.density == Density::Large,
          "declared roles win; the rest derive from the declared surface and text");
    Style light;
    light.colors = {{"surface", "#C0C0C0"}};
    check(!ResolveStyle(light, base).dark, "light surface is not dark");
    Style edge;
    edge.colors = {{"surface", "#767676"}}; // luminance just above the 0.179 threshold
    check(!ResolveStyle(edge, base).dark, "the threshold is 0.179");
    edge.colors = {{"surface", "#747474"}};
    check(ResolveStyle(edge, base).dark, "just below the threshold is dark");

    check(std::abs(ContrastRatio(Rgba{0, 0, 0}, Rgba{255, 255, 255}) - 21.0) < 1e-9 &&
              std::abs(ContrastRatio(Rgba{9, 9, 9}, Rgba{9, 9, 9}) - 1.0) < 1e-9,
          "contrast ratio bounds");
    check(OnColor(Rgba{0, 0, 128}, Rgba{0, 0, 0}, Rgba{255, 255, 255}) == Rgba{255, 255, 255} &&
              OnColor(Rgba{255, 255, 0}, Rgba{0, 0, 0}, Rgba{255, 255, 255}) == Rgba{0, 0, 0},
          "the text on an accent is the one with more contrast");

    // widgetStyle and fontAntialias (3b item 2): UI layer only
    const auto styled = [&](const char* layer, const Json& style) {
        Json doc = {{"formatVersion", 1}, {"id", "ws"}, {"name", "Ws"}};
        doc["ui"] = {{"layout", {{"type", "libraryHost"}}}};
        doc["library"] = {{"layout", {{"type", "column"}, {"children", Json::array({{{"type", "collection"}, {"view", "grid"}}})}}}};
        doc[layer]["style"] = style;
        return doc;
    };
    const auto ws = ParseManifest(styled("ui", {{"widgetStyle", "windows"}, {"fontAntialias", false}}).dump());
    check(std::holds_alternative<ParsedManifest>(ws) &&
              std::get<ParsedManifest>(ws).manifest.ui->style.widget_style == WidgetStyle::Windows &&
              std::get<ParsedManifest>(ws).manifest.ui->style.font_antialias == false,
          "widgetStyle and fontAntialias parse in the ui layer");
    check(DeclaresLook(std::get<ParsedManifest>(ws).manifest.ui->style),
          "a widget style alone declares a look");
    check(ResolveStyle(std::get<ParsedManifest>(ws).manifest.ui->style, base).widget_style ==
                  WidgetStyle::Windows &&
              !ResolveStyle(std::get<ParsedManifest>(ws).manifest.ui->style, base).font_antialias,
          "widget style and antialias resolve");
    check(ResolveStyle(Style{}, base).widget_style == WidgetStyle::Native && ResolveStyle(Style{}, base).font_antialias,
          "native style and antialiasing by default");
    {
        // Colors without a widget style resolve to Fusion; an explicit native is kept.
        Style colored;
        colored.colors["surface"] = "#f0f0f0";
        check(ResolveStyle(colored, base).widget_style == WidgetStyle::Fusion, "surface alone picks fusion");
        Style text_only;
        text_only.colors["text"] = "#000000";
        check(ResolveStyle(text_only, base).widget_style == WidgetStyle::Fusion, "text alone picks fusion");
        colored.widget_style = WidgetStyle::Native;
        check(ResolveStyle(colored, base).widget_style == WidgetStyle::Native, "explicit native is kept");
        Style accent_only;
        accent_only.colors["accent"] = "#314fef";
        check(ResolveStyle(accent_only, base).widget_style == WidgetStyle::Native, "accent alone stays native");
    }
    reject(styled("ui", {{"widgetStyle", "motif"}}), "$.ui.style.widgetStyle");
    reject(styled("ui", {{"fontAntialias", "no"}}), "$.ui.style.fontAntialias");
    reject(styled("library", {{"widgetStyle", "fusion"}}), "$.library.style.widgetStyle");
    reject(styled("library", {{"fontAntialias", true}}), "$.library.style.fontAntialias");

    // Alpha colors, background and frame (3b item 3)
    const auto parsed_style = [&](const char* layer, const Json& style) {
        return ParseManifest(styled(layer, style).dump());
    };
    const auto glass = parsed_style("ui", {{"surface", "#10203080"}, {"surfaceAlt", "#10203040"}, {"border", "#ffffff40"},
        {"background", {{"image", "package:art/bg.png"}, {"fit", "contain"}}},
        {"frame", {{"image", "package:art/f.png"}, {"slice", Json::array({1, 2, 3, 4})}}}});
    check(std::holds_alternative<ParsedManifest>(glass),
          "translucent surfaces, background and frame parse");
    const auto& glass_style = std::get<ParsedManifest>(glass).manifest.ui->style;
    check(glass_style.background && glass_style.background->image == "art/bg.png" &&
              glass_style.background->fit == Fit::Contain && glass_style.frame &&
              glass_style.frame->image == "art/f.png" && glass_style.frame->slice == std::array<int, 4>{1, 2, 3, 4},
          "background and frame values");
    check(ResolveStyle(glass_style, base).surface == Rgba{0x10, 0x20, 0x30, 0x80} &&
              ResolveStyle(glass_style, base).frame && ResolveStyle(glass_style, base).background,
          "alpha and images reach the resolved style");
    check(DeclaresLook(glass_style), "images and alpha declare a look");
    reject(styled("ui", {{"text", "#ffffff80"}}), "$.ui.style.text");
    reject(styled("ui", {{"scrim", "#000000"}}), "$.ui.style.scrim");
    reject(styled("ui", {{"background", {{"image", "bg.png"}}}}), "$.ui.style.background.image");
    reject(styled("ui", {{"background", {{"image", "package:"}}}}), "$.ui.style.background.image");
    reject(styled("ui", {{"background", {{"image", "package:a.png"}, {"fit", "stretch"}}}}), "$.ui.style.background.fit");
    reject(styled("ui", {{"background", {{"image", "package:a.png"}, {"extra", 1}}}}), "$.ui.style.background.extra");
    reject(styled("library", {{"background", {{"image", "package:a.png"}}}}), "$.library.style.background");
    reject(styled("ui", {{"frame", {{"image", "package:a.png"}, {"slice", Json::array({1, 2, 3})}}}}), "$.ui.style.frame.slice");
    reject(styled("ui", {{"frame", {{"image", "package:a.png"}, {"slice", Json::array({1, 2, 3, -1})}}}}), "$.ui.style.frame.slice[3]");
    reject(styled("ui", {{"frame", {{"image", "package:a.png"}, {"slice", Json::array({1, 2, 3, 5000})}}}}), "$.ui.style.frame.slice[3]");
    check(std::holds_alternative<ParsedManifest>(parsed_style("library", {{"frame", {{"image", "package:a.png"}, {"slice", Json::array({1, 1, 1, 1})}}}})),
          "a library layer accepts a frame");

    // Status chips (3b item 4)
    const auto chips = parsed_style("ui", {{"statusChips", {{"renderer", {{"border", "#00FF00"}, {"text", "#FF00FF80"}}},
                                                           {"aa", {{"text", "#FFFFFF"}}}}}});
    check(std::holds_alternative<ParsedManifest>(chips), "status chips parse");
    const auto& chip_style = std::get<ParsedManifest>(chips).manifest.ui->style;
    check(chip_style.status_chips.size() == 2 && chip_style.status_chips.at("renderer").border == "#00FF00" &&
              !chip_style.status_chips.at("aa").border && DeclaresLook(chip_style),
          "chip colors and omissions");
    const auto resolved_chips = ResolveStyle(chip_style, base);
    check(resolved_chips.status_chips.at("renderer").first == Rgba{0, 255, 0} &&
              resolved_chips.status_chips.at("renderer").second == Rgba{255, 0, 255, 0x80} &&
              !resolved_chips.status_chips.at("aa").first,
          "chip colors resolve with alpha");
    for (const auto id : StatusChipIds) {
        check(std::holds_alternative<ParsedManifest>(parsed_style("ui", {{"statusChips", {{std::string(id), {{"text", "#112233"}}}}}})),
              std::string(id));
    }
    reject(styled("ui", {{"statusChips", {{"wifi", {{"text", "#112233"}}}}}}), "$.ui.style.statusChips.wifi");
    reject(styled("ui", {{"statusChips", {{"aa", Json::object()}}}}), "$.ui.style.statusChips.aa");
    reject(styled("ui", {{"statusChips", {{"aa", {{"text", "red"}}}}}}), "$.ui.style.statusChips.aa.text");
    reject(styled("ui", {{"statusChips", {{"aa", {{"glow", "#112233"}}}}}}), "$.ui.style.statusChips.aa.glow");
    reject(styled("ui", {{"statusChips", Json::array()}}), "$.ui.style.statusChips");
    reject(styled("library", {{"statusChips", {{"aa", {{"text", "#112233"}}}}}}), "$.library.style.statusChips");

    // Non-ASCII package folders and resource names (3b-D2): paths are built from and reported as UTF-8
    const std::string unicode_dir = "Jo\u00e3o-\u00e7"; // "João-ç"
    const auto u_themes = tmp.path / "themes-utf8";
    const auto u_pkg = PathFromUtf8(unicode_dir);
    WritePng(u_themes / u_pkg / PathFromUtf8("icons/\u00edcone.png"), 16, 16);
    WritePng(u_themes / u_pkg / PathFromUtf8("art/c\u00e9u.png"), 16, 16);
    WriteFile(u_themes / u_pkg / PathFromUtf8("fonts/f\u00f4rma.ttf"), std::string("\x00\x01\x00\x00-font", 9));
    WriteFile(u_themes / u_pkg / "theme.json", R"json({
        "formatVersion": 1, "id": "joao", "name": "Jo\u00e3o",
        "ui": {"style": {"font": "fonts/f\u00f4rma.ttf", "icons": {"play": "icons/\u00edcone.png"},
                         "background": {"image": "package:art/c\u00e9u.png"}},
               "layout": {"type": "libraryHost"}}
    })json");
    WriteFile(u_themes / PathFromUtf8("Jo\u00e3o-ruim") / "keep.txt", "x"); // no theme.json
    const auto u_found = DiscoverPackages(u_themes);
    check(u_found.packages.size() == 1 && u_found.packages[0].manifest.id == "joao",
          "a package under a non-ASCII folder with non-ASCII resource names loads");
    const auto u_canonical = std::filesystem::canonical(u_themes / u_pkg);
    check(u_found.packages[0].resources.size() == 3 &&
              u_found.packages[0].resources.at("$.ui.style.icons.play") ==
                  u_canonical / PathFromUtf8("icons/\u00edcone.png") &&
              u_found.packages[0].resources.at("$.ui.style.font") ==
                  u_canonical / PathFromUtf8("fonts/f\u00f4rma.ttf") &&
              u_found.packages[0].resources.at("$.ui.style.background.image") ==
                  u_canonical / PathFromUtf8("art/c\u00e9u.png"),
          "resource paths keep the non-ASCII names");
    check(Utf8FromPath(u_found.packages[0].listed_dir.filename()) == unicode_dir,
          "the listed folder reads back as the same UTF-8 text");
    check(u_found.problems.size() == 1 && u_found.problems[0].package == "Jo\u00e3o-ruim",
          "a problem is labelled with the UTF-8 folder name");

    // 3b-D3: the package: prefix is checked by content, not only by length
    for (const char* text : {"pack:art/bg.png", "Package:art/bg.png", "packages/art/bg.png", "xxxxxxxx/art"}) {
        reject(styled("ui", {{"background", {{"image", text}}}}), "$.ui.style.background.image");
        reject(styled("ui", {{"frame", {{"image", text}, {"slice", Json::array({1, 1, 1, 1})}}}}),
               "$.ui.style.frame.image");
    }

    // 4.0 Vitrine fixture (logo, description, align, fade effect, carousel)
    const auto vitrine = ParseManifest(R"json({
        "formatVersion": 1, "id": "vitrine", "name": "Vitrine",
        "library": {"layout": {"type": "column", "children": [
            {"type": "row", "grow": 3, "children": [
                {"type": "column", "grow": 1, "padding": 24, "children": [
                    {"type": "image", "sources": ["logo"], "fit": "contain", "align": "start"},
                    {"type": "text", "field": "title"},
                    {"type": "text", "field": "description"}]},
                {"type": "image", "grow": 1, "sources": ["screenshot", "cover"], "fit": "cover",
                 "effects": [{"type": "fade", "sides": ["left", "bottom"], "width": 160}]}]},
            {"type": "collection", "id": "faixa", "view": "carousel", "grow": 2,
             "focusAnchor": 0.5, "neighborScale": 1, "overlap": 0, "visibleNeighbors": 4,
             "rowFields": [{"field": "title", "line": 1}, {"field": "icon", "line": 2, "size": 32}],
             "cardRows": true, "tilt": -12.5, "tiltStep": 5.0},
            {"type": "hints"}]}}
    })json");
    check(std::holds_alternative<ParsedManifest>(vitrine) &&
              std::get<ParsedManifest>(vitrine).warnings.empty(),
          "vitrine 4.0 fixture parses without warnings");

    // 4a-B1: ordered options, style/patch conflicts, custom-layout variant target check, package: in non-default
    const auto opts_doc = ParseManifest(R"json({
        "formatVersion": 1, "id": "opts", "name": "Opts",
        "library": {
            "style": {"surface": "#101010", "accent": "#112233", "accentFrom": "cover",
                      "accentGradient": ["#112233", "#445566"], "focusGlow": 8},
            "layout": {"type": "column", "children": [
                {"id": "games", "type": "collection", "view": "grid", "grow": 1},
                {"id": "art", "type": "image", "sources": ["cover"], "minSize": [10, 10], "maxSize": [500, 500]}
            ]},
            "options": {
                "art-mode": {
                    "default": "cover",
                    "choices": {
                        "cover": {"patches": [{"target": "art", "set": {"sources": ["cover"]}}]},
                        "custom": {"patches": [{"target": "art", "set": {"sources": ["package:art/alt.png"]}}]}
                    }
                },
                "palette": {
                    "choices": {
                        "blue": {"style": {"accent": "#0044ff"}},
                        "red": {"style": {"accent": "#ff2200"}}
                    }
                }
            }
        }
    })json");
    check(std::holds_alternative<ParsedManifest>(opts_doc), "options manifest parses");
    {
        const auto& m = std::get<ParsedManifest>(opts_doc).manifest;
        check(m.library->options.size() == 2 &&
                  m.library->options[0].id == "art-mode" &&
                  m.library->options[1].id == "palette" &&
                  m.library->options[1].default_choice == "blue",
              "options preserve JSON order and implicit first default");
        check(std::ranges::any_of(m.library->package_sources, [](const PackageSource& ps) {
            return ps.resource == "art/alt.png";
        }),
              "non-default option package: source is recorded in package_sources");
        const auto s_red = ResolveLayerStyle(*m.library, {{"palette", "red"}});
        check(s_red.colors.at("accent") == "#ff2200", "option style overlay resolves");
        const auto r_obsolete = ResolveLayout(*m.library, "", {{"art-mode", "deleted"}}, 800, 600);
        check(r_obsolete.node != nullptr && !r_obsolete.fallback_logs.empty(),
              "obsolete saved option falls back to default with log");
    }

    // Conflict between option groups in patches and style
    {
        const auto conflict_patch = ParseManifest(R"json({
            "formatVersion": 1, "id": "cp", "name": "CP",
            "library": {
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "options": {
                    "g1": {"choices": {"a": {"patches": [{"target": "g", "set": {"grow": 1}}]}}},
                    "g2": {"choices": {"b": {"patches": [{"target": "g", "set": {"grow": 2}}]}}}
                }
            }
        })json");
        check(std::holds_alternative<Error>(conflict_patch) &&
                  std::get<Error>(conflict_patch).message.find("$.library.options.g1") != std::string::npos,
              "patch conflict between option groups cites both JSON paths");

        const auto conflict_style = ParseManifest(R"json({
            "formatVersion": 1, "id": "cs", "name": "CS",
            "library": {
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "options": {
                    "g1": {"choices": {"a": {"style": {"accent": "#111111"}}}},
                    "g2": {"choices": {"b": {"style": {"accent": "#222222"}}}}
                }
            }
        })json");
        check(std::holds_alternative<Error>(conflict_style) &&
                  std::get<Error>(conflict_style).message.find("$.library.options.g1") != std::string::npos,
              "style conflict between option groups cites both JSON paths");

        const auto missing_in_variant = ParseManifest(R"json({
            "formatVersion": 1, "id": "mv", "name": "MV",
            "library": {
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "variants": {"alt": {"layout": {"type": "column", "children": [{"id": "other", "type": "collection", "view": "list"}]}}},
                "options": {
                    "g1": {"choices": {"a": {"patches": [{"target": "g", "set": {"grow": 2}}]}}}
                }
            }
        })json");
        check(std::holds_alternative<Error>(missing_in_variant),
              "option targeting node absent in full-layout variant is rejected");
    }

    // ThemeChoice round-trip with uiOptions/libraryOptions and v1 backward compatibility
    {
        ThemeChoice c{"vitrine", "wide", "vitrine", "", {{"density", "compact"}}, {{"art-mode", "custom"}}};
        const auto rt = ParseChoice(FormatChoice(c));
        check(std::holds_alternative<ThemeChoice>(rt) && std::get<ThemeChoice>(rt) == c,
              "ThemeChoice round-trips uiOptions and libraryOptions");
        // The ini layer rewrites strings both ways (frontend_common/config.cpp AdjustOutputString:
        // '\\' -> '/', "//" -> "/"; ReadStringSetting: '"' removed, "//" -> "/"): a saved choice with
        // a variant and options on both layers must come back equal.
        const auto through_ini = [](std::string value) {
            const auto replace_all = [&](std::string_view from, std::string_view to) {
                for (auto at = value.find(from); at != std::string::npos;
                     at = value.find(from, at + to.size())) {
                    value.replace(at, from.size(), to);
                }
            };
            replace_all("\\", "/");
            replace_all("//", "/");
            replace_all("\"", "");
            replace_all("//", "/");
            return value;
        };
        const ThemeChoice rich{"studio", "titles", "lounge", "carousel",
                               {{"scheme", "light"}}, {{"art", "plain"}, {"scheme", "warm"}}};
        const auto stored = ParseChoice(through_ini(FormatChoice(rich)));
        check(std::holds_alternative<ThemeChoice>(stored) && std::get<ThemeChoice>(stored) == rich,
              "ThemeChoice survives the ini string transforms");
        // v1 JSON never survived the ini (quotes stripped), so it is reported and Classic is used.
        const auto v1 = ParseChoice(R"({"v":1,"ui":"classic","uiVariant":"","library":"classic","libraryVariant":""})");
        check(std::holds_alternative<ChoiceError>(v1), "ThemeChoice reports a v1 JSON value");
        for (const char* bad : {"v2|ui=a|uiv=|uio=|lib=a|libv=", "v2|ui=a|uiv=|uio=|lib=a|libv=|libo=|x=1",
                                "v2|ui=a|ui=b|uiv=|uio=|lib=a|libv=", "v2|ui=a|uiv=|uio=g|lib=a|libv=|libo=",
                                "v2|ui=a|uiv=|uio=g:a+g:b|lib=a|libv=|libo=", "v3|ui=a|uiv=|uio=|lib=a|libv=|libo="}) {
            check(std::holds_alternative<ChoiceError>(ParseChoice(bad)), bad);
        }
    }

    // 4a-B2: aspect breakpoints & height-only crossing
    {
        const auto bp_doc = ParseManifest(R"json({
            "formatVersion": 1, "id": "bp", "name": "BP",
            "library": {
                "layout": {"type": "column", "gap": 10, "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "breakpoints": [
                    {"maxWidth": 1000, "minAspect": 1.0, "maxAspect": 2.0, "patches": [{"target": "g", "set": {"view": "tree"}}]},
                    {"maxWidth": 1000, "minAspect": 1.2, "maxAspect": 1.4, "patches": [{"target": "g", "set": {"view": "list"}}]}
                ]
            }
        })json");
        check(std::holds_alternative<ParsedManifest>(bp_doc), "aspect breakpoints parse");
        const auto& lib = *std::get<ParsedManifest>(bp_doc).manifest.library;
        const auto r_43 = ResolveLayout(lib, "", {}, 800, 600); // aspect 1.333 -> narrower span [1.2, 1.4]
        const auto r_11 = ResolveLayout(lib, "", {}, 800, 800); // aspect 1.0 -> wider span [1.0, 2.0]
        check(r_43.node->children[0].view == View::List &&
                  r_11.node->children[0].view == View::Tree &&
                  r_43.key != r_11.key,
              "height-only change crosses aspect breakpoint and tie-breaks by narrowest span");
        const auto r_43_same = ResolveLayout(lib, "", {}, 800, 610); // aspect 1.311 -> still [1.2, 1.4]
        check(r_43_same.key == r_43.key, "same aspect band keeps identical resolution key");
    }

    // 4a-B3 / 4a-B4: 4.0e clamps + Catalog warning counts
    {
        const auto clamp_doc = ParseManifest(R"json({
            "formatVersion": 1, "id": "clamp", "name": "Clamp",
            "library": {
                "style": {"radius": 999, "focusGlow": -5},
                "layout": {"type": "column", "minSize": [300, -10], "maxSize": [200, 400], "children": [
                    {"id": "g", "type": "collection", "view": "carousel", "visibleNeighbors": 50,
                     "tilt": 90, "tiltStep": -90, "rowFields": [{"field": "icon", "size": 4}]},
                    {"id": "img", "type": "image", "sources": ["cover"],
                     "effects": [{"type": "dim", "amount": 2.0}, {"type": "fade", "sides": ["left"], "width": 999}]}
                ]}
            }
        })json");
        check(std::holds_alternative<ParsedManifest>(clamp_doc), "4.0e clamps out-of-range values");
        const auto& pm = std::get<ParsedManifest>(clamp_doc);
        check(pm.warnings.size() == 10 &&
                  pm.manifest.library->style.radius == 64 &&
                  pm.manifest.library->style.focus_glow == 0 &&
                  pm.manifest.library->layout->base.min_size == std::array<int, 2>{200, 0} &&
                  pm.manifest.library->layout->base.children[0].visible_neighbors == 12 &&
                  pm.manifest.library->layout->base.children[0].tilt == 45.0 &&
                  pm.manifest.library->layout->base.children[0].tilt_step == -45.0 &&
                  pm.manifest.library->layout->base.children[0].row_fields[0].size == 16 &&
                  pm.manifest.library->layout->base.children[1].effects[0].amount == 1.0 &&
                  pm.manifest.library->layout->base.children[1].effects[1].width == 512,
              "4.0e clamps every bounded property and records warnings");
        reject(Json{{"formatVersion", 1}, {"id", "badtype"}, {"name", "Bad"},
                    {"library", {{"layout", {{"type", "collection"}, {"view", "carousel"}, {"tilt", "wide"}}}}}},
               "$.library.layout.tilt");
    }

    // 4a-B1 / 4a-B3 delta: ResolveLayout option error, ResolveLayerStyleWithKeys, 64-bit clamp, option warnings
    {
        const auto err_doc = ParseManifest(R"json({
            "formatVersion": 1, "id": "opterr", "name": "OptErr",
            "library": {
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "options": {
                    "bad": {"choices": {
                        "ok": {},
                        "a": {"patches": [{"target": "g", "set": {"view": "list"}}]}
                    }}
                }
            }
        })json");
        check(std::holds_alternative<ParsedManifest>(err_doc), "option parse succeeds");
        Layer err_layer = *std::get<ParsedManifest>(err_doc).manifest.library;
        err_layer.options[0].choices[1].patches_json = R"([{"target":"missing","set":{"view":"list"}}])";
        const auto res = ResolveLayout(err_layer, "", {{"bad", "a"}}, 800, 600);
        check(res.error.has_value() && res.error->path.find("options") != std::string::npos,
              "4a-B1: ResolveLayout returns error instead of throwing on invalid option patch");

        const auto style_doc = ParseManifest(R"json({
            "formatVersion": 1, "id": "optstyle", "name": "OptStyle",
            "library": {
                "style": {"font": "package:fonts/base.ttf"},
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "options": {
                    "theme": {"choices": {
                        "dark": {"style": {"icons": {"play": "package:icons/play.svg"}}}
                    }}
                }
            }
        })json");
        check(std::holds_alternative<ParsedManifest>(style_doc), "option style parse succeeds");
        const auto& sm = std::get<ParsedManifest>(style_doc).manifest;
        const auto sk = ResolveLayerStyleWithKeys(*sm.library, "$.library", {{"theme", "dark"}});
        check(sk.font_key == "$.library.style.font" &&
                  sk.icon_keys.at("play") == "$.library.options.theme.choices.dark.style.icons.play",
              "4a-B1: ResolveLayerStyleWithKeys tracks option resource keys");

        const auto big_doc = ParseManifest(R"json({
            "formatVersion": 1, "id": "big64", "name": "Big64",
            "library": {
                "style": {"radius": 4294967296},
                "layout": {"type": "column", "children": [{"id": "g", "type": "collection", "view": "grid"}]},
                "options": {
                    "opt": {"choices": {
                        "c": {"style": {"focusGlow": 999}}
                    }}
                }
            }
        })json");
        check(std::holds_alternative<ParsedManifest>(big_doc), "64-bit int and option warnings parse");
        const auto& bm = std::get<ParsedManifest>(big_doc);
        check(bm.manifest.library->style.radius == 64 && bm.warnings.size() == 2 &&
                  bm.warnings[0].raw_value.find("4294967296") != std::string::npos,
              "4a-B3: 64-bit integer clamped without UB and option warnings collected");
    }

    // 4b.3 item 1 (4b-B1, 4b-B5): details with and without children, the closed text fields, and
    // `visible` set by a node, a variant patch, an option and a breakpoint.
    {
        const auto library = [](const Json& layout) {
            return Json{{"formatVersion", 1}, {"id", "t"}, {"name", "T"},
                        {"library", {{"layout", layout}}}};
        };
        const auto details_of = [&](const Json& panel) {
            return library({{"type", "row"}, {"children", Json::array({
                {{"type", "collection"}, {"id", "games"}, {"view", "grid"}}, panel})}});
        };
        const auto plain = ParseManifest(details_of({{"type", "details"}}).dump());
        check(std::holds_alternative<ParsedManifest>(plain) &&
                  std::get<ParsedManifest>(plain).manifest.library->layout->base.children[1]
                      .children.empty(),
              "details without children stays valid (v1 panel)");
        const auto panel = ParseManifest(details_of({{"type", "details"}, {"gap", 4}, {"padding", 8},
            {"children", Json::array({
                {{"type", "image"}, {"sources", Json::array({"cover", "icon"})}},
                {{"type", "column"}, {"children", Json::array({
                    {{"type", "text"}, {"field", "title"}},
                    {{"type", "text"}, {"field", "programId"}}})}},
                {{"type", "actions"}, {"items", Json::array({"play"})}, {"emphasis", "primary"}}})}})
                                         .dump());
        check(std::holds_alternative<ParsedManifest>(panel), "details with children parses");
        const auto& details = std::get<ParsedManifest>(panel).manifest.library->layout->base.children[1];
        check(details.kind == Kind::Details && details.children.size() == 3 && details.gap == 4 &&
                  details.padding == 8 && details.children[1].children[1].field == "programId",
              "details keeps its children, gap and padding");
        for (const char* forbidden : {"collection", "libraryHost", "search", "hints", "details"}) {
            Json child = {{"type", forbidden}};
            if (std::string_view(forbidden) == "collection") {
                child["view"] = "grid";
            }
            // Nested one level down: the rule holds for the whole subtree, not only direct children.
            reject(details_of({{"type", "details"}, {"children", Json::array({
                       {{"type", "column"}, {"children", Json::array({child})}}})}}),
                   "$.library.layout.children[1].children[0].children[0].type");
        }
        reject(details_of({{"type", "details"}, {"children", Json::array()}}),
               "$.library.layout.children[1].children");
        // 8.16: the six local metadata texts join the accepted fields.
        for (const char* field :
             {"title", "description", "playTime", "programId", "fileType", "size", "ordinal",
              "developer", "publisher", "genre", "releaseDate", "players", "rating"}) {
            const auto doc = details_of({{"type", "text"}, {"field", field}});
            check(std::holds_alternative<ParsedManifest>(ParseManifest(doc.dump())), field);
        }
        // A name that is not a field is still refused, with its JSON path; so is a near miss.
        reject(details_of({{"type", "text"}, {"field", "studio"}}),
               "$.library.layout.children[1].field");
        reject(details_of({{"type", "text"}, {"field", "release_date"}}),
               "$.library.layout.children[1].field");
        reject(details_of({{"type", "details"}, {"visible", "no"}}),
               "$.library.layout.children[1].visible");

        auto folding = details_of({{"type", "details"}, {"id", "panel"}});
        folding["library"]["variants"] = {
            {"titles", Json::array({{{"target", "panel"}, {"set", {{"visible", false}}}}})}};
        folding["library"]["options"] = {{"panel", {{"default", "shown"}, {"choices", {
            {"shown", Json::object()},
            {"hidden", {{"patches", Json::array({{{"target", "panel"}, {"set", {{"visible", false}}}}})}}}}}}}};
        folding["library"]["breakpoints"] = Json::array({{{"maxWidth", 600}, {"patches",
            Json::array({{{"target", "panel"}, {"set", {{"visible", false}}}}})}}});
        const auto parsed_fold = ParseManifest(folding.dump());
        check(std::holds_alternative<ParsedManifest>(parsed_fold), "visible patches parse");
        const auto& fold = *std::get<ParsedManifest>(parsed_fold).manifest.library;
        const auto panel_visible = [&](std::string_view variant,
                                       const std::map<std::string, std::string>& options, int width) {
            const auto resolved = ResolveLayout(fold, variant, options, width, 600);
            return resolved.node != nullptr && resolved.node->children[1].visible;
        };
        check(panel_visible("", {}, 900), "details visible by default");
        check(!panel_visible("titles", {}, 900), "a variant hides details");
        check(!panel_visible("", {{"panel", "hidden"}}, 900), "an option hides details");
        check(!panel_visible("", {}, 500), "a breakpoint hides details");
        check(panel_visible("", {}, 601), "details back above the breakpoint");
    }

    // 4b.3 item 5 (4b-D2): the primary button keeps AA text over both gradient ends, else goes solid.
    {
        const auto resolved = [](const char* json) {
            const auto doc = ParseManifest(std::string(R"({"formatVersion": 1, "id": "p", "name": "P",
                "library": {"layout": {"type": "collection", "view": "grid"}, "style": )") + json + "}}");
            return ResolveStyle(std::get<ParsedManifest>(doc).manifest.library->style,
                                StyleBase{{20, 20, 20, 255}, {240, 240, 240, 255}, {80, 120, 255, 255},
                                          {255, 255, 255, 255}});
        };
        const auto dark = PrimaryButtonColors(
            resolved(R"({"accent": "#1d3fae", "accentGradient": ["#1d3fae", "#4b1d9e"]})"));
        check(dark.gradient && ContrastRatio(dark.start, dark.text) >= MinimumContrast &&
                  ContrastRatio(dark.end, dark.text) >= MinimumContrast,
              "dark gradient keeps its fill with AA text on both ends");
        const auto split = PrimaryButtonColors(
            resolved(R"({"accent": "#2050c0", "accentGradient": ["#ffffff", "#000000"]})"));
        check(!split.gradient && split.start == Rgba{0x20, 0x50, 0xC0, 255} &&
                  ContrastRatio(split.start, split.text) >= MinimumContrast,
              "light-to-dark gradient falls back to the solid accent");
        const auto solid = PrimaryButtonColors(resolved(R"({"accent": "#ffd400"})"));
        check(!solid.gradient && solid.text == Rgba{0, 0, 0, 255}, "solid accent takes its best text");
    }

    // 5a item 1: option groups and choices carry the package's label, and iconSet names one of the
    // embedded icon sets, from the one table the applier also reads.
    {
        const auto named = ParseManifest(R"json({
          "formatVersion": 1, "id": "named", "name": "Named",
          "ui": {"layout": {"type": "libraryHost"}, "style": {"iconSet": "midnight-blue"},
            "options": {"colors": {"name": "Colors", "default": "plain", "choices": {
              "plain": {}, "night": {"name": "Night", "style": {"iconSet": "colorful-dark"}}}}}}
        })json");
        check(std::holds_alternative<ParsedManifest>(named), "named options and iconSet parse");
        const auto& ui = *std::get<ParsedManifest>(named).manifest.ui;
        check(ui.style.icon_set == IconSet::MidnightBlue, "iconSet is read into the UI style");
        check(ui.options.size() == 1 && ui.options[0].name == "Colors" &&
                  ui.options[0].choices[0].name.empty() && ui.options[0].choices[1].name == "Night",
              "group and choice names are read; an omitted name stays empty");
        check(ResolveLayerStyle(ui, {{"colors", "night"}}).icon_set == IconSet::ColorfulDark,
              "a choice's iconSet overrides the layer's");
        const auto layer_doc = [](Json ui_layer, Json library_layer) {
            Json doc{{"formatVersion", 1}, {"id", "n"}, {"name", "N"},
                     {"ui", {{"layout", {{"type", "libraryHost"}}}}},
                     {"library", {{"layout", {{"type", "collection"}, {"view", "grid"}}}}}};
            doc["ui"].update(ui_layer);
            doc["library"].update(library_layer);
            return doc;
        };
        reject(layer_doc({{"style", {{"iconSet", "qdarkstyle"}}}}, Json::object()),
               "$.ui.style.iconSet");
        reject(layer_doc(Json::object(), {{"style", {{"iconSet", "colorful"}}}}),
               "$.library.style.iconSet");
        reject(layer_doc({{"options", {{"g", {{"name", ""}, {"choices", {{"a", Json::object()}}}}}}}},
                         Json::object()),
               "$.ui.options.g.name");
        reject(layer_doc({{"options", {{"g", {{"choices", {{"a", {{"name", 3}}}}}}}}}}, Json::object()),
               "$.ui.options.g.choices.a.name");
        // Each row names a set the build carries: an icons/<qt> resource prefix with its index.theme.
        for (const auto& row : IconSets) {
            bool found = false;
            const auto folder = std::filesystem::path("dist/qt_themes") / std::string(row.qt);
            std::error_code missing;
            for (const auto& entry : std::filesystem::directory_iterator(folder, missing)) {
                if (entry.path().extension() != ".qrc") {
                    continue;
                }
                std::ifstream in(entry.path());
                const std::string qrc{std::istreambuf_iterator<char>(in), {}};
                found = found ||
                        (qrc.find("prefix=\"icons/" + std::string(row.qt) + "\"") != std::string::npos &&
                         qrc.find("index.theme") != std::string::npos);
            }
            check(found && std::filesystem::exists(folder / "icons" / "index.theme"),
                  "icon set " + std::string(row.json) + " is an embedded icon theme");
        }
    }

    // 5a item 2: Classic carries the system colors and the six old Qt styles as data, each with its
    // icon set; "dark" comes from the surface of the choice, not from its name.
    {
        std::ifstream in("src/yuzu/theme/packages/classic/theme.json");
        const std::string bytes{std::istreambuf_iterator<char>(in), {}};
        const auto parsed = ParseManifest(bytes);
        check(std::holds_alternative<ParsedManifest>(parsed), "shipped Classic parses");
        const auto& ui = *std::get<ParsedManifest>(parsed).manifest.ui;
        check(ui.options.size() == 1 && ui.options[0].id == "colors" &&
                  ui.options[0].default_choice == "system",
              "Classic has one color group whose default follows the system");
        struct Expected {
            const char* id;
            IconSet icons;
            bool declares;
            bool dark;
        };
        constexpr Expected expected[] = {
            {"system", IconSet::Colorful, false, false},
            {"default", IconSet::Default, true, false},
            {"default-colorful", IconSet::Colorful, true, false},
            {"dark", IconSet::Dark, true, true},
            {"dark-colorful", IconSet::ColorfulDark, true, true},
            {"midnight-blue", IconSet::MidnightBlue, true, true},
            {"midnight-blue-colorful", IconSet::ColorfulMidnightBlue, true, true},
        };
        const auto& choices = ui.options[0].choices;
        check(choices.size() == std::size(expected), "Classic has seven color choices");
        // A light system palette: "system" stays on it, the others bring their own surface.
        const StyleBase light{{240, 240, 240, 255}, {0, 0, 0, 255}, {0, 120, 215, 255},
                              {0, 120, 215, 255}};
        for (std::size_t i = 0; i < std::size(expected) && i < choices.size(); ++i) {
            const auto& want = expected[i];
            const std::string id = want.id;
            check(choices[i].id == id && !choices[i].name.empty(), "Classic choice " + id + " is named");
            const auto style = ResolveLayerStyle(ui, {{"colors", id}});
            check(style.icon_set == want.icons, "Classic choice " + id + " picks its icon set");
            check(DeclaresLook(style) == want.declares, "Classic choice " + id + " declares its look");
            check(ResolveStyle(style, light).dark == want.dark, "Classic choice " + id + " dark");
        }
    }

    // 5a item 3: no old style sheet is in the build or opened; the one structural sheet is shared and
    // takes its colors from the palette and its three status tokens.
    {
        const auto read = [](const std::filesystem::path& path) {
            std::ifstream in(path);
            return std::string{std::istreambuf_iterator<char>(in), {}};
        };
        for (const auto& entry : std::filesystem::recursive_directory_iterator("dist/qt_themes")) {
            const auto& path = entry.path();
            check(path.extension() != ".qss", "no style sheet left in " + path.string());
            if (path.extension() == ".qrc") {
                const auto qrc = read(path);
                std::size_t prefixes = 0;
                for (auto at = qrc.find("prefix=\""); at != std::string::npos;
                     at = qrc.find("prefix=\"", at + 1)) {
                    ++prefixes;
                    check(qrc.compare(at + 8, 6, "icons/") == 0,
                          path.string() + " registers only icon sets");
                }
                check(prefixes > 0, path.string() + " registers its icon set");
            }
        }
        for (const char* file : {"src/yuzu/main_window.cpp", "src/yuzu/configuration/configure_ui.cpp",
                                 "src/yuzu/theme/style_apply.cpp", "src/yuzu/theme/theme_host.cpp"}) {
            check(read(file).find("style.qss") == std::string::npos,
                  std::string(file) + " opens no style.qss");
        }
        const auto structure = read("src/yuzu/theme/structure.qss");
        for (const char* token : {"@renderer-off@", "@gpu-on@", "@gpu-off@"}) {
            check(structure.find(token) != std::string::npos, std::string("structure carries ") + token);
        }
        check(structure.find("qss_icons") == std::string::npos && structure.find("palette(") != std::string::npos,
              "the structural sheet uses the palette and no image of the old sheets");
    }

    // 5a item 4: each old Qt style name becomes Classic with its colors, once; an unknown one is
    // reported (nullopt) so the caller keeps the system colors. The migrated choice, with its option,
    // survives the ini like any other.
    {
        constexpr std::pair<const char*, const char*> old_names[] = {
            {"default", "default"},
            {"colorful", "default-colorful"},
            {"qdarkstyle", "dark"},
            {"colorful_dark", "dark-colorful"},
            {"qdarkstyle_midnight_blue", "midnight-blue"},
            {"colorful_midnight_blue", "midnight-blue-colorful"},
        };
        const auto through_ini = [](std::string value) {
            for (const std::string_view from : {"\\", "//", "\"", "//"}) {
                const std::string_view to = from == "\\" || from == "//" ? "/" : "";
                for (auto at = value.find(from); at != std::string::npos;
                     at = value.find(from, at + to.size())) {
                    value.replace(at, from.size(), to);
                }
            }
            return value;
        };
        for (const auto& [old_name, colors] : old_names) {
            const auto migrated = MigrateLegacyTheme(old_name);
            ThemeChoice want;
            want.ui_options = {{"colors", colors}};
            check(migrated && *migrated == want && migrated->ui_id == "classic" &&
                      migrated->library_id == "classic",
                  std::string("old theme ") + old_name + " migrates to Classic " + colors);
            const auto stored = ParseChoice(through_ini(FormatChoice(want)));
            check(std::holds_alternative<ThemeChoice>(stored) && std::get<ThemeChoice>(stored) == want,
                  std::string("Classic colors ") + colors + " round-trip through the ini");
        }
        for (const char* unknown : {"", "default_dark", "Dark", "solarized"}) {
            check(!MigrateLegacyTheme(unknown), std::string("old theme '") + unknown + "' is unknown");
        }
        // The old key is deleted on save whenever a choice exists, so every branch decides or logs.
        const auto none = MigrateAppearance("v2|ui=studio|uiv=|uio=|lib=classic|libv=|libo=", "");
        check(none.choice_text == "v2|ui=studio|uiv=|uio=|lib=classic|libv=|libo=" && none.log.empty(),
              "no old theme: choice unchanged, nothing logged");
        ThemeChoice dark;
        dark.ui_options = {{"colors", "dark"}};
        for (const char* saved : {"", "v9|garbage"}) {
            const auto m = MigrateAppearance(saved, "qdarkstyle");
            check(m.choice_text == FormatChoice(dark) && !m.log.empty() && !m.warning,
                  std::string("empty or unreadable choice '") + saved + "' migrates the old theme");
        }
        const auto unknown = MigrateAppearance("v9|garbage", "solarized");
        check(unknown.choice_text == FormatChoice(ThemeChoice{}) && unknown.warning,
              "unknown old theme over an unreadable choice: Classic, warned");
        ThemeChoice classic_lib;
        classic_lib.library_id = "grid-lib";
        ThemeChoice classic_lib_dark = classic_lib;
        classic_lib_dark.ui_options = {{"colors", "dark"}};
        const auto merged = MigrateAppearance(FormatChoice(classic_lib), "qdarkstyle");
        check(merged.choice_text == FormatChoice(classic_lib_dark) && !merged.log.empty() &&
                  !merged.warning,
              "Classic choice without colors gains the old theme's colors");
        ThemeChoice studio;
        studio.ui_id = "studio";
        ThemeChoice colored;
        colored.ui_options = {{"colors", "default"}};
        for (const auto& kept : {studio, colored}) {
            const auto m = MigrateAppearance(FormatChoice(kept), "qdarkstyle");
            check(m.choice_text == FormatChoice(kept) && m.warning &&
                      m.log.find("dropped") != std::string::npos,
                  "other readable choice is kept and the drop is logged: " + FormatChoice(kept));
        }

    }

    // 8.2 item 1: the overlay layer. Closed block and anchor names, errors with the JSON path, numbers
    // out of range clamped with a warning (4.0e), option groups that may not change the same key.
    {
        const auto overlay_doc = [](const std::string& overlay) {
            return ParseManifest(R"({"formatVersion": 1, "id": "ovl", "name": "Ovl", "overlay": )" +
                                 overlay + "}");
        };
        const auto error_at = [&](const std::string& overlay, std::string_view path) {
            const auto parsed = overlay_doc(overlay);
            const auto* error = std::get_if<Error>(&parsed);
            if (error != nullptr && error->path != path) {
                std::cerr << "  got " << error->path << " " << error->message << '\n';
            }
            return error != nullptr && error->path == path;
        };
        const auto good = overlay_doc(R"({"blocks": ["graph", "fps", "frametime", "vram"],
            "columns": 2, "anchor": "bottomRight", "margin": 16, "scale": 1.5, "font": "Inter",
            "style": {"background": "#10203080", "border": {"color": "#00ffff", "width": 2},
                      "radius": 8, "glow": {"color": "#00ffffaa", "radius": 12}, "padding": 6,
                      "gap": 4, "text": "#ffffff", "label": "#a0a0a0", "graph": "#00000040",
                      "fps": "#00ff00", "frametime": "#0000ff", "good": "#00ff00",
                      "warn": "#ffff00", "bad": "#ff0000"}})");
        const auto* parsed = std::get_if<ParsedManifest>(&good);
        check(parsed != nullptr && parsed->warnings.empty() && parsed->manifest.overlay &&
                  !parsed->manifest.ui && !parsed->manifest.library,
              "an overlay-only package parses without warnings");
        if (parsed != nullptr) {
            const auto& base = parsed->manifest.overlay->base;
            check(base.blocks == std::vector{OverlayBlock::Graph, OverlayBlock::Fps,
                                             OverlayBlock::Frametime, OverlayBlock::Vram} &&
                      base.columns == 2 && base.anchor == OverlayAnchor::BottomRight &&
                      base.margin == 16 && base.scale == 1.5 && base.font == "Inter",
                  "overlay blocks keep their order and the layout fields their values");
            check(base.style.background == "#10203080" && base.style.border &&
                      base.style.border->color == "#00ffff" && base.style.border->width == 2 &&
                      base.style.glow && base.style.glow->radius == 12 && base.style.radius == 8 &&
                      base.style.padding == 6 && base.style.gap == 4 &&
                      base.style.colors.size() == OverlayColorRoles.size(),
                  "overlay style fields are read");
        }
        check(error_at(R"({"blocks": ["fps", "clock"]})", "$.overlay.blocks[1]"),
              "unknown overlay block is refused at its path");
        {
            const auto unknown = overlay_doc(R"({"blocks": ["clock"]})");
            const auto* error = std::get_if<Error>(&unknown);
            check(error && error->message.find("accepted: header, fps") != std::string::npos,
                  "unknown block message lists the accepted blocks");
        }
        check(error_at(R"({"blocks": ["fps", "fps"]})", "$.overlay.blocks[1]"), "repeated block refused");
        check(error_at(R"({"blocks": []})", "$.overlay.blocks"), "empty block list refused");
        check(error_at(R"({"anchor": "top"})", "$.overlay.blocks"), "overlay without blocks refused");
        check(error_at(R"({"blocks": ["fps"], "anchor": "middle"})", "$.overlay.anchor"),
              "unknown anchor refused");
        check(error_at(R"({"blocks": ["fps"], "layout": {}})", "$.overlay.layout"),
              "unknown overlay key refused");
        check(error_at(R"({"blocks": ["fps"], "style": {"shadow": 1}})", "$.overlay.style.shadow"),
              "unknown overlay style key refused");
        check(error_at(R"({"blocks": ["fps"], "style": {"text": "white"}})", "$.overlay.style.text"),
              "overlay color must be hexadecimal");
        check(error_at(R"({"blocks": ["fps"], "style": {"glow": {"color": "#ffffff"}}})",
                       "$.overlay.style.glow.radius"),
              "glow without radius refused");
        check(error_at(R"({"blocks": ["fps"], "scale": "big"})", "$.overlay.scale"),
              "overlay scale of the wrong type refused");
        {
            const auto clamped = overlay_doc(R"({"blocks": ["fps"], "scale": 5, "columns": 3,
                "margin": -4, "style": {"radius": 99, "border": {"color": "#ffffff", "width": 20},
                "glow": {"color": "#ffffff", "radius": 64}}})");
            const auto* doc = std::get_if<ParsedManifest>(&clamped);
            const auto warned = [&](std::string_view path, std::string_view used) {
                return doc != nullptr && std::ranges::any_of(doc->warnings, [&](const Warning& w) {
                           return w.json_path == path && w.used_value == used;
                       });
            };
            check(doc && doc->manifest.overlay->base.scale == 2.0 &&
                      doc->manifest.overlay->base.columns == 2 &&
                      doc->manifest.overlay->base.margin == 0 &&
                      doc->manifest.overlay->base.style.radius == 32 &&
                      doc->manifest.overlay->base.style.border->width == 8 &&
                      doc->manifest.overlay->base.style.glow->radius == 32,
                  "overlay numbers out of range take the nearest limit");
            check(doc && doc->warnings.size() == 6 && warned("$.overlay.scale", "2.000000") &&
                      warned("$.overlay.columns", "2") && warned("$.overlay.margin", "0") &&
                      warned("$.overlay.style.radius", "32") &&
                      warned("$.overlay.style.border.width", "8") &&
                      warned("$.overlay.style.glow.radius", "32"),
                  "each overlay clamp is a warning with its path and the value used");
        }
        const std::string layered = R"({"blocks": ["fps", "graph"], "style": {"text": "#ffffff"},
            "variants": {"tiny": {"blocks": ["fps"], "scale": 0.5}},
            "options": {
              "color": {"name": "Cor", "default": "cyan", "choices": {
                "cyan": {"name": "Ciano", "style": {"fps": "#00ffff"}},
                "pink": {"style": {"fps": "#ff00ff"}}}},
              "place": {"choices": {"top": {"anchor": "top"}, "low": {"anchor": "bottom"}}}}})";
        const auto layered_doc = overlay_doc(layered);
        const auto* layered_parsed = std::get_if<ParsedManifest>(&layered_doc);
        check(layered_parsed != nullptr && layered_parsed->manifest.overlay->options.size() == 2 &&
                  layered_parsed->manifest.overlay->options[0].name == "Cor" &&
                  layered_parsed->manifest.overlay->options[1].default_choice == "top",
              "overlay variants and option groups are read");
        if (layered_parsed != nullptr) {
            const auto& layer = *layered_parsed->manifest.overlay;
            const auto defaults = ResolveOverlay("ovl", layer, "", {});
            const auto* d = std::get_if<OverlaySettings>(&defaults);
            check(d && d->blocks.size() == 2 && d->style.colors.at("fps") == "#00ffff" &&
                      d->style.colors.at("text") == "#ffffff" && d->anchor == OverlayAnchor::Top,
                  "overlay resolves base and each group's default");
            const auto picked = ResolveOverlay("ovl", layer, "tiny", {{"color", "pink"}, {"place", "low"}});
            const auto* p = std::get_if<OverlaySettings>(&picked);
            check(p && p->blocks == std::vector{OverlayBlock::Fps} && p->scale == 0.5 &&
                      p->style.colors.at("fps") == "#ff00ff" && p->anchor == OverlayAnchor::Bottom,
                  "overlay resolves variant, then the picked options");
            const auto bad_variant = ResolveOverlay("ovl", layer, "huge", {});
            const auto* bv = std::get_if<OverlayResolveError>(&bad_variant);
            check(bv && bv->json_path == "$.overlay.variants.huge", "unknown overlay variant is an error");
            const auto bad_choice = ResolveOverlay("ovl", layer, "", {{"color", "gold"}});
            const auto* bc = std::get_if<OverlayResolveError>(&bad_choice);
            check(bc && bc->json_path == "$.overlay.options.color.choices.gold",
                  "unknown overlay option value is an error");
            const auto bad_group = ResolveOverlay("ovl", layer, "", {{"size", "big"}});
            check(std::holds_alternative<OverlayResolveError>(bad_group),
                  "unknown overlay option group is an error");
        }
        check(error_at(R"({"blocks": ["fps"], "options": {
                "a": {"choices": {"x": {"style": {"fps": "#ffffff"}}}},
                "b": {"choices": {"y": {"style": {"fps": "#000000"}}}}}})",
                       "$.overlay.options.b.choices.y.style.fps"),
              "two overlay groups may not change the same style key");
        check(error_at(R"({"blocks": ["fps"], "options": {"a": {"default": "z", "choices": {"x": {}}}}})",
                       "$.overlay.options.a.default"),
              "overlay option default must name a choice");
        check(error_at(R"({"blocks": ["fps"], "variants": {"v": {"variants": {}}}})",
                       "$.overlay.variants.v.variants"),
              "a variant cannot nest variants");
    }

    // 8.2 item 2: the overlay layer in the saved choice (v3), v2 read as the default overlay package,
    // both through the ini transforms; v1 stays refused.
    {
        const auto through_ini = [](std::string value) {
            for (const std::string_view from : {"\\", "//", "\"", "//"}) {
                const std::string_view to = from == "\\" || from == "//" ? "/" : "";
                for (auto at = value.find(from); at != std::string::npos;
                     at = value.find(from, at + to.size())) {
                    value.replace(at, from.size(), to);
                }
            }
            return value;
        };
        check(ThemeChoice{}.overlay_id == "overlay-padrao" && ThemeChoice{}.overlay_variant.empty(),
              "the default choice uses the default overlay package");
        ThemeChoice rich{"studio", "titles", "lounge", "carousel", {{"scheme", "light"}}, {{"art", "plain"}},
                         "neon", "minimo", {{"color", "pink"}, {"size", "small"}}};
        const auto text = FormatChoice(rich);
        check(text == "v3|ui=studio|uiv=titles|uio=scheme:light|lib=lounge|libv=carousel|libo=art:plain|"
                      "ovl=neon|ovlv=minimo|ovlo=color:pink+size:small",
              "v3 line carries the overlay package, variant and options");
        const auto stored = ParseChoice(through_ini(text));
        check(std::holds_alternative<ThemeChoice>(stored) && std::get<ThemeChoice>(stored) == rich,
              "v3 choice with an overlay survives the ini string transforms");
        const auto v2 = ParseChoice(through_ini("v2|ui=studio|uiv=titles|uio=scheme:light|lib=lounge|"
                                                "libv=carousel|libo=art:plain"));
        ThemeChoice want_v2 = rich;
        want_v2.overlay_id = "overlay-padrao";
        want_v2.overlay_variant.clear();
        want_v2.overlay_options.clear();
        check(std::holds_alternative<ThemeChoice>(v2) && std::get<ThemeChoice>(v2) == want_v2,
              "v2 choice reads with every field kept and the default overlay package");
        const auto resaved = ParseChoice(through_ini(FormatChoice(std::get<ThemeChoice>(v2))));
        check(FormatChoice(want_v2).starts_with("v3|") && std::holds_alternative<ThemeChoice>(resaved) &&
                  std::get<ThemeChoice>(resaved) == want_v2,
              "a v2 choice is saved again as v3 without loss");
        for (const char* bad : {"v3|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=|ovlv=|ovlo=",
                                "v3|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=Neon|ovlv=|ovlo=",
                                "v3|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=n|ovlv=A|ovlo=",
                                "v3|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=n|ovlv=|ovlo=c",
                                "v3|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=n|ovlv=",
                                "v2|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=n",
                                "v4|ui=a|uiv=|uio=|lib=a|libv=|libo=|ovl=n|ovlv=|ovlo=",
                                "v1|ui=a|uiv=|uio=|lib=a|libv=|libo="}) {
            check(std::holds_alternative<ChoiceError>(ParseChoice(bad)), bad);
        }
        // A change of the overlay alone leaves the window layers the same (no rebuild of the window).
        ThemeChoice other_overlay = rich;
        other_overlay.overlay_id = "vidro";
        ThemeChoice other_library = rich;
        other_library.library_options = {{"art", "rich"}};
        check(SameWindowLayers(rich, other_overlay) && !SameWindowLayers(rich, other_library),
              "only the interface and library fields decide whether the window is rebuilt");
        // The old-theme migration over a v2 line keeps working and writes v3.
        const auto migrated = MigrateAppearance("v2|ui=classic|uiv=|uio=|lib=classic|libv=|libo=", "qdarkstyle");
        ThemeChoice dark;
        dark.ui_options = {{"colors", "dark"}};
        check(migrated.choice_text == FormatChoice(dark) && migrated.choice_text.starts_with("v3|") &&
                  !migrated.warning,
              "old theme over a v2 Classic choice adds the colors and saves v3");
    }

    // 6b item 1: the gameSurface and overlay leaves (one each, UI layer only), `visibleWhen` on UI
    // nodes and patched like `visible`, and no stack that shares the game surface with anything.
    {
        const auto ui = [](const Json& layout) {
            return Json{{"formatVersion", 1}, {"id", "g"}, {"name", "G"}, {"ui", {{"layout", layout}}}};
        };
        const auto row = [](Json children) {
            return Json{{"type", "row"}, {"children", std::move(children)}};
        };
        const Json host = {{"type", "libraryHost"}, {"id", "lib"}, {"visibleWhen", "idle"}};
        const Json game = {{"type", "gameSurface"}, {"id", "game"}, {"grow", 3}, {"visibleWhen", "running"}};
        const Json meter = {{"type", "overlay"}, {"id", "meter"}};
        const auto parsed = ParseManifest(ui(row(Json::array({host, game, meter}))).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "6b: game surface and overlay parse");
        const auto& base = std::get<ParsedManifest>(parsed).manifest.ui->layout->base;
        check(base.children[1].kind == Kind::GameSurface && base.children[1].grow == 3 &&
                  base.children[2].kind == Kind::Overlay,
              "6b: the leaves keep their kind and size");
        check(base.visible_when == VisibleWhen::Always && base.children[0].visible_when == VisibleWhen::Idle &&
                  base.children[1].visible_when == VisibleWhen::Running &&
                  base.children[2].visible_when == VisibleWhen::Always,
              "6b: visibleWhen read, always by default");
        // Cardinality: a second leaf of either kind is an error at its own type.
        reject(ui(row(Json::array({host, game, {{"type", "gameSurface"}}}))), "$.ui.layout.children[2].type");
        reject(ui(row(Json::array({host, meter, row(Json::array({{{"type", "overlay"}}}))}))),
               "$.ui.layout.children[2].children[0].type");
        // UI layer only, and only the keys of a leaf.
        reject(Json{{"formatVersion", 1}, {"id", "g"}, {"name", "G"},
                    {"library", {{"layout", row(Json::array({{{"type", "collection"}, {"view", "grid"}},
                                                             {{"type", "gameSurface"}}}))}}}},
               "$.library.layout.children[1].type");
        reject(ui(row(Json::array({host, {{"type", "gameSurface"}, {"children", Json::array()}}}))),
               "$.ui.layout.children[1].children");
        reject(ui(row(Json::array({host, {{"type", "overlay"}, {"view", "grid"}}}))),
               "$.ui.layout.children[1].view");
        // visibleWhen: the closed values, and the UI layer only.
        reject(ui(row(Json::array({{{"type", "libraryHost"}, {"visibleWhen", "paused"}}}))),
               "$.ui.layout.children[0].visibleWhen");
        reject(ui(row(Json::array({{{"type", "libraryHost"}, {"visibleWhen", true}}}))),
               "$.ui.layout.children[0].visibleWhen");
        reject(Json{{"formatVersion", 1}, {"id", "g"}, {"name", "G"},
                    {"library", {{"layout", row(Json::array({{{"type", "collection"}, {"view", "grid"},
                                                              {"visibleWhen", "idle"}}}))}}}},
               "$.library.layout.children[0].visibleWhen");
        // A stack with the game and anything else: refused, also when the game is deeper in a child.
        const Json bar = {{"type", "hints"}};
        reject(ui(row(Json::array({host, {{"type", "stack"}, {"children", Json::array({game, bar})}}}))),
               "$.ui.layout.children[1].children[0]");
        reject(ui(row(Json::array({host, {{"type", "stack"}, {"children",
                                         Json::array({bar, row(Json::array({meter, game}))})}}}))),
               "$.ui.layout.children[1].children[1]");
        check(std::holds_alternative<ParsedManifest>(
                  ParseManifest(ui(row(Json::array({host, {{"type", "stack"}, {"children", Json::array({game})}},
                                                    {{"type", "stack"}, {"children", Json::array({meter, bar})}}})))
                                    .dump())),
              "6b: a stack with the game alone, and a stack of Qt leaves, are fine");
        // Patched like `visible`: by a variant, an option and a breakpoint.
        auto patched = ui(row(Json::array({host, game, meter})));
        const auto set_when = [](const char* id, const char* when) {
            return Json::array({{{"target", id}, {"set", {{"visibleWhen", when}}}}});
        };
        patched["ui"]["variants"] = {{"always-game", set_when("game", "always")}};
        patched["ui"]["options"] = {{"meter", {{"default", "shown"}, {"choices", {
            {"shown", Json::object()}, {"idle", {{"patches", set_when("meter", "idle")}}}}}}}};
        patched["ui"]["breakpoints"] = Json::array({{{"maxWidth", 600}, {"patches", set_when("lib", "always")}}});
        const auto parsed_patch = ParseManifest(patched.dump());
        check(std::holds_alternative<ParsedManifest>(parsed_patch), "6b: visibleWhen patches parse");
        const auto& layer = *std::get<ParsedManifest>(parsed_patch).manifest.ui;
        const auto when = [&](std::string_view variant, const std::map<std::string, std::string>& options,
                              int width, std::size_t child) {
            const auto resolved = ResolveLayout(layer, variant, options, width, 600);
            return resolved.node == nullptr ? std::optional<VisibleWhen>{}
                                            : std::optional{resolved.node->children[child].visible_when};
        };
        check(when("", {}, 900, 1) == VisibleWhen::Running && when("always-game", {}, 900, 1) == VisibleWhen::Always,
              "6b: a variant patches visibleWhen");
        check(when("", {}, 900, 2) == VisibleWhen::Always && when("", {{"meter", "idle"}}, 900, 2) == VisibleWhen::Idle,
              "6b: an option patches visibleWhen");
        check(when("", {}, 900, 0) == VisibleWhen::Idle && when("", {}, 500, 0) == VisibleWhen::Always,
              "6b: a breakpoint patches visibleWhen");
        auto bad_patch = ui(row(Json::array({host, game})));
        bad_patch["ui"]["variants"] = {{"v", set_when("game", "sometimes")}};
        const auto parsed_bad = ParseManifest(bad_patch.dump());
        check(std::holds_alternative<Error>(parsed_bad) &&
                  std::get<Error>(parsed_bad).path.ends_with(".visibleWhen"),
              "6b: a patch with an unknown visibleWhen is refused at the field");
        // The game surface must stay shown while the game runs: itself and every ancestor, in the base
        // layout and in every variant, option and breakpoint the reader resolves.
        const auto hidden = [&](const Json& input, std::string_view path_end, const char* label) {
            const auto result = ParseManifest(input.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path.ends_with(path_end) &&
                      std::get<Error>(result).message.find("game surface would be hidden") != std::string::npos,
                  label);
        };
        const auto wrapped = [&](Json inner) {
            return row(Json::array({host, {{"type", "column"}, {"id", "outer"},
                                           {"children", Json::array({{{"type", "row"}, {"id", "inner"},
                                                                      {"children", Json::array({inner})}}})}}}));
        };
        const auto set_node = [](const char* id, const Json& set) {
            return Json::array({{{"target", id}, {"set", set}}});
        };
        hidden(ui(wrapped({{"type", "gameSurface"}, {"visible", false}})),
               ".children[1].children[0].children[0].visible", "6b: visible false on the game surface is refused");
        hidden(ui(wrapped({{"type", "gameSurface"}, {"visibleWhen", "idle"}})),
               ".children[1].children[0].children[0].visibleWhen", "6b: idle on the game surface is refused");
        auto idle_ancestor = wrapped({{"type", "gameSurface"}});
        idle_ancestor["children"][1]["visibleWhen"] = "idle";
        hidden(ui(idle_ancestor), "$.ui.layout.children[1].visibleWhen", "6b: idle on an ancestor is refused");
        auto idle_root = wrapped({{"type", "gameSurface"}});
        idle_root["visibleWhen"] = "idle";
        hidden(ui(idle_root), "$.ui.layout.visibleWhen", "6b: idle on the layout root is refused");
        auto invisible_parent = wrapped({{"type", "gameSurface"}});
        invisible_parent["children"][1]["children"][0]["visible"] = false;
        hidden(ui(invisible_parent), "$.ui.layout.children[1].children[0].visible",
               "6b: visible false on the direct parent is refused");
        auto running_ok = wrapped({{"type", "gameSurface"}, {"visibleWhen", "running"}});
        running_ok["children"][1]["visibleWhen"] = "running";
        running_ok["children"][1]["children"][0]["visibleWhen"] = "always";
        check(std::holds_alternative<ParsedManifest>(ParseManifest(ui(running_ok).dump())),
              "6b: running and always on the game surface path are accepted");
        // An idle or hidden sibling of the game's branch is fine: only the game's own path matters.
        check(std::holds_alternative<ParsedManifest>(ParseManifest(
                  ui(row(Json::array({{{"type", "column"}, {"visibleWhen", "idle"},
                                       {"children", Json::array({host})}},
                                      {{"type", "column"}, {"children", Json::array({{{"type", "gameSurface"}}})}}})))
                      .dump())),
              "6b: an idle sibling branch does not touch the game surface");
        // Patches reach the same check: a variant, an option and a breakpoint hiding an ancestor.
        const auto base_wrapped = ui(wrapped({{"type", "gameSurface"}, {"id", "game"}}));
        for (const char* layer : {"variants", "options", "breakpoints"}) {
            auto patched_ui = base_wrapped;
            const auto patches = set_node("outer", {{"visibleWhen", "idle"}});
            if (std::string_view(layer) == "variants") {
                patched_ui["ui"]["variants"] = {{"focus", patches}};
            } else if (std::string_view(layer) == "options") {
                patched_ui["ui"]["options"] = {{"mode", {{"default", "a"}, {"choices", {
                    {"a", Json::object()}, {"b", {{"patches", patches}}}}}}}};
            } else {
                patched_ui["ui"]["breakpoints"] = Json::array({{{"maxWidth", 600}, {"patches", patches}}});
            }
            const auto result = ParseManifest(patched_ui.dump());
            check(std::holds_alternative<Error>(result) &&
                      std::get<Error>(result).message.find("game surface would be hidden") != std::string::npos,
                  (std::string("6b: a ") + layer + " patch hiding a game surface ancestor is refused").c_str());
        }
        auto hide_game = base_wrapped;
        hide_game["ui"]["variants"] = {{"hide", set_node("game", {{"visible", false}})}};
        hidden(hide_game, ".visible", "6b: a patch with visible false on the game surface is refused");
        // The fixture the Windows round uses (windows-pending.md): no error, no warning, every width.
        std::ifstream file("tools/theme-manifest-harness/fixtures/painel-jogo.json");
        const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto fixture = ParseManifest(bytes);
        check(std::holds_alternative<ParsedManifest>(fixture) &&
                  std::get<ParsedManifest>(fixture).warnings.empty(),
              "6b: painel-jogo fixture parses without warnings");
        for (const int width : {700, 1600}) {
            const auto resolved = ResolveLayout(*std::get<ParsedManifest>(fixture).manifest.ui, "", {}, width, 800);
            check(resolved.node != nullptr && !resolved.error &&
                      resolved.node->children[0].visible_when ==
                          (width < 900 ? VisibleWhen::Idle : VisibleWhen::Always),
                  "6b: painel-jogo folds the rail away while running in a narrow window");
        }
    }

    {
        // 8.4 item 1: the emulation commands are part of the format; a near miss is not.
        const auto actions = [](const std::string& id) {
            return Json{{"formatVersion", 1}, {"id", "cmds"}, {"name", "Cmds"},
                        {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({
                            {{"type", "actions"}, {"items", Json::array({id})}},
                            {{"type", "libraryHost"}}})}}}}}}.dump();
        };
        for (const char* id : {"fullscreen", "restart", "stop", "pause-toggle", "speed-toggle",
                               "screenshot", "mute-toggle"}) {
            check(std::holds_alternative<ParsedManifest>(ParseManifest(actions(id))),
                  (std::string("8.4: command ") + id + " is accepted").c_str());
        }
        const auto refused = ParseManifest(actions("pause"));
        check(std::holds_alternative<Error>(refused) &&
                  std::get<Error>(refused).path == "$.ui.layout.children[0].items[0]",
              "8.4: an unknown emulation command is refused at its item");
    }

    {
        // 8.4 item 2: the `panel` node, `panel-toggle:<id>` and the player's saved panel states.
        const auto ui_with = [](const Json& children) {
            return Json{{"formatVersion", 1}, {"id", "pan"}, {"name", "Pan"},
                        {"ui", {{"layout", {{"type", "column"}, {"children", children}}}}}};
        };
        const Json perf = {{"type", "panel"}, {"id", "perf"}, {"title", "PERF"}, {"collapsible", true},
                           {"closable", true}, {"maxSize", {0, 120}},
                           {"frame", {{"image", "package:frame.png"}, {"slice", {4, 5, 6, 7}}}},
                           {"titleBar", {{"background", "#102030"}, {"text", "#ffffffcc"}, {"height", 20}}},
                           {"children", Json::array({{{"type", "hints"}}})}};
        const auto parsed = ParseManifest(ui_with(Json::array({
            perf, {{"type", "actions"}, {"items", Json::array({"panel-toggle:perf"})}},
            {{"type", "libraryHost"}}})).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.4: a panel and its toggle parse");
        const auto& layer = *std::get<ParsedManifest>(parsed).manifest.ui;
        const auto& node = layer.layout->base.children[0];
        check(node.kind == Kind::Panel && node.id == "perf" && node.title == "PERF" && node.collapsible &&
                  node.closable && node.frame && node.frame->image == "frame.png" &&
                  node.frame->slice == std::array<int, 4>{4, 5, 6, 7} &&
                  node.title_bar.background == "#102030" && node.title_bar.text == "#ffffffcc" &&
                  node.title_bar.height == 20 && node.max_size[1] == 120 && node.children.size() == 1,
              "8.4: the panel keeps its title, buttons, frame, title bar and children");
        check(std::ranges::any_of(layer.package_sources,
                                  [](const PackageSource& source) {
                                      return source.resource == "frame.png" &&
                                             source.json_path == "$.ui.layout.children[0].frame.image";
                                  }),
              "8.4: the panel frame is a package file validated like the image sources");
        const auto refused = [&](const Json& doc, std::string_view path, std::string_view label) {
            const auto result = ParseManifest(doc.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path,
                  std::string(label).c_str());
        };
        auto no_id = perf;
        no_id.erase("id");
        refused(ui_with(Json::array({no_id, {{"type", "libraryHost"}}})), "$.ui.layout.children[0].id",
                "8.4: a panel without an id is refused");
        auto bad_bar = perf;
        bad_bar["titleBar"]["shadow"] = 1;
        refused(ui_with(Json::array({bad_bar, {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].titleBar.shadow", "8.4: an unknown title bar key is refused");
        refused(ui_with(Json::array({perf, {{"type", "actions"}, {"items", Json::array({"panel-toggle:nope"})}},
                                     {{"type", "libraryHost"}}})),
                "$.ui.layout.children[1].items[0]", "8.4: panel-toggle naming no panel is refused");
        for (const char* item : {"panel-toggle:", "panel-toggle:Perf", "panel-toggle"}) {
            refused(ui_with(Json::array({perf, {{"type", "actions"}, {"items", Json::array({item})}},
                                         {{"type", "libraryHost"}}})),
                    "$.ui.layout.children[1].items[0]", "8.4: a malformed panel-toggle is refused");
        }
        auto closable_game = perf;
        closable_game["children"] = Json::array({{{"type", "gameSurface"}}});
        refused(ui_with(Json::array({closable_game, {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].children",
                "8.4: a closable panel cannot hold the game surface");
        auto closable_library = perf;
        closable_library["children"] = Json::array({{{"type", "libraryHost"}}});
        refused(ui_with(Json::array({closable_library})), "$.ui.layout.children[0].children",
                "8.4: a closable panel cannot hold the library host");
        const Json fixed_screen = {{"type", "panel"}, {"id", "screen"}, {"title", "SCREEN"},
                                   {"children", Json::array({{{"type", "gameSurface"}}, {{"type", "libraryHost"}}})}};
        check(std::holds_alternative<ParsedManifest>(ParseManifest(ui_with(Json::array({fixed_screen})).dump())),
              "8.4: a panel without buttons holds the game and the library");
        const Json library_panel = {{"formatVersion", 1}, {"id", "lp"}, {"name", "Lp"},
                                    {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                        perf, {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_panel, "$.library.layout.children[0].type", "8.4: a panel in the library layer is refused");
        const Json library_toggle = {{"formatVersion", 1}, {"id", "lt"}, {"name", "Lt"},
                                     {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                         {{"type", "actions"}, {"items", Json::array({"panel-toggle:perf"})}},
                                         {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_toggle, "$.library.layout.children[0].items[0]",
                "8.4: panel-toggle in the library layer is refused");

        check(NextPanelState(PanelState::Open, PanelEvent::Toggle) == PanelState::Collapsed &&
                  NextPanelState(PanelState::Collapsed, PanelEvent::Toggle) == PanelState::Open &&
                  NextPanelState(PanelState::Closed, PanelEvent::Toggle) == PanelState::Open &&
                  NextPanelState(PanelState::Collapsed, PanelEvent::Close) == PanelState::Closed &&
                  NextPanelState(PanelState::Closed, PanelEvent::Show) == PanelState::Open,
              "8.4: toggle collapses and opens, close and show set the state");
        std::vector<std::string> problems;
        const auto states = ParsePanelStates("emuamp=perf:collapsed+controls:closed|other=side:closed", problems);
        check(problems.empty() && states.size() == 2 &&
                  LookupPanelState(states, "emuamp", "perf") == PanelState::Collapsed &&
                  LookupPanelState(states, "emuamp", "controls") == PanelState::Closed &&
                  LookupPanelState(states, "emuamp", "screen") == PanelState::Open &&
                  LookupPanelState(states, "none", "perf") == PanelState::Open,
              "8.4: saved panel states are read per package and panel");
        check(FormatPanelStates(states) == "emuamp=controls:closed+perf:collapsed|other=side:closed",
              "8.4: saved panel states are written back in one line");
        problems.clear();
        const auto partial = ParsePanelStates(
            "ok=a:closed|Bad=a:closed|x=a:open|y=a:hidden|z=a:closed+a:collapsed|ok=b:closed|w=", problems);
        check(partial.size() == 1 && partial.contains("ok") && problems.size() == 6,
              "8.4: unreadable panel state entries are dropped one message each");
        auto stored = states;
        StorePanelState(stored, "other", "side", PanelState::Open);
        StorePanelState(stored, "new", "top", PanelState::Closed);
        check(FormatPanelStates(stored) == "emuamp=controls:closed+perf:collapsed|new=top:closed",
              "8.4: an opened panel is erased, with its package when it was the last");
    }

    {
        // 8.4 item 4: the host samplers are arithmetic over readings; the reader takes one from the system.
        HostReading first{.process_bytes = {}, .free_bytes = {}, .total_bytes = {}, .cpu_ns = 1'000'000'000ULL,
                          .wall_ns = 0, .logical_cpus = 4};
        HostReading second = first;
        second.cpu_ns = 3'000'000'000ULL;
        second.wall_ns = 1'000'000'000ULL;
        const auto half = CpuPercent(first, second);
        check(half && std::abs(*half - 50.0) < 1e-9, "8.4: two CPU seconds in one wall second on 4 CPUs is 50%");
        auto busy = second;
        busy.cpu_ns = 9'000'000'000ULL;
        check(CpuPercent(first, busy) == 100.0, "8.4: the CPU share is clamped to 100%");
        auto still = second;
        still.wall_ns = 0;
        auto back = second;
        back.cpu_ns = 0;
        auto blind = second;
        blind.cpu_ns.reset();
        auto nocpus = second;
        nocpus.logical_cpus = 0;
        check(!CpuPercent(first, still) && !CpuPercent(first, back) && !CpuPercent(first, blind) &&
                  !CpuPercent(first, nocpus),
              "8.4: no CPU share without time, with a clock going back or without the CPU count");
        second.process_bytes = 123;
        second.free_bytes = 4;
        second.total_bytes = 8;
        const auto initial = ComputeHostMetrics(std::nullopt, second);
        const auto later = ComputeHostMetrics(first, second);
        check(!initial.cpu_percent && initial.process_bytes == 123u && initial.free_bytes == 4u &&
                  initial.total_bytes == 8u && later.cpu_percent && std::abs(*later.cpu_percent - 50.0) < 1e-9,
              "8.4: the first reading has memory but no CPU share yet");
        check(ParseStatmResident("1000 250 30 4 0 300 0\n", 4096) == 250u * 4096u &&
                  ParseStatmResident("1000 250", 4096) == 250u * 4096u && !ParseStatmResident("1000", 4096) &&
                  !ParseStatmResident("1000 x 3", 4096) && !ParseStatmResident("1000 25x 3", 4096) &&
                  !ParseStatmResident("1000 250 3", 0),
              "8.4: /proc/self/statm gives the resident pages, anything else gives nothing");
#ifdef __linux__
        HostSampler sampler;
        const auto once = sampler.Sample();
        volatile double sink = 0;
        for (int i = 0; i < 20'000'000; ++i) {
            sink = sink + 1.0;
        }
        const auto twice = sampler.Sample();
        check(once.process_bytes && *once.process_bytes > 0 && once.free_bytes && once.total_bytes &&
                  *once.free_bytes <= *once.total_bytes && !once.cpu_percent && twice.cpu_percent &&
                  *twice.cpu_percent >= 0.0 && *twice.cpu_percent <= 100.0,
              "8.4: the Linux reader gives memory, and a CPU share from the second sample");
#endif
        // The overlay's new blocks are names of the format and of the player's hidden list.
        for (const char* name : {"ram", "ramFree", "cpu", "vramFree"}) {
            const Json doc{{"formatVersion", 1}, {"id", "ov"}, {"name", "Ov"}, {"overlay", {{"blocks", {name}}}}};
            check(std::holds_alternative<ParsedManifest>(ParseManifest(doc.dump())),
                  (std::string("8.4: overlay block ") + name + " is accepted").c_str());
        }
        std::vector<std::string> problems;
        const auto hidden = ParseOverlayHiddenBlocks("o=ram+ramFree+cpu+vramFree", problems);
        check(problems.empty() && hidden.at("o").size() == 4 &&
                  FormatOverlayHiddenBlocks(hidden) == "o=ram+ramFree+cpu+vramFree",
              "8.4: the new blocks can be hidden by the player");
    }
    {
        // 8.4 items 3, 5 and 6: the status vocabulary and the rules of its indicators.
        for (const auto& [field, name] : StatusFieldNames) {
            check(StatusFieldFromName(name) == field && StatusFieldName(field) == name, "8.4: status field names");
        }
        check(!StatusFieldFromName("gpu"), "8.4: an unknown status field has no value");
        check(ClassifyShaderState(1, 5, true) == ShaderState::Stall &&
                  ClassifyShaderState(0, 5, true) == ShaderState::Compiling &&
                  ClassifyShaderState(0, 0, true) == ShaderState::Cache &&
                  ClassifyShaderState(0, 0, false) == ShaderState::Idle,
              "8.4: stall over compiling over cache over idle");
        constexpr std::uint64_t s = 1'000'000'000ULL;
        check(InCacheWindow(true, std::nullopt, 0) && !InCacheWindow(false, std::nullopt, 10 * s) &&
                  InCacheWindow(false, 10 * s, 14 * s) && !InCacheWindow(false, 10 * s, 15 * s) &&
                  !InCacheWindow(false, 10 * s, 9 * s),
              "8.4: the cache light holds while loading and 5 s after the load");
        check(ExpandCount("CACHE {n}", 42) == "CACHE 42" && ExpandCount("{n}/{n}", 3) == "3/3" &&
                  ExpandCount("IDLE", 7) == "IDLE" && ExpandCount("{n", 7) == "{n",
              "8.4: {n} in a state text is the count");
        using K = BatteryIndicator::Kind;
        check(MakeBatteryIndicator(true, BatteryLevel::Full) == BatteryIndicator{K::Keyboard, 0, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::None) == BatteryIndicator{K::Unknown, 0, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Empty) == BatteryIndicator{K::Bars, 0, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Critical) == BatteryIndicator{K::Bars, 1, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Low) == BatteryIndicator{K::Bars, 2, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Medium) == BatteryIndicator{K::Bars, 3, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Full) == BatteryIndicator{K::Bars, 4, false} &&
                  MakeBatteryIndicator(false, BatteryLevel::Charging) == BatteryIndicator{K::Bars, 4, true},
              "8.4: the keyboard, an unreported level and the bars per level");


        // The `status` node.
        const auto ui_with = [](const Json& node) {
            return Json{{"formatVersion", 1}, {"id", "st"}, {"name", "St"},
                        {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({node, {{"type", "libraryHost"}}})}}}}}};
        };
        const Json light = {{"type", "status"}, {"field", "shaderState"}, {"label", "SHD"},
                            {"states", {{"stall", {{"text", "STALL"}, {"color", "#ff0000"}}},
                                        {"cache", {{"text", "CACHE {n}"}}}, {"idle", {{"color", "#20202080"}}}}}};
        const auto parsed = ParseManifest(ui_with(light).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.4: a status light parses");
        const auto& node = std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0];
        check(node.kind == Kind::Status && node.field == "shaderState" && node.label == "SHD" &&
                  node.state_text[0] == "STALL" && node.state_color[0] == "#ff0000" && !node.state_text[1] &&
                  node.state_text[2] == "CACHE {n}" && node.state_color[3] == "#20202080" && !node.state_text[3],
              "8.4: the status node keeps its label and the text and color per state");
        for (const auto& [unused, name] : StatusFieldNames) {
            (void)unused;
            check(std::holds_alternative<ParsedManifest>(
                      ParseManifest(ui_with(Json{{"type", "status"}, {"field", std::string(name)}}).dump())),
                  "8.4: every status field is accepted");
        }
        const auto refused = [&](const Json& doc, std::string_view path, std::string_view label) {
            const auto result = ParseManifest(doc.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path,
                  std::string(label).c_str());
        };
        const auto unknown = ParseManifest(ui_with(Json{{"type", "status"}, {"field", "gpu"}}).dump());
        check(std::holds_alternative<Error>(unknown) &&
                  std::get<Error>(unknown).path == "$.ui.layout.children[0].field" &&
                  std::get<Error>(unknown).message.find("shaderState") != std::string::npos,
              "8.4: an unknown status field is refused, naming the accepted ones");
        refused(ui_with(Json{{"type", "status"}, {"field", "fps"}, {"states", {{"idle", {{"text", "x"}}}}}}),
                "$.ui.layout.children[0].states", "8.4: states need the shaderState field");
        refused(ui_with(Json{{"type", "status"}, {"field", "shaderState"}, {"states", {{"busy", Json::object()}}}}),
                "$.ui.layout.children[0].states.busy", "8.4: an unknown shader state is refused");
        refused(ui_with(Json{{"type", "status"}, {"field", "shaderState"}, {"states", {{"idle", {{"color", "red"}}}}}}),
                "$.ui.layout.children[0].states.idle.color", "8.4: a state color must be hexadecimal");
        refused(ui_with(Json{{"type", "status"}}), "$.ui.layout.children[0].field", "8.4: a status node needs a field");
        refused(ui_with(Json{{"type", "status"}, {"field", "fps"}, {"label", std::string(65, 'x')}}),
                "$.ui.layout.children[0].label", "8.4: a status label is at most 64 bytes");
        const Json library_status = {{"formatVersion", 1}, {"id", "ls"}, {"name", "Ls"},
                                     {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                         {{"type", "status"}, {"field", "fps"}},
                                         {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_status, "$.library.layout.children[0].type", "8.4: a status leaf in the library layer is refused");
    }

    {
        // The fixture of the Windows round of 8.4 (windows-pending.md): no error, no warning.
        std::ifstream file("tools/theme-manifest-harness/fixtures/pecas-emuamp.json");
        const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto fixture = ParseManifest(bytes);
        check(std::holds_alternative<ParsedManifest>(fixture) && std::get<ParsedManifest>(fixture).warnings.empty(),
              "8.4: pecas-emuamp fixture parses without warnings");
    }

    {
        // 8.6 items 1 to 4: the look of status, actions and the panel title; the title bar art; the
        // light's image per state; nativeStatusBar.
        const auto ui_row = [](const Json& node) {
            return Json{{"formatVersion", 1}, {"id", "sk"}, {"name", "Sk"},
                        {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({node, {{"type", "libraryHost"}}})}}}}}};
        };
        const Json frame = {{"image", "package:art/button.png"}, {"slice", {4, 4, 4, 4}}};
        const Json buttons = {{"type", "actions"}, {"items", {"settings"}},
                              {"look", {{"font", "fonts/VT323-Regular.ttf"}, {"size", 11}, {"color", "#58ff74"},
                                        {"background", "#000000"}, {"frame", frame},
                                        {"pressedFrame", {{"image", "package:art/button-pressed.png"}, {"slice", {4, 4, 4, 4}}}},
                                        {"padding", 3}}}};
        auto parsed = ParseManifest(ui_row(buttons).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.6: an actions look parses");
        if (const auto* ok = std::get_if<ParsedManifest>(&parsed)) {
            const auto& look = ok->manifest.ui->layout->base.children[0].look;
            check(look && look->font == "fonts/VT323-Regular.ttf" && look->size == 11 && look->color == "#58ff74" &&
                      look->background == "#000000" && look->frame && look->frame->image == "art/button.png" &&
                      look->pressed_frame && look->pressed_frame->image == "art/button-pressed.png" &&
                      look->padding == 3 && !look->align,
                  "8.6: the look keeps every field");
            const auto& sources = ok->manifest.ui->package_sources;
            const auto has = [&](std::string_view path, std::string_view rel, bool font) {
                return std::ranges::any_of(sources, [&](const PackageSource& source) {
                    return source.json_path == path && source.resource == rel && source.font == font;
                });
            };
            check(has("$.ui.layout.children[0].look.font", "fonts/VT323-Regular.ttf", true) &&
                      has("$.ui.layout.children[0].look.frame.image", "art/button.png", false) &&
                      has("$.ui.layout.children[0].look.pressedFrame.image", "art/button-pressed.png", false),
                  "8.6: the look's font and frames are listed for the loader");
        }
        const auto clamped = ParseManifest(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"size", 99}}}}).dump());
        check(std::holds_alternative<ParsedManifest>(clamped) &&
                  std::get<ParsedManifest>(clamped).manifest.ui->layout->base.children[0].look->size == 48 &&
                  !std::get<ParsedManifest>(clamped).warnings.empty() &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path == "$.ui.layout.children[0].look.size",
              "8.6: a look size above 48 is clamped with a warning");
        const auto refused = [&](const Json& doc, std::string_view path, const char* label) {
            const auto result = ParseManifest(doc.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path, label);
        };
        refused(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"pressedFrame", frame}}}}),
                "$.ui.layout.children[0].look.pressedFrame", "8.6: pressedFrame is for actions only");
        refused(ui_row({{"type", "actions"}, {"items", {"settings"}}, {"look", {{"align", "left"}}}}),
                "$.ui.layout.children[0].look.align", "8.6: buttons center their text, align is refused");
        refused(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"align", "justify"}}}}),
                "$.ui.layout.children[0].look.align", "8.6: an unknown alignment is refused");
        refused(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"color", "green"}}}}),
                "$.ui.layout.children[0].look.color", "8.6: a look color must be hexadecimal");
        refused(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"shadow", true}}}}),
                "$.ui.layout.children[0].look.shadow", "8.6: an unknown look key is refused");
        refused(ui_row({{"type", "status"}, {"field", "fps"}, {"look", {{"font", ""}}}}),
                "$.ui.layout.children[0].look.font", "8.6: an empty look font is refused");
        const Json library_look = {{"formatVersion", 1}, {"id", "ll"}, {"name", "Ll"},
                                   {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                       {{"type", "actions"}, {"items", {"play"}}, {"look", {{"size", 10}}}},
                                       {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_look, "$.library.layout.children[0].look", "8.6: a look in the library layer is refused");

        // The panel's title bar: frame, glyphs and the title's look.
        const Json panel = {{"type", "panel"}, {"id", "top"}, {"title", "EMUAMP"}, {"collapsible", true}, {"closable", true},
                            {"titleBar", {{"background", "#2a2c33"}, {"frame", {{"image", "package:art/title-bar.png"}, {"slice", {3, 6, 3, 6}}}},
                                          {"glyphs", {{"collapse", "package:art/glyph-minimize.png"}, {"close", "package:art/glyph-close.png"}}},
                                          {"look", {{"font", "VT323"}, {"align", "center"}}}}},
                            {"children", {{{"type", "status"}, {"field", "clock"}}}}};
        parsed = ParseManifest(ui_row(panel).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.6: a title bar with art parses");
        if (const auto* ok = std::get_if<ParsedManifest>(&parsed)) {
            const auto& bar = ok->manifest.ui->layout->base.children[0].title_bar;
            check(bar.frame && bar.frame->image == "art/title-bar.png" && bar.frame->slice[1] == 6 &&
                      bar.collapse_glyph == "art/glyph-minimize.png" && bar.close_glyph == "art/glyph-close.png" &&
                      bar.look && bar.look->font == "VT323" && bar.look->align == TextAlign::Center &&
                      bar.background == "#2a2c33",
                  "8.6: the title bar keeps its frame, glyphs and look");
            const auto& sources = ok->manifest.ui->package_sources;
            check(std::ranges::any_of(sources, [](const PackageSource& source) {
                      return source.json_path == "$.ui.layout.children[0].titleBar.glyphs.close" && !source.font;
                  }) && std::ranges::any_of(sources, [](const PackageSource& source) {
                      return source.json_path == "$.ui.layout.children[0].titleBar.look.font" && source.font;
                  }),
                  "8.6: the glyphs and the title font are listed for the loader");
        }
        auto bad_glyph = panel;
        bad_glyph["titleBar"]["glyphs"] = {{"minimize", "package:art/glyph-minimize.png"}};
        refused(ui_row(bad_glyph), "$.ui.layout.children[0].titleBar.glyphs.minimize", "8.6: an unknown glyph is refused");
        bad_glyph["titleBar"]["glyphs"] = {{"close", "art/glyph-close.png"}};
        refused(ui_row(bad_glyph), "$.ui.layout.children[0].titleBar.glyphs.close", "8.6: a glyph is a package: path");
        auto bad_bar_look = panel;
        bad_bar_look["titleBar"]["look"] = {{"pressedFrame", frame}};
        refused(ui_row(bad_bar_look), "$.ui.layout.children[0].titleBar.look.pressedFrame",
                "8.6: the title look has no pressedFrame");

        // The light's image per state.
        const Json light = {{"type", "status"}, {"field", "shaderState"},
                            {"states", {{"compiling", {{"image", "package:art/led-orange.png"}, {"text", "COMPILING {n}"}}},
                                        {"idle", {{"image", "package:art/led-off.png"}}}}}};
        parsed = ParseManifest(ui_row(light).dump());
        check(std::holds_alternative<ParsedManifest>(parsed) &&
                  std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0].state_image[1] == "art/led-orange.png" &&
                  std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0].state_image[3] == "art/led-off.png" &&
                  std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0].state_image[0].empty(),
              "8.6: a state image is kept per state");
        check(std::holds_alternative<ParsedManifest>(parsed) &&
                  std::ranges::any_of(std::get<ParsedManifest>(parsed).manifest.ui->package_sources,
                                      [](const PackageSource& source) {
                                          return source.json_path == "$.ui.layout.children[0].states.compiling.image" &&
                                                 source.resource == "art/led-orange.png" && !source.font;
                                      }),
              "8.6: a state image is listed for the loader");
        refused(ui_row({{"type", "status"}, {"field", "shaderState"}, {"states", {{"stall", {{"image", "led.png"}}}}}}),
                "$.ui.layout.children[0].states.stall.image", "8.6: a state image is a package: path");

        // 8.9 item 1: an actions item is a command or {"command", "label"}; the label is up to 24 bytes.
        parsed = ParseManifest(ui_row({{"type", "actions"},
                                       {"items", Json::array({"open-file", {{"command", "settings"}, {"label", "SETTINGS"}}})}}).dump());
        check(std::holds_alternative<ParsedManifest>(parsed) &&
                  std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0].items ==
                      std::vector<std::string>{"open-file", "settings"} &&
                  std::get<ParsedManifest>(parsed).manifest.ui->layout->base.children[0].item_labels ==
                      std::vector<std::string>{"", "SETTINGS"},
              "8.9: an item with a label keeps its command and label, a string item has none");
        check(std::holds_alternative<ParsedManifest>(ParseManifest(
                  ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "stop"}, {"label", std::string(24, 'x')}}})}}).dump())),
              "8.9: a label of 24 bytes is accepted");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "stop"}, {"label", std::string(25, 'x')}}})}}),
                "$.ui.layout.children[0].items[0].label", "8.9: a label above 24 bytes is refused");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "stop"}, {"label", ""}}})}}),
                "$.ui.layout.children[0].items[0].label", "8.9: an empty label is refused");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "stop"}}})}}),
                "$.ui.layout.children[0].items[0].label", "8.9: an object item needs a label");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"label", "X"}}})}}),
                "$.ui.layout.children[0].items[0].command", "8.9: an object item needs a command");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "pause"}, {"label", "X"}}})}}),
                "$.ui.layout.children[0].items[0]", "8.9: the command of an object item is checked");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({{{"command", "stop"}, {"label", "X"}, {"icon", "y"}}})}}),
                "$.ui.layout.children[0].items[0].icon", "8.9: an unknown item key is refused");
        refused(ui_row({{"type", "actions"}, {"items", Json::array({3})}}),
                "$.ui.layout.children[0].items[0]", "8.9: an item is a string or an object");

        // nativeStatusBar.
        auto native = ui_row({{"type", "status"}, {"field", "fps"}});
        check(std::get<ParsedManifest>(ParseManifest(native.dump())).manifest.ui->native_status_bar,
              "8.6: the window's status bar stays by default");
        native["ui"]["nativeStatusBar"] = false;
        parsed = ParseManifest(native.dump());
        check(std::holds_alternative<ParsedManifest>(parsed) &&
                  !std::get<ParsedManifest>(parsed).manifest.ui->native_status_bar,
              "8.6: nativeStatusBar false is kept");
        native["ui"]["nativeStatusBar"] = "no";
        refused(native, "$.ui.nativeStatusBar", "8.6: nativeStatusBar is a boolean");
        Json library_native = {{"formatVersion", 1}, {"id", "ln"}, {"name", "Ln"},
                               {"library", {{"nativeStatusBar", false},
                                            {"layout", {{"type", "collection"}, {"view", "grid"}}}}}};
        refused(library_native, "$.library.nativeStatusBar", "8.6: nativeStatusBar is for the UI layer");
    }

    {
        // 8.6 items 1 and 6: the looks' files go through the loader; font files load from a folder and,
        // checked by their signature, from a built-in package.
        const auto dir = tmp.path / "skin";
        const std::string ttf = std::string("\x00\x01\x00\x00", 4) + "font-bytes";
        WriteFile(dir / "fonts/lcd.ttf", ttf);
        WriteFile(dir / "fonts/fake.ttf", "not a font");
        WritePng(dir / "art/button.png", 16, 16);
        WritePng(dir / "art/close.png", 12, 12);
        Json doc = {{"formatVersion", 1}, {"id", "skin"}, {"name", "Skin"},
                    {"ui", {{"layout", {{"type", "column"}, {"children", Json::array({
                        {{"type", "panel"}, {"id", "p"}, {"closable", true},
                         {"titleBar", {{"glyphs", {{"close", "package:art/close.png"}}}, {"look", {{"font", "Sans"}}}}},
                         {"children", {{{"type", "actions"}, {"items", {"settings"}},
                                        {"look", {{"font", "fonts/lcd.ttf"},
                                                  {"frame", {{"image", "package:art/button.png"}, {"slice", {4, 4, 4, 4}}}}}}}}}},
                        {{"type", "libraryHost"}}})}}}}}};
        WriteFile(dir / "theme.json", doc.dump());
        auto loaded = LoadPackage(dir);
        const auto* entry = std::get_if<PackageEntry>(&loaded);
        check(entry && entry->resources.contains("font:fonts/lcd.ttf") && entry->resources.contains("package:art/button.png") &&
                  entry->resources.contains("package:art/close.png") && !entry->resources.contains("font:Sans"),
              "8.6: a look's font file and the art are validated resources; a family name is not a file");
        auto bad = doc;
        bad["ui"]["layout"]["children"][0]["children"][0]["look"]["font"] = "fonts/fake.ttf";
        WriteFile(dir / "theme.json", bad.dump());
        loaded = LoadPackage(dir);
        const auto* problem = std::get_if<PackageProblem>(&loaded);
        check(problem && problem->json_path == "$.ui.layout.children[0].children[0].look.font" &&
                  problem->message.find("signature") != std::string::npos,
              "8.6: a look font without a font signature is refused with its path");
        bad["ui"]["layout"]["children"][0]["children"][0]["look"]["font"] = "fonts/none.otf";
        WriteFile(dir / "theme.json", bad.dump());
        loaded = LoadPackage(dir);
        problem = std::get_if<PackageProblem>(&loaded);
        check(problem && problem->json_path == "$.ui.layout.children[0].children[0].look.font",
              "8.6: a missing look font file is refused with its path");
        bad = doc;
        bad["ui"]["layout"]["children"][0]["titleBar"]["glyphs"]["close"] = "package:art/missing.png";
        WriteFile(dir / "theme.json", bad.dump());
        loaded = LoadPackage(dir);
        problem = std::get_if<PackageProblem>(&loaded);
        check(problem && problem->json_path == "$.ui.layout.children[0].titleBar.glyphs.close",
              "8.6: a missing glyph image is refused with its path");

        // 8.12 item 5: a built-in carries no font files; naming one (style or look) is refused with its
        // path, a family name is fine.
        const ImageDecodeValidator decoder = +[](const std::filesystem::path&, std::string&) { return true; };
        auto builtin = doc;
        builtin["id"] = "skin-builtin";
        builtin["ui"]["style"] = {{"font", "fonts/label.otf"}};
        const auto styled = LoadBuiltinPackage(builtin.dump(), "skin-builtin", decoder);
        const auto* styled_problem = std::get_if<PackageProblem>(&styled);
        check(styled_problem && styled_problem->json_path == "$.ui.style.font" &&
                  styled_problem->message.find("no font files") != std::string::npos,
              "8.12: a built-in style naming a font file is refused");
        builtin["ui"]["style"]["font"] = "Sans";
        const auto looked = LoadBuiltinPackage(builtin.dump(), "skin-builtin", decoder);
        const auto* looked_problem = std::get_if<PackageProblem>(&looked);
        check(looked_problem && looked_problem->json_path == "$.ui.layout.children[0].children[0].look.font",
              "8.12: a built-in look naming a font file is refused with its path");
        builtin["ui"]["layout"]["children"][0]["children"][0]["look"]["font"] = "Sans";
        const auto family = LoadBuiltinPackage(builtin.dump(), "skin-builtin", decoder);
        const auto* family_problem = std::get_if<PackageProblem>(&family);
        if (family_problem) {
            std::cerr << family_problem->json_path << " " << family_problem->message << '\n';
        }
        check(!family_problem, "8.12: a built-in naming font families only loads");
    }

    {
        // 8.6 item 5: the interface of a package brings its library and overlay along, once, on defaults.
        const auto manifest = [](const Json& doc) { return std::get<ParsedManifest>(ParseManifest(doc.dump())).manifest; };
        const Json ui = {{"layout", {{"type", "libraryHost"}}}};
        const Json library = {{"layout", {{"type", "collection"}, {"view", "list"}}}};
        const Json overlay = {{"blocks", {"fps"}}};
        std::vector<Manifest> listed{
            manifest({{"formatVersion", 1}, {"id", "all"}, {"name", "All"}, {"ui", ui}, {"library", library}, {"overlay", overlay}}),
            manifest({{"formatVersion", 1}, {"id", "window"}, {"name", "Window"}, {"ui", ui}}),
            manifest({{"formatVersion", 1}, {"id", "lib"}, {"name", "Lib"}, {"ui", ui}, {"library", library}})};
        ThemeChoice start;
        start.ui_variant = "v";
        start.ui_options = {{"g", "a"}};
        start.library_id = "studio";
        start.library_variant = "grid";
        start.library_options = {{"scheme", "light"}};
        start.overlay_id = "neon";
        start.overlay_options = {{"cor", "verde"}};
        const auto all = PickInterface(start, "all", listed);
        check(all.library && all.overlay && all.choice.ui_id == "all" && all.choice.ui_variant.empty() &&
                  all.choice.ui_options.empty() && all.choice.library_id == "all" && all.choice.library_variant.empty() &&
                  all.choice.library_options.empty() && all.choice.overlay_id == "all" && all.choice.overlay_options.empty(),
              "8.6: an interface with library and overlay layers takes both along, on their defaults");
        check(JoinedLayersNote(all) == "Theme 'all' interface picked; its library and overlay layers came along",
              "8.6: the log names the layers that came along");
        const auto window = PickInterface(start, "window", listed);
        check(!window.library && !window.overlay && window.choice.ui_id == "window" &&
                  window.choice.library_id == "studio" && window.choice.library_variant == "grid" &&
                  window.choice.overlay_id == "neon" && window.choice.overlay_options.at("cor") == "verde" &&
                  JoinedLayersNote(window).empty(),
              "8.6: an interface alone leaves the other layers as they were");
        const auto lib = PickInterface(start, "lib", listed);
        check(lib.library && !lib.overlay && lib.choice.library_id == "lib" && lib.choice.overlay_id == "neon" &&
                  JoinedLayersNote(lib) == "Theme 'lib' interface picked; its library layer came along",
              "8.6: only the layers the package has come along");
    }

    {
        // 8.8 item 1: the look of a library text and of a row field.
        const auto library_with = [](const Json& text, const Json& field) {
            return Json{{"formatVersion", 1}, {"id", "ln"}, {"name", "Ln"},
                        {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                            {{"type", "details"}, {"children", Json::array({text})}},
                            {{"type", "collection"}, {"view", "carousel"}, {"rowFields", Json::array({field})}}})}}}}}};
        };
        const Json title = {{"type", "text"}, {"field", "title"},
                            {"look", {{"font", "fonts/Inter-Medium.ttf"}, {"size", 22}, {"color", "#ececf1"}, {"align", "center"}}}};
        const Json field = {{"field", "title"}, {"look", {{"font", "Inter"}, {"size", 12}, {"color", "#9a9aa8"}}}};
        const auto parsed = ParseManifest(library_with(title, field).dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.8: a text look and a row field look parse");
        if (const auto* ok = std::get_if<ParsedManifest>(&parsed)) {
            const auto& root = ok->manifest.library->layout->base;
            const auto& look = root.children[0].children[0].look;
            check(look && look->font == "fonts/Inter-Medium.ttf" && look->size == 22 && look->color == "#ececf1" &&
                      look->align == TextAlign::Center,
                  "8.8: the text look keeps its font, size, color and alignment");
            const auto& field_look = root.children[1].row_fields[0].look;
            check(field_look && field_look->font == "Inter" && field_look->size == 12 && field_look->color == "#9a9aa8",
                  "8.8: the row field look keeps its font, size and color");
            const auto& sources = ok->manifest.library->package_sources;
            check(std::ranges::any_of(sources, [](const PackageSource& source) {
                      return source.json_path == "$.library.layout.children[0].children[0].look.font" && source.font &&
                             source.resource == "fonts/Inter-Medium.ttf";
                  }) && std::ranges::any_of(sources, [](const PackageSource& source) {
                      return source.json_path == "$.library.layout.children[1].rowFields[0].look.font" && source.font;
                  }),
                  "8.8: the text and row field fonts are listed for the loader");
        }
        const auto refused = [&](const Json& doc, std::string_view path, const char* label) {
            const auto result = ParseManifest(doc.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path, label);
        };
        auto framed = title;
        framed["look"]["frame"] = {{"image", "package:art/frame.png"}, {"slice", {4, 4, 4, 4}}};
        refused(library_with(framed, field), "$.library.layout.children[0].children[0].look.frame",
                "8.8: a text look has no frame");
        auto aligned = field;
        aligned["look"]["align"] = "center";
        refused(library_with(title, aligned), "$.library.layout.children[1].rowFields[0].look.align",
                "8.8: a row field look has no alignment (the field's align is its side)");
        auto bad_color = field;
        bad_color["look"]["color"] = "grey";
        refused(library_with(title, bad_color), "$.library.layout.children[1].rowFields[0].look.color",
                "8.8: a row field look color must be hexadecimal");
        auto big = title;
        big["look"]["size"] = 72;
        const auto clamped = ParseManifest(library_with(big, field).dump());
        check(std::holds_alternative<ParsedManifest>(clamped) &&
                  std::get<ParsedManifest>(clamped).manifest.library->layout->base.children[0].children[0].look->size == 48 &&
                  std::get<ParsedManifest>(clamped).warnings.size() == 1 &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path == "$.library.layout.children[0].children[0].look.size",
              "8.8: a text look size above 48 is clamped with a warning");
    }

    {
        // 8.18: the stars format, icon and prefix of a library text; row fields keep refusing them.
        const auto library_with = [](const Json& text, const Json& field) {
            return Json{{"formatVersion", 1}, {"id", "ld"}, {"name", "Ld"},
                        {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                            {{"type", "details"}, {"children", Json::array({text})}},
                            {{"type", "collection"}, {"view", "list"}, {"rowFields", Json::array({field})}}})}}}}}};
        };
        const Json field = {{"field", "title"}};
        const Json stars = {{"type", "text"}, {"field", "rating"}, {"format", "stars"}, {"count", 4},
                            {"glyphs", {{"full", "*"}, {"half", "+"}}}};
        const auto parsed = ParseManifest(library_with(stars, field).dump());
        check(std::holds_alternative<ParsedManifest>(parsed) && std::get<ParsedManifest>(parsed).warnings.empty(),
              "8.18: format stars with count and partial glyphs parses on rating");
        if (const auto* ok = std::get_if<ParsedManifest>(&parsed)) {
            const auto& node = ok->manifest.library->layout->base.children[0].children[0];
            check(node.stars && node.star_count == 4 && node.star_glyphs[0] == "*" && node.star_glyphs[1] == "+" &&
                      node.star_glyphs[2] == "\xE2\x98\x86",
                  "8.18: the given glyphs replace their defaults and the omitted one keeps it");
        }
        const auto refused = [&](const Json& doc, std::string_view path, const char* label) {
            const auto result = ParseManifest(doc.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path, label);
        };
        auto on_title = stars;
        on_title["field"] = "title";
        refused(library_with(on_title, field), "$.library.layout.children[0].children[0].format",
                "8.18: format stars on another field is refused");
        auto bad_format = stars;
        bad_format["format"] = "number";
        refused(library_with(bad_format, field), "$.library.layout.children[0].children[0].format",
                "8.18: an unknown format is refused");
        auto bad_glyph = stars;
        bad_glyph["glyphs"]["quarter"] = "x";
        refused(library_with(bad_glyph, field), "$.library.layout.children[0].children[0].glyphs.quarter",
                "8.18: an unknown glyphs key is refused with its path");
        auto loose_count = Json{{"type", "text"}, {"field", "rating"}, {"count", 5}};
        refused(library_with(loose_count, field), "$.library.layout.children[0].children[0].count",
                "8.18: count without format stars is refused");
        for (const auto& [raw, used] : {std::pair{2, 3}, std::pair{12, 10}}) {
            auto out_of_range = stars;
            out_of_range["count"] = raw;
            const auto clamped = ParseManifest(library_with(out_of_range, field).dump());
            const auto* ok = std::get_if<ParsedManifest>(&clamped);
            check(ok != nullptr && ok->manifest.library->layout->base.children[0].children[0].star_count == used &&
                      ok->warnings.size() == 1 &&
                      ok->warnings[0].json_path == "$.library.layout.children[0].children[0].count",
                  "8.18: a count outside 3 to 10 takes the nearest bound with a warning");
        }
        const Json players = {{"type", "text"}, {"field", "players"}, {"prefix", "Players: "},
                              {"icon", "package:icons/players.png"}};
        const auto with_icon = ParseManifest(library_with(players, field).dump());
        check(std::holds_alternative<ParsedManifest>(with_icon), "8.18: a prefix and a package icon parse");
        if (const auto* ok = std::get_if<ParsedManifest>(&with_icon)) {
            const auto& node = ok->manifest.library->layout->base.children[0].children[0];
            check(node.prefix == "Players: " && node.icon == "icons/players.png" &&
                      std::ranges::any_of(ok->manifest.library->package_sources, [](const PackageSource& source) {
                          return source.json_path == "$.library.layout.children[0].children[0].icon" &&
                                 source.resource == "icons/players.png" && !source.font;
                      }),
                  "8.18: the icon is listed for the loader like the other package images");
        }
        auto long_prefix = players;
        long_prefix["prefix"] = std::string(65, 'x');
        refused(library_with(long_prefix, field), "$.library.layout.children[0].children[0].prefix",
                "8.18: a prefix longer than 64 bytes is refused");
        auto loose_icon = players;
        loose_icon["icon"] = "icons/players.png";
        refused(library_with(loose_icon, field), "$.library.layout.children[0].children[0].icon",
                "8.18: an icon outside package: is refused");
        for (const char* key : {"format", "icon", "prefix"}) {
            auto row_field = field;
            row_field[key] = key == std::string_view("format") ? "stars"
                             : key == std::string_view("icon") ? "package:icons/players.png"
                                                               : "Players: ";
            refused(library_with(players, row_field), "$.library.layout.children[1].rowFields[0]." + std::string(key),
                    "8.18: a row field refuses format, icon and prefix");
        }
    }

    {
        // 8.8 item 2: library-variant:<name> names a variant of the same library layer.
        const auto library_doc = [](const Json& base_items, const Json& grid_items) {
            return Json{{"formatVersion", 1}, {"id", "lv"}, {"name", "Lv"},
                        {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                         {{"id", "go"}, {"type", "actions"}, {"items", base_items}},
                                         {{"id", "games"}, {"type", "collection"}, {"view", "carousel"}}})}}},
                                     {"variants", {{"home", Json::array()},
                                                   {"grid", Json::array({{{"target", "games"}, {"set", {{"view", "grid"}}}},
                                                                         {{"target", "go"}, {"set", {{"items", grid_items}}}}})}}}}}};
        };
        const auto parsed = ParseManifest(library_doc(Json::array({"library-variant:grid", "add-directory"}),
                                                      Json::array({{{"command", "library-variant:home"}, {"label", "Home"}}}))
                                              .dump());
        check(std::holds_alternative<ParsedManifest>(parsed), "8.8: library-variant items naming the layer's variants parse");
        if (const auto* ok = std::get_if<ParsedManifest>(&parsed)) {
            check(ok->manifest.library->layout->base.children[0].items[0] == "library-variant:grid" &&
                      ok->manifest.library->variants.at("grid").base.children[0].items[0] == "library-variant:home",
                  "8.8: the base and the variant keep their library-variant items");
        }
        const auto refused = [&](const Json& doc, std::string_view path, std::string_view message, const char* label) {
            const auto result = ParseManifest(doc.dump());
            const auto* error = std::get_if<Error>(&result);
            check(error && error->path == path && error->message == message, label);
        };
        refused(library_doc(Json::array({"library-variant:list"}), Json::array({"play"})),
                "$.library.layout.children[0].items[0]", "library-variant names no variant of this layer",
                "8.8: a library-variant naming no variant is refused with its path");
        refused(library_doc(Json::array({"play"}), Json::array({"library-variant:all"})),
                "$.library.variants.grid.children[0].items[0]", "library-variant names no variant of this layer",
                "8.8: a variant's library-variant is checked too");
        refused(library_doc(Json::array({"library-variant:Grid"}), Json::array({"play"})),
                "$.library.layout.children[0].items[0]", "Unknown command", "8.8: a malformed variant name is an unknown command");
        const Json ui_doc = {{"formatVersion", 1}, {"id", "uv"}, {"name", "Uv"},
                             {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({
                                        {{"type", "actions"}, {"items", {"library-variant:grid"}}},
                                        {{"type", "libraryHost"}}})}}},
                                     {"variants", {{"grid", Json::array()}}}}}};
        refused(ui_doc, "$.ui.layout.children[0].items[0]", "library-variant requires the library layer",
                "8.8: library-variant in the UI layer is refused");
    }

    {
        // 8.8 item 3: the corners of an image and of a card's art.
        const auto doc = [](const Json& image, const Json& collection) {
            return Json{{"formatVersion", 1}, {"id", "rc"}, {"name", "Rc"},
                        {"library", {{"layout", {{"type", "column"}, {"children", Json::array({image, collection})}}}}}};
        };
        const Json image = {{"type", "image"}, {"sources", {"cover"}}, {"radius", 18}};
        const Json strip = {{"type", "collection"}, {"view", "carousel"}, {"artRadius", 12}};
        const auto parsed = ParseManifest(doc(image, strip).dump());
        check(std::holds_alternative<ParsedManifest>(parsed) &&
                  std::get<ParsedManifest>(parsed).manifest.library->layout->base.children[0].radius == 18 &&
                  std::get<ParsedManifest>(parsed).manifest.library->layout->base.children[1].art_radius == 12,
              "8.8: an image radius and a card art radius parse");
        auto big = image;
        big["radius"] = 99;
        const auto clamped = ParseManifest(doc(big, strip).dump());
        check(std::holds_alternative<ParsedManifest>(clamped) &&
                  std::get<ParsedManifest>(clamped).manifest.library->layout->base.children[0].radius == 64 &&
                  std::get<ParsedManifest>(clamped).warnings.size() == 1 &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path == "$.library.layout.children[0].radius",
              "8.8: an image radius above 64 is clamped with a warning");
        auto list = strip;
        list["view"] = "list";
        const auto refused = ParseManifest(doc(image, list).dump());
        check(std::holds_alternative<Error>(refused) &&
                  std::get<Error>(refused).path == "$.library.layout.children[1].artRadius",
              "8.8: artRadius needs a view that draws cards");
    }

    {
        // 8.8 item 4: cardSize, "fit" on a carousel or the art's width on a grid or carousel.
        const auto doc = [](const Json& view, const Json& size) {
            return Json{{"formatVersion", 1}, {"id", "cs"}, {"name", "Cs"},
                        {"library", {{"layout", {{"type", "collection"}, {"view", view}, {"cardSize", size}}}}}};
        };
        const auto size_of = [](const std::variant<ParsedManifest, Error>& result) {
            const auto* ok = std::get_if<ParsedManifest>(&result);
            return ok ? ok->manifest.library->layout->base.card_size : -100;
        };
        check(size_of(ParseManifest(doc("carousel", "fit").dump())) == CardSizeFit, "8.8: cardSize fit on a carousel");
        check(size_of(ParseManifest(doc("grid", 72).dump())) == 72, "8.8: cardSize in pixels on a grid");
        const auto clamped = ParseManifest(doc("carousel", 4000).dump());
        check(size_of(clamped) == 512 && std::get<ParsedManifest>(clamped).warnings.size() == 1 &&
                  std::get<ParsedManifest>(clamped).warnings[0].json_path == "$.library.layout.cardSize",
              "8.8: a cardSize above 512 is clamped with a warning");
        const auto refused = [&](const Json& document, std::string_view message, const char* label) {
            const auto result = ParseManifest(document.dump());
            const auto* error = std::get_if<Error>(&result);
            check(error && error->path == "$.library.layout.cardSize" && error->message == message, label);
        };
        refused(doc("grid", "fit"), "cardSize fit requires a carousel", "8.8: cardSize fit on a grid is refused");
        refused(doc("list", 72), "cardSize requires a grid or a carousel (the views that draw cards)",
                "8.8: cardSize on a list is refused");
        refused(doc("carousel", "big"), "Expected \"fit\" or a width in pixels", "8.8: an unknown cardSize word is refused");
    }

    {
        // 8.8 item 1: a library text's look may place the text in a taller box, [horizontal, vertical].
        const auto doc = [](const Json& look) {
            return Json{{"formatVersion", 1}, {"id", "va"}, {"name", "Va"},
                        {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                            {{"type", "text"}, {"field", "title"}, {"grow", 1}, {"look", look}},
                            {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        };
        const auto parsed = ParseManifest(doc({{"align", {"left", "bottom"}}}).dump());
        const auto* ok = std::get_if<ParsedManifest>(&parsed);
        check(ok && ok->manifest.library->layout->base.children[0].look->align == TextAlign::Left &&
                  ok->manifest.library->layout->base.children[0].look->vertical_align == Align::End,
              "8.8: a text look takes [horizontal, vertical]");
        const auto refused = [&](const Json& document, std::string_view path, const char* label) {
            const auto result = ParseManifest(document.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path, label);
        };
        refused(doc({{"align", {"left", "middle"}}}), "$.library.layout.children[0].look.align[1]",
                "8.8: an unknown vertical alignment is refused with its index");
        refused(doc({{"align", {"left"}}}), "$.library.layout.children[0].look.align", "8.8: align needs two words");
        const Json status = {{"formatVersion", 1}, {"id", "vs"}, {"name", "Vs"},
                             {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({
                                        {{"type", "status"}, {"field", "fps"}, {"look", {{"align", {"left", "top"}}}}},
                                        {{"type", "libraryHost"}}})}}}}}};
        refused(status, "$.ui.layout.children[0].look.align", "8.8: a status look keeps a single alignment");
    }

    {
        // 8.20 items 3 and 4: the `setting` leaf and `settings-menu:<panel>`.
        const auto ui_with = [](const Json& children) {
            return Json{{"formatVersion", 1}, {"id", "set"}, {"name", "Set"},
                        {"ui", {{"layout", {{"type", "column"}, {"children", children}}}}}};
        };
        const Json quick = {{"type", "panel"}, {"id", "quick"}, {"visible", false},
                            {"children", Json::array({
                                {{"type", "row"}, {"children", Json::array({
                                    {{"type", "setting"}, {"key", "video.antialiasing"}}})}},
                                {{"type", "setting"}, {"key", "audio.volume"},
                                 {"look", {{"font", "Mono"}, {"size", 9}, {"color", "#58ff74"}}}}})}};
        const auto menu = [](const char* item) {
            return Json{{"type", "actions"}, {"items", Json::array({item})}};
        };
        const auto parsed = ParseManifest(
            ui_with(Json::array({quick, menu("settings-menu:quick"), {{"type", "libraryHost"}}})).dump());
        const auto* ok = std::get_if<ParsedManifest>(&parsed);
        check(ok != nullptr, "8.20: a hidden panel with setting leaves and its settings-menu parse");
        if (ok != nullptr) {
            const auto& panel = ok->manifest.ui->layout->base.children[0];
            check(!panel.visible && panel.children[0].children[0].kind == Kind::Setting &&
                      panel.children[0].children[0].key == "video.antialiasing" &&
                      panel.children[1].key == "audio.volume" && panel.children[1].look &&
                      panel.children[1].look->size == 9 && panel.children[1].look->color == "#58ff74",
                  "8.20: setting leaves keep their key and look, nested or not");
            check(ok->manifest.ui->layout->base.children[1].items[0] == "settings-menu:quick",
                  "8.20: the settings-menu item is kept as written");
        }
        const auto refused = [&](const Json& doc, std::string_view path, std::string_view message,
                                 const char* label) {
            const auto result = ParseManifest(doc.dump());
            const auto* error = std::get_if<Error>(&result);
            check(error != nullptr && error->path == path &&
                      (message.empty() || error->message.starts_with(message)),
                  label);
        };
        refused(ui_with(Json::array({{{"type", "setting"}, {"key", "video.unknown"}}, {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].key",
                "Unknown setting; accepted: video.antialiasing, audio.volume, video.vsync",
                "8.20: a setting key outside the registry is refused at its key");
        const auto vsync = ParseManifest(
            ui_with(Json::array({{{"type", "setting"}, {"key", "video.vsync"}}, {{"type", "libraryHost"}}})).dump());
        const auto* vsync_ok = std::get_if<ParsedManifest>(&vsync);
        check(vsync_ok != nullptr && vsync_ok->manifest.ui->layout->base.children[0].key == "video.vsync",
              "8.22: video.vsync is a setting key");
        refused(ui_with(Json::array({{{"type", "setting"}}, {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].key", "", "8.20: a setting without a key is refused");
        refused(ui_with(Json::array({{{"type", "setting"}, {"key", "audio.volume"}, {"label", "Vol"}},
                                     {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].label", "Unknown property", "8.20: an unknown setting property is refused");
        refused(ui_with(Json::array({{{"type", "setting"}, {"key", "audio.volume"}, {"look", {{"frame", 1}}}},
                                     {{"type", "libraryHost"}}})),
                "$.ui.layout.children[0].look.frame", "", "8.20: a setting look takes font, size and color only");
        refused(ui_with(Json::array({quick, menu("settings-menu:nope"), {{"type", "libraryHost"}}})),
                "$.ui.layout.children[1].items[0]", "settings-menu names no node of this layout",
                "8.20: settings-menu naming no node is refused");
        refused(ui_with(Json::array({quick, menu("settings-menu:host"), {{"type", "libraryHost"}, {"id", "host"}}})),
                "$.ui.layout.children[1].items[0]", "settings-menu names a node that is not a panel",
                "8.20: settings-menu naming a node that is not a panel is refused");
        const Json bare = {{"type", "panel"}, {"id", "bare"}, {"children", Json::array({{{"type", "hints"}}})}};
        refused(ui_with(Json::array({bare, menu("settings-menu:bare"), {{"type", "libraryHost"}}})),
                "$.ui.layout.children[1].items[0]", "settings-menu names a panel without a setting leaf",
                "8.20: settings-menu naming a panel without setting leaves is refused");
        for (const char* item : {"settings-menu:", "settings-menu:Quick"}) {
            refused(ui_with(Json::array({quick, menu(item), {{"type", "libraryHost"}}})),
                    "$.ui.layout.children[1].items[0]", "Unknown command", "8.20: a malformed settings-menu is refused");
        }
        const Json library_setting = {{"formatVersion", 1}, {"id", "ls"}, {"name", "Ls"},
                                      {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                          {{"type", "setting"}, {"key", "audio.volume"}},
                                          {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_setting, "$.library.layout.children[0].type", "",
                "8.20: a setting leaf in the library layer is refused");
        const Json library_menu = {{"formatVersion", 1}, {"id", "lm"}, {"name", "Lm"},
                                   {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                       menu("settings-menu:quick"), {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(library_menu, "$.library.layout.children[0].items[0]", "settings-menu requires the UI layer",
                "8.20: settings-menu in the library layer is refused");
        const Json details_setting = {{"formatVersion", 1}, {"id", "ds"}, {"name", "Ds"},
                                      {"library", {{"layout", {{"type", "column"}, {"children", Json::array({
                                          {{"type", "details"}, {"children", Json::array({
                                              {{"type", "setting"}, {"key", "audio.volume"}}})}},
                                          {{"type", "collection"}, {"view", "grid"}}})}}}}}};
        refused(details_setting, "$.library.layout.children[0].children[0].type", "",
                "8.20: a setting leaf inside details is refused");
    }

    // Generalized overlay graphPosition: inline, left, right accepted; unknown rejected.
    {
        const auto with_graph_pos = [](const char* pos) {
            return Json{
                {"formatVersion", 1},
                {"id", "gp"},
                {"name", "GP"},
                {"overlay", {{"blocks", Json::array({"fps"})}, {"graphPosition", pos}}},
            };
        };
        for (const auto& [val, expected] : std::vector<std::pair<const char*, OverlayGraphPosition>>{
                 {"inline", OverlayGraphPosition::Inline},
                 {"left", OverlayGraphPosition::Left},
                 {"right", OverlayGraphPosition::Right},
             }) {
            const auto parsed = ParseManifest(with_graph_pos(val).dump());
            const auto* ok = std::get_if<ParsedManifest>(&parsed);
            check(ok != nullptr && ok->manifest.overlay.has_value() &&
                      ok->manifest.overlay->base.graph_position == expected,
                  std::string("graphPosition accepts ") + val);
        }
        const auto bad = ParseManifest(with_graph_pos("top").dump());
        const auto* err = std::get_if<Error>(&bad);
        check(err != nullptr && err->path == "$.overlay.graphPosition",
              "graphPosition rejects invalid values at $.overlay.graphPosition");
    }

    // Unified PickPackage and cross-layer SyncSharedOption.
    {
        const auto full = std::get<ParsedManifest>(ParseManifest(Json{
            {"formatVersion", 1}, {"id", "full"}, {"name", "Full"},
            {"ui", {{"layout", {{"type", "libraryHost"}}},
                    {"options", {{"tone", {{"default", "a"}, {"choices", {{"a", Json::object()}, {"b", Json::object()}}}}}}}}},
            {"library", {{"layout", {{"type", "collection"}, {"view", "grid"}}},
                         {"options", {{"tone", {{"default", "a"}, {"choices", {{"a", Json::object()}, {"b", Json::object()}}}}}}}}},
            {"overlay", {{"blocks", Json::array({"fps"})},
                         {"options", {{"tone", {{"default", "a"}, {"choices", {{"a", Json::object()}, {"b", Json::object()}}}}}}}}}
        }.dump())).manifest;
        const auto lib_only = std::get<ParsedManifest>(ParseManifest(Json{
            {"formatVersion", 1}, {"id", "libonly"}, {"name", "Lib Only"},
            {"library", {{"layout", {{"type", "collection"}, {"view", "list"}}}}}
        }.dump())).manifest;
        const std::vector<Manifest> list{full, lib_only};
        ThemeChoice base_choice{"classic", "", "classic", "", {}, {}, "overlay-padrao"};

        const auto p_full = PickPackage(base_choice, "full", list);
        check(p_full.ui && p_full.library && p_full.overlay && p_full.choice.ui_id == "full" &&
                  p_full.choice.library_id == "full" && p_full.choice.overlay_id == "full",
              "PickPackage takes all layers declared by a full package");

        const auto p_lib = PickPackage(p_full.choice, "libonly", list);
        check(!p_lib.ui && p_lib.library && !p_lib.overlay && p_lib.choice.ui_id == "full" &&
                  p_lib.choice.library_id == "libonly" && p_lib.choice.overlay_id == "full",
              "PickPackage on a library-only package leaves ui and overlay untouched");

        ThemeChoice synced = p_full.choice;
        SyncSharedOption(synced, "full", "tone", "b", list);
        check(synced.ui_options["tone"] == "b" && synced.library_options["tone"] == "b" &&
                  synced.overlay_options["tone"] == "b",
              "SyncSharedOption updates every active layer of the same package declaring that choice");

        ThemeChoice mixed = p_lib.choice;
        SyncSharedOption(mixed, "full", "tone", "b", list);
        check(mixed.ui_options["tone"] == "b" && mixed.library_options.empty() &&
                  mixed.overlay_options["tone"] == "b",
              "SyncSharedOption skips layers belonging to a different package");
    }

    {
        // The vocabulary of the Lichii port (dist/themes/lichii): what each new key keeps, and the
        // refusal of each wrong use at its own path.
        const auto doc = [](const Json& ui_layer, const Json& library_layout) {
            Json out{{"formatVersion", 1}, {"id", "port"}, {"name", "Port"},
                     {"library", {{"layout", library_layout}}}};
            if (!ui_layer.is_null()) {
                out["ui"] = ui_layer;
            }
            return out;
        };
        const Json host_layout = {{"type", "column"}, {"children", Json::array({{{"type", "libraryHost"}}})}};
        const auto library_with = [&](const Json& child) {
            return doc(nullptr, {{"type", "column"}, {"children", Json::array({child,
                                  {{"type", "collection"}, {"view", "grid"}, {"id", "games"}}})}});
        };
        const auto parsed_node = [&](const Json& child) -> const Node* {
            static ParsedManifest keep;
            const auto result = ParseManifest(library_with(child).dump());
            if (const auto* error = std::get_if<Error>(&result)) {
                std::cerr << error->path << ": " << error->message << '\n';
                return nullptr;
            }
            keep = std::get<ParsedManifest>(result);
            return &keep.manifest.library->layout->base.children[0];
        };
        const auto refused = [&](const Json& document, std::string_view path, std::string_view label) {
            const auto result = ParseManifest(document.dump());
            check(std::holds_alternative<Error>(result) && std::get<Error>(result).path == path,
                  std::string(label).c_str());
        };
        const std::string at = "$.library.layout.children[0]";

        // gradient
        const auto* gradient = parsed_node({{"type", "gradient"}, {"direction", "horizontal"}, {"dither", true},
                                            {"stops", Json::array({Json::array({0, "#090a10f7"}),
                                                                   Json::array({1, "#090a1033"})})}});
        check(gradient && gradient->kind == Kind::Gradient && !gradient->gradient_vertical && gradient->dither &&
                  gradient->gradient_stops.size() == 2 && gradient->gradient_stops[1].second == "#090a1033",
              "port: a gradient keeps its direction, dither and stops");
        refused(library_with({{"type", "gradient"}, {"stops", Json::array()}}), at + ".stops",
                "port: a gradient needs stops");
        refused(library_with({{"type", "gradient"}, {"stops", Json::array({Json::array({0.5, "#000000"}),
                                                                         Json::array({0.2, "#ffffff"})})}}),
                at + ".stops[1][0]", "port: gradient stops do not go backwards");
        refused(library_with({{"type", "gradient"}, {"stops", Json::array({Json::array({0, "red"})})}}),
                at + ".stops[0][1]", "port: a gradient stop color is hexadecimal");

        // image: opacity, transition, whenMissing
        const auto* image = parsed_node({{"type", "image"}, {"id", "hero-icon"}, {"sources", {"icon"}},
                                         {"opacity", 0.5}, {"transition", 220}, {"whenMissing", "hero-art"}});
        check(image && image->opacity == 0.5 && image->transition_ms == 220 && image->when_missing == "hero-art",
              "port: an image keeps opacity, transition and whenMissing");
        refused(library_with({{"type", "image"}, {"sources", {"icon"}}, {"opacity", 2}}), at + ".opacity",
                "port: image opacity is 0 to 1");
        refused(library_with({{"type", "image"}, {"sources", {"icon"}}, {"transition", 5000}}), at + ".transition",
                "port: an image transition is at most 1000 ms");
        refused(library_with({{"type", "image"}, {"id", "art"}, {"sources", {"icon"}}, {"whenMissing", "art"}}),
                at + ".whenMissing", "port: an image cannot stand in for itself");
        refused(library_with({{"type", "image"}, {"sources", {"icon"}}, {"whenMissing", "Bad Id"}}),
                at + ".whenMissing", "port: whenMissing names a valid layout ID");

        // text: fixed text, duration, suffix, fallback, platform and gameCount
        const auto* literal = parsed_node({{"type", "text"}, {"text", "Library"}});
        check(literal && literal->literal == "Library", "port: a text node keeps its fixed text");
        refused(library_with({{"type", "text"}, {"text", "x"}, {"field", "title"}}), at + ".text",
                "port: fixed text replaces the field");
        const auto* played = parsed_node({{"type", "text"}, {"field", "playTime"}, {"format", "duration"},
                                          {"suffix", " played"}, {"fallback", "Not played yet"}});
        check(played && played->duration && played->suffix == " played" && played->fallback == "Not played yet",
              "port: playTime as a duration with a suffix and a fallback");
        refused(library_with({{"type", "text"}, {"field", "title"}, {"format", "duration"}}), at + ".format",
                "port: format duration needs the playTime field");
        refused(library_with({{"type", "text"}, {"field", "title"}, {"suffix", ""}}), at + ".suffix",
                "port: an empty suffix is refused");
        check(parsed_node({{"type", "text"}, {"field", "platform"}}) &&
                  parsed_node({{"type", "text"}, {"field", "gameCount"}}),
              "port: the platform and gameCount fields are accepted");

        // search: placeholder, icon, shortcutHint
        const auto* search = parsed_node({{"type", "search"}, {"placeholder", "Search"}, {"shortcutHint", true}});
        check(search && search->placeholder == "Search" && search->shortcut_hint, "port: a search keeps its look");
        refused(library_with({{"type", "search"}, {"shortcutHint", 1}}), at + ".shortcutHint",
                "port: shortcutHint is a boolean");
        refused(library_with({{"type", "search"}, {"icon", "magnifier.png"}}), at + ".icon",
                "port: a search icon is a package file");

        // containers: dragWindow
        const auto* drag = parsed_node({{"type", "row"}, {"dragWindow", true},
                                        {"children", Json::array({{{"type", "text"}, {"text", "x"}}})}});
        check(drag && drag->drag_window, "port: a container keeps dragWindow");
        refused(library_with({{"type", "row"}, {"dragWindow", "yes"}, {"children", Json::array({{{"type", "text"}, {"text", "x"}}})}}),
                at + ".dragWindow", "port: dragWindow is a boolean");

        // collection: cardLook
        const Json card_grid = {{"type", "collection"}, {"view", "grid"}, {"id", "games"},
                                {"cardLook", {{"selectedFill", "#fffffff2"}, {"ring", "#ff6b95"},
                                              {"ringWidth", 3}, {"glow", "#ff6b958c"}, {"padding", 4}}}};
        const auto cards = ParseManifest(doc(nullptr, card_grid).dump());
        check(std::holds_alternative<ParsedManifest>(cards) &&
                  std::get<ParsedManifest>(cards).manifest.library->layout->base.card_look &&
                  std::get<ParsedManifest>(cards).manifest.library->layout->base.card_look->ring_width == 3 &&
                  std::get<ParsedManifest>(cards).manifest.library->layout->base.card_look->padding == 4,
              "port: a grid keeps its card look");
        auto list_cards = card_grid;
        list_cards["view"] = "list";
        refused(doc(nullptr, list_cards), "$.library.layout.cardLook", "port: cardLook needs a grid or a carousel");
        auto wide_ring = card_grid;
        wide_ring["cardLook"]["ringWidth"] = 9;
        refused(doc(nullptr, wide_ring), "$.library.layout.cardLook.ringWidth", "port: a card ring is at most 8 px");
        auto bad_glow = card_grid;
        bad_glow["cardLook"]["glow"] = "pink";
        refused(doc(nullptr, bad_glow), "$.library.layout.cardLook.glow", "port: a card color is hexadecimal");

        // actions: dropdown, buttonLabel, buttonIcon
        const Json sort = {{"type", "actions"}, {"presentation", "dropdown"}, {"buttonIcon", "package:icons/sort.png"},
                           {"items", Json::array({"sort-default", "sort-title"})}};
        const auto* dropdown = parsed_node(sort);
        check(dropdown && dropdown->presentation == Presentation::Dropdown &&
                  dropdown->button_icon == "icons/sort.png",
              "port: a dropdown keeps its button icon");
        auto row_label = sort;
        row_label.erase("buttonIcon");
        row_label["presentation"] = "buttons";
        row_label["buttonLabel"] = "Sort";
        refused(library_with(row_label), at + ".buttonLabel", "port: buttonLabel needs a menu or a dropdown");

        // UI layer: nativeFrame and settings
        Json frameless = doc({{"nativeFrame", false}, {"layout", host_layout}},
                             {{"type", "collection"}, {"view", "grid"}});
        auto frame_result = ParseManifest(frameless.dump());
        check(std::holds_alternative<ParsedManifest>(frame_result) &&
                  !std::get<ParsedManifest>(frame_result).manifest.ui->native_frame,
              "port: nativeFrame false is kept");
        frameless["library"]["nativeFrame"] = false;
        refused(frameless, "$.library.nativeFrame", "port: nativeFrame is for the UI layer");

        const Json settings = {{"cover", true}, {"sidebarWidth", 264}, {"title", "Settings"},
                               {"back", {{"label", "Library"}, {"icon", "package:icons/back.png"}}},
                               {"search", {{"placeholder", "Search settings"}}},
                               {"categories", {{"graphics", {{"subtitle", "Drawn"}, {"icon", "package:icons/gpu.png"}}}}}};
        const auto with_settings = [&](const Json& value) {
            return doc({{"settings", value}, {"layout", host_layout}}, {{"type", "collection"}, {"view", "grid"}});
        };
        const auto settings_result = ParseManifest(with_settings(settings).dump());
        check(std::holds_alternative<ParsedManifest>(settings_result), "port: a settings look parses");
        if (const auto* ok = std::get_if<ParsedManifest>(&settings_result)) {
            const auto& spec = ok->manifest.ui->settings;
            check(spec && spec->cover && spec->sidebar_width == 264 && spec->back_label == "Library" &&
                      spec->back_icon == "icons/back.png" && spec->search &&
                      spec->search_placeholder == "Search settings" &&
                      spec->categories.at("graphics").icon == "icons/gpu.png",
                  "port: the settings look keeps every key");
            const auto& sources = ok->manifest.ui->package_sources;
            check(std::ranges::count_if(sources, [](const PackageSource& source) {
                      return source.json_path.starts_with("$.ui.settings.");
                  }) == 2,
                  "port: the settings images are checked with the package's files");
        }
        auto bad_category = settings;
        bad_category["categories"]["display"] = Json::object();
        refused(with_settings(bad_category), "$.ui.settings.categories.display",
                "port: an unknown settings category is refused");
        auto empty_back = settings;
        empty_back["back"] = Json::object();
        refused(with_settings(empty_back), "$.ui.settings.back", "port: a back button needs a label or an icon");
        auto narrow = settings;
        narrow["sidebarWidth"] = 40;
        refused(with_settings(narrow), "$.ui.settings.sidebarWidth", "port: the sidebar width is 120 to 480");
        Json library_settings = doc(nullptr, {{"type", "collection"}, {"view", "grid"}});
        library_settings["library"]["settings"] = settings;
        refused(library_settings, "$.library.settings", "port: settings is for the UI layer");

        // style: sheet and sheetTokens
        const auto with_style = [&](const Json& style) {
            return doc({{"style", style}, {"layout", host_layout}}, {{"type", "collection"}, {"view", "grid"}});
        };
        const auto styled = ParseManifest(with_style({{"sheet", "package:skin.qss"},
                                                      {"sheetTokens", {{"accent41", "#ff6b9529"}}}}).dump());
        check(std::holds_alternative<ParsedManifest>(styled) &&
                  std::get<ParsedManifest>(styled).manifest.ui->style.sheet == "skin.qss" &&
                  std::get<ParsedManifest>(styled).manifest.ui->style.sheet_tokens.at("accent41") == "#ff6b9529",
              "port: a style keeps its sheet and tokens");
        refused(with_style({{"sheet", "package:skin.css"}}), "$.ui.style.sheet", "port: a sheet is a .qss file");
        refused(with_style({{"sheet", "package:skin.qss"}, {"sheetTokens", {{"bad name", "#fff"}}}}),
                "$.ui.style.sheetTokens.bad name", "port: a token name is letters, digits or -");
        refused(with_style({{"sheet", "package:skin.qss"}, {"sheetTokens", {{"accent", "pink"}}}}),
                "$.ui.style.sheetTokens.accent", "port: a token is a hexadecimal color");
    }

    {
        // style.sheet: the reader shared by the validator and the applier, then the package checks.
        const std::map<std::string, std::string, std::less<>> tokens{{"accent", "#ff6b95"},
                                                                     {"accent41", "#ff6b9529"}};
        const auto expanded = ExpandSheet(
            "/* @skip@ url(no.png) */ QPushButton { color: @accent@; background: @accent41@; "
            "image: url(\"qss/check.png\"); }",
            tokens, [](std::string_view target) -> std::optional<std::string> {
                return target == "qss/check.png" ? std::optional<std::string>("C:/pkg/qss/check.png")
                                                 : std::nullopt;
            });
        check(expanded.problems.empty() && expanded.text.find("color: #ff6b95;") != std::string::npos &&
                  expanded.text.find("rgba(255,107,149,41)") != std::string::npos &&
                  expanded.text.find("C:/pkg/qss/check.png") != std::string::npos &&
                  expanded.text.find("@skip@") != std::string::npos,
              "sheet: tokens and urls expand outside comments; #rrggbbaa becomes rgba()");
        check(SheetColor("#ff6b9529") == "rgba(255,107,149,41)" && SheetColor("#ff6b95") == "#ff6b95",
              "sheet: only 8-digit colors are rewritten (Qt reads #AARRGGBB)");
        check(SheetSyntaxProblem("@import url(x.qss);").has_value() &&
                  SheetSyntaxProblem("QWidget { /* open").has_value() && !SheetSyntaxProblem("QWidget {}"),
              "sheet: @import and an open comment are refused");
        const auto missing = ExpandSheet("QWidget { color: @gone@; }", tokens,
                                         [](std::string_view) { return std::optional<std::string>{}; });
        check(missing.problems.size() == 1 && missing.text.find("@gone@") == std::string::npos,
              "sheet: an unknown token is named and left out");

        const auto dir = tmp.path / "sheeted";
        const Json sheeted = {
            {"formatVersion", 1}, {"id", "sheeted"}, {"name", "Sheeted"},
            {"ui", {{"style", {{"sheet", "package:skin.qss"}, {"sheetTokens", {{"accent", "#ff6b95"}}}}},
                    {"layout", {{"type", "column"}, {"children", Json::array({{{"type", "libraryHost"}}})}}}}},
            {"library", {{"layout", {{"type", "collection"}, {"view", "grid"}}}}}};
        WriteFile(dir / "theme.json", sheeted.dump());
        WriteFile(dir / "skin.qss", "QPushButton { color: @accent@; image: url(qss/check.png); }");
        WritePng(dir / "qss/check.png", 16, 16);
        auto loaded = LoadPackage(dir);
        const auto* entry = std::get_if<PackageEntry>(&loaded);
        check(entry && entry->resources.contains("$.ui.style.sheet") &&
                  entry->resources.contains("package:qss/check.png"),
              "sheet: the sheet and its images are validated resources");
        WriteFile(dir / "skin.qss", "QPushButton { color: @other@; }");
        loaded = LoadPackage(dir);
        const auto* untold = std::get_if<PackageProblem>(&loaded);
        check(untold && untold->json_path == "$.ui.style.sheet" &&
                  untold->message.find("@other@") != std::string::npos,
              "sheet: a token the style does not name refuses the package");
        WriteFile(dir / "skin.qss", "QPushButton { image: url(qss/none.png); }");
        loaded = LoadPackage(dir);
        const auto* absent = std::get_if<PackageProblem>(&loaded);
        check(absent && absent->json_path == "$.ui.style.sheet" &&
                  absent->message.find("qss/none.png") != std::string::npos,
              "sheet: a missing sheet image refuses the package");
        WriteFile(dir / "skin.qss", "QPushButton { image: url(../outside.png); }");
        loaded = LoadPackage(dir);
        check(std::holds_alternative<PackageProblem>(loaded), "sheet: an image outside the package is refused");
    }

    std::cout << checks << " assertions passed\n";
}
