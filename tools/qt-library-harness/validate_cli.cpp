// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// `vibeden --validate-theme <folder>` (DesktopTheme::ValidateThemeFolder): exit codes, the line
// format "file<TAB>json path<TAB>message" and the loader shared with the catalog. The image validator
// is the production one (ReadPackageImage), as main.cpp passes it.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QString>
#include <QTemporaryDir>

#include "yuzu/theme/catalog.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/validate_cli.h"

void Check(bool passed, const char* expression, const char* file, int line);
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

bool DecodeImage(const std::filesystem::path& path, std::string& error) {
    return !DesktopTheme::ReadPackageImage(path, error).isNull();
}

struct Run {
    int code = -1;
    std::string output;
    std::vector<std::vector<std::string>> lines; // each output line split on its tabs
};

Run Validate(const std::filesystem::path& folder) {
    std::ostringstream out;
    Run run;
    run.code = DesktopTheme::ValidateThemeFolder(folder, out, DecodeImage);
    run.output = out.str();
    std::istringstream in(run.output);
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> fields(1);
        for (const char c : line) {
            if (c == '\t') {
                fields.emplace_back();
            } else {
                fields.back() += c;
            }
        }
        run.lines.push_back(std::move(fields));
    }
    return run;
}

std::filesystem::path PathOf(const QString& text) {
    return std::filesystem::path(text.toStdU16String());
}

void WriteManifest(const QDir& folder, const std::string& json) {
    std::ofstream file(PathOf(folder.filePath(QStringLiteral("theme.json"))), std::ios::binary);
    file << json;
    CHECK(file.good());
}

std::string Manifest(const std::string& id, const std::string& style) {
    return R"({"formatVersion": 1, "id": ")" + id + R"(", "name": "Sample", "ui": {"style": )" + style +
           R"(, "layout": {"type": "libraryHost"}}})";
}

