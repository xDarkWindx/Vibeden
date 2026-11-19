// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <map>

#include <QIcon>
#include <QPointer>
#include <QWidget>

#include "yuzu/theme/manifest.h"

namespace DesktopTheme {

class CommandRegistry;

// A hidden widget tree for one layer. Leaves that stand for an existing object (the game list, its
// collection, its search field) are empty slots; ThemeHost fills them only after the whole tree built, so
// a failed build leaves the live window untouched.
struct BuiltLayer {
    QWidget* root = nullptr; // owned by the caller until it is parented
    QWidget* library_slot = nullptr;
    QWidget* collection_slot = nullptr;
    QWidget* search_slot = nullptr;
    std::optional<View> collection_view;
    // One line per node the build skipped or approximated, for a single log line per package.
    std::vector<std::string> notes;
};

struct BuildProblem {
    std::string json_path;
    std::string message;
};

// Icons the layer's style assigns to command IDs, already decoded from validated package files.
using IconMap = std::map<std::string, QIcon, std::less<>>;

// `base_path` is the JSON path of `root` (for example "$.ui.layout"), used for problem and note paths.
[[nodiscard]] std::variant<BuiltLayer, BuildProblem> BuildHost(const Node& root,
                                                               std::string_view base_path,
                                                               CommandRegistry& commands,
                                                               const IconMap& icons = {});

} // namespace DesktopTheme
