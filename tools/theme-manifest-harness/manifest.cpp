// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include <nlohmann/json.hpp>

#include "yuzu/theme/manifest.h"

using namespace DesktopTheme;
using Json = nlohmann::json;

int main() {
    int checks = 0;
    const auto check = [&](bool passed, std::string_view description) {
        ++checks;
        if (!passed) {
            std::cerr << description << '\n';
            std::exit(1);
        }
    };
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
                "text": [{"target": "games", "set": {"view": "list"}}]
            },
            "breakpoints": [
                {"maxWidth": 600, "patches": [{"target": "root", "set": {"order": ["find", "games"]}}]},
                {"maxWidth": 400, "patches": [{"target": "root", "set": {"gap": 4}}]}
            ]
        }
    })json");
    const auto package = ParseManifest(fixture.dump());
    if (!package) {
        std::cerr << package.error().path << ' ' << package.error().message << '\n';
    }
    check(package.has_value(), "fixture parses");
    check(package->ui->style.density == Density::Large, "typed style");
    check(ResolveLayout(*package->ui, "", 800)->children[0].presentation == Presentation::Menu,
          "context menu layout");
    check(ResolveLayout(*package->library, "", 800)->children[0].view == View::Grid, "wide default");
    check(ResolveLayout(*package->library, "text", 600)->children[1].view == View::List,
          "variant survives breakpoint reorder");
    check(ResolveLayout(*package->library, "text", 400)->gap == 4, "smallest applicable width");
    check(ResolveLayout(*package->library, "absent", 600) == nullptr, "missing variant");

    const auto reject = [&](const Json& input, std::string_view path) {
        const auto result = ParseManifest(input.dump());
        check(!result && result.error().path == path, path);
    };
    auto bad = fixture;
    bad["formatVersion"] = 2;
    reject(bad, "$.formatVersion");
    bad = fixture;
    bad["ui"]["layout"]["children"][1]["id"] = "quick";
    reject(bad, "$.ui.layout.children[1].id");
    bad = fixture;
    bad["ui"]["layout"]["children"][0] = {{"type", "libraryHost"}};
    reject(bad, "$.ui.layout.children[1].type");
    bad = fixture;
    bad["library"]["layout"]["children"][0]["view"] = "invalid";
    reject(bad, "$.library.layout.children[0].view");
    bad = fixture;
    bad["library"]["breakpoints"][0]["patches"][0]["set"]["order"] = Json::array({"find"});
    reject(bad, "$.library.breakpoints[0].patches[0].set.order");
    bad = fixture;
    std::string path = "$.ui.layout";
    for (int i = 0; i < 16; ++i) {
        auto previous = bad["ui"]["layout"];
        bad["ui"]["layout"] = {{"type", "row"}, {"children", Json::array({previous})}};
        path += ".children[0]";
    }
    reject(bad, path);
    const auto too_large = ParseManifest(std::string(1024 * 1024 + 1, ' '));
    check(!too_large && too_large.error().path == "$", "byte limit");
    for (const std::string id : {"classic", "studio", "lounge"}) {
        std::ifstream file("tools/theme-manifest-harness/fixtures/" + id + ".json");
        const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto official = ParseManifest(bytes);
        check(official && official->id == id && official->ui && official->library, id);
    }
    std::cout << checks << " assertions passed\n";
}