void ExerciseValidateTheme() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const auto make = [&](const char* name) {
        CHECK(root.mkpath(QLatin1String(name)));
        return QDir(root.filePath(QLatin1String(name)));
    };
    const auto write_image = [&](const QDir& dir, const char* name, const char* format) {
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(Qt::red);
        CHECK(image.save(dir.filePath(QLatin1String(name)), format));
    };

    // A valid package, with an image the production decoder reads: no line, exit 0.
    const auto good = make("good");
    CHECK(good.mkpath(QStringLiteral("icons")));
    write_image(good, "icons/play.png", "PNG");
    WriteManifest(good, Manifest("sample", R"({"icons": {"play": "icons/play.png"}})"));
    const auto valid = Validate(PathOf(good.absolutePath()));
    CHECK(valid.code == DesktopTheme::ValidateOk && valid.output.empty());

    // The same folder through a catalog build loads: one reader, not two.
    const auto catalog = DesktopTheme::BuildCatalog(std::string_view{}, PathOf(root.absolutePath()), DecodeImage);
    CHECK(!catalog.externals.empty());
    bool catalog_loaded_sample = false;
    for (const auto& entry : catalog.externals) {
        catalog_loaded_sample = catalog_loaded_sample || entry.manifest.id == "sample";
    }
    CHECK(catalog_loaded_sample);

    // A value outside the vocabulary: one line, the manifest file, the JSON path, the accepted values.
    const auto bad = make("bad");
    WriteManifest(bad, Manifest("sample", R"({"density": "huge"})"));
    const auto refused = Validate(PathOf(bad.absolutePath()));
    CHECK(refused.code == DesktopTheme::ValidateProblems && refused.lines.size() == 1);
    CHECK(refused.lines[0].size() == 3);
    CHECK(refused.lines[0][0] == PathOf(QDir(bad.canonicalPath()).filePath(QStringLiteral("theme.json"))).string());
    CHECK(refused.lines[0][1] == "$.ui.style.density");
    CHECK(refused.lines[0][2].find("compact") != std::string::npos);
    CHECK(refused.output.back() == '\n' && refused.output.find('\r') == std::string::npos);

    // An image that does not decode goes through the same validator the app uses.
    const auto broken = make("broken");
    CHECK(broken.mkpath(QStringLiteral("icons")));
    // A real PNG cut after its header: the package checks (extension, signature, size) pass and only
    // the decoder refuses it, so this fails if the production validator is not the one in use.
    write_image(broken, "icons/play.png", "PNG");
    {
        const auto png_path = PathOf(broken.filePath(QStringLiteral("icons/play.png")));
        std::ifstream whole(png_path, std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(whole)), std::istreambuf_iterator<char>());
        CHECK(bytes.size() > 45);
        std::ofstream cut(png_path, std::ios::binary | std::ios::trunc);
        cut << bytes.substr(0, 45);
        CHECK(cut.good());
    }
    WriteManifest(broken, Manifest("sample-broken", R"({"icons": {"play": "icons/play.png"}})"));
    const auto undecodable = Validate(PathOf(broken.absolutePath()));
    CHECK(undecodable.code == DesktopTheme::ValidateProblems && undecodable.lines.size() == 1);
    CHECK(undecodable.lines[0][1] == "$.ui.style.icons.play");

    // 8.4: a panel's frame is a package file checked like the others; status leaves and panel
    // toggles go through the same reader, so a toggle naming no panel is one line at its item.
    const auto panels = make("panels");
    const std::string panel_manifest = R"({"formatVersion": 1, "id": "panels", "name": "P", "ui": {"layout":
        {"type": "column", "children": [
          {"type": "panel", "id": "perf", "collapsible": true,
           "frame": {"image": "package:frame.png", "slice": [2, 2, 2, 2]},
           "children": [{"type": "status", "field": "shaderState"}]},
          {"type": "actions", "items": ["panel-toggle:perf"]},
          {"type": "libraryHost"}]}}})";
    WriteManifest(panels, panel_manifest);
    const auto no_frame = Validate(PathOf(panels.absolutePath()));
    CHECK(no_frame.code == DesktopTheme::ValidateProblems && no_frame.lines.size() == 1 &&
          no_frame.lines[0][1] == "$.ui.layout.children[0].frame.image");
    write_image(panels, "frame.png", "PNG");
    CHECK(Validate(PathOf(panels.absolutePath())).code == DesktopTheme::ValidateOk);
    std::string wrong_toggle = panel_manifest;
    wrong_toggle.replace(wrong_toggle.find("panel-toggle:perf"), 17, "panel-toggle:fps");
    WriteManifest(panels, wrong_toggle);
    const auto toggle = Validate(PathOf(panels.absolutePath()));
    CHECK(toggle.code == DesktopTheme::ValidateProblems && toggle.lines.size() == 1 &&
          toggle.lines[0][1] == "$.ui.layout.children[1].items[0]");

    // A folder without theme.json is a package problem (the folder itself is readable).
    const auto empty = make("empty");
    const auto no_manifest = Validate(PathOf(empty.absolutePath()));
    CHECK(no_manifest.code == DesktopTheme::ValidateProblems && no_manifest.lines.size() == 1);
    CHECK(no_manifest.lines[0][2] == "Missing theme.json");

    // A built-in ID is reserved, and the message names the three of them.
    for (const char* id : {"classic", "studio", "lounge"}) {
        const auto clash = make(id);
        WriteManifest(clash, Manifest(id, "{}"));
        const auto reserved = Validate(PathOf(clash.absolutePath()));
        CHECK(reserved.code == DesktopTheme::ValidateProblems && reserved.lines.size() == 1);
        CHECK(reserved.lines[0][1] == "$.id");
        CHECK(reserved.lines[0][2].find("reserved for a built-in theme") != std::string::npos);
        CHECK(reserved.lines[0][2].find("classic, studio, lounge") != std::string::npos);
    }

    // A folder that cannot be read, a file in its place and an empty argument: exit 2, one line.
    const auto missing = Validate(PathOf(root.filePath(QStringLiteral("no-such-folder"))));
    CHECK(missing.code == DesktopTheme::ValidateUnreadable && missing.lines.size() == 1);
    CHECK(missing.lines[0].size() == 3 && missing.lines[0][1] == "$");
    const auto not_a_folder =
        Validate(PathOf(QDir(good.absolutePath()).filePath(QStringLiteral("theme.json"))));
    CHECK(not_a_folder.code == DesktopTheme::ValidateUnreadable && not_a_folder.lines.size() == 1);
    const auto no_argument = Validate(std::filesystem::path());
    CHECK(no_argument.code == DesktopTheme::ValidateUnreadable && no_argument.lines.size() == 1);
    CHECK(no_argument.lines[0][2].find("--validate-theme") != std::string::npos);

    // A tab or a newline in a field (here a folder name) never shifts the columns.
    const auto tabbed = make("tab\tfolder");
    WriteManifest(tabbed, Manifest("sample", R"({"density": "huge"})"));
    const auto columns = Validate(PathOf(tabbed.absolutePath()));
    CHECK(columns.code == DesktopTheme::ValidateProblems && columns.lines.size() == 1 &&
          columns.lines[0].size() == 3);

    // 8.6: the shipped EmuAmp folder, copied out under another ID (its own is reserved), passes the
    // external loader with its art and font files: the check an author runs on a derived skin.
    {
        const auto copy = make("emuamp-copy");
        const QDir source(QStringLiteral("src/yuzu/theme/packages/emuamp"));
        for (const char* sub : {"art", "fonts"}) {
            CHECK(copy.mkpath(QLatin1String(sub)));
            const QDir from(source.filePath(QLatin1String(sub)));
            for (const auto& name : from.entryList(QDir::Files)) {
                CHECK(QFile::copy(from.filePath(name), copy.filePath(QLatin1String(sub) + QLatin1Char('/') + name)));
            }
        }
        QFile manifest(source.filePath(QStringLiteral("theme.json")));
        CHECK(manifest.open(QIODevice::ReadOnly));
        auto json = manifest.readAll().toStdString();
        const auto at = json.find("\"id\": \"emuamp\"");
        CHECK(at != std::string::npos);
        json.replace(at, std::string("\"id\": \"emuamp\"").size(), "\"id\": \"emuamp-copy\"");
        WriteManifest(copy, json);
        const auto emuamp = Validate(PathOf(copy.absolutePath()));
        CHECK(emuamp.code == DesktopTheme::ValidateOk && emuamp.output.empty());
        // Untouched, the folder is refused for its reserved ID only.
        const auto reserved = Validate(PathOf(source.absolutePath()));
        CHECK(reserved.code == DesktopTheme::ValidateProblems && reserved.lines.size() == 1 &&
              reserved.lines[0][1] == "$.id");
    }
}

} // namespace

void ExerciseValidateThemeCli() {
    ExerciseValidateTheme();
}
