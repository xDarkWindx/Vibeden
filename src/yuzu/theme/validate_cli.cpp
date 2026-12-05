// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/validate_cli.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>

#include "yuzu/theme/path_util.h"

namespace DesktopTheme {
namespace {

// A line is "file<TAB>path<TAB>message": a tab or a newline inside a field would shift the columns
// that an agent splits on.
std::string OneLine(std::string_view text) {
    std::string out(text);
    std::ranges::replace_if(
        out, [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
    return out;
}

void WriteLine(std::ostream& out, std::string_view file, std::string_view json_path,
               std::string_view message) {
    out << OneLine(file) << '\t' << OneLine(json_path) << '\t' << OneLine(message) << '\n';
}

} // namespace

int ValidateThemeFolder(const std::filesystem::path& folder, std::ostream& out,
                        ImageDecodeValidator image_validator) {
    if (folder.empty()) {
        WriteLine(out, "", "$",
                  "Missing folder; usage: --validate-theme <folder containing theme.json>");
        return ValidateUnreadable;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec) || ec) {
        WriteLine(out, Utf8FromPath(folder), "$",
                  "Folder does not exist or is not a readable directory");
        return ValidateUnreadable;
    }
    const auto loaded = LoadPackage(folder, image_validator);
    if (const auto* problem = std::get_if<PackageProblem>(&loaded)) {
        WriteLine(out, Utf8FromPath(problem->file), problem->json_path, problem->message);
        return ValidateProblems;
    }
    return ValidateOk;
}

} // namespace DesktopTheme
