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

#include "yuzu/theme/leaves.h"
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
    // The collection node itself (row fields, carousel geometry), valid while the resolved layout lives.
    const Node* collection_node = nullptr;
    // Presentation leaves that follow the selected entry; ThemeHost feeds them GameList's snapshot.
    std::vector<TextLeaf*> texts;
    std::vector<ImageLeaf*> images;
    std::vector<QWidget*> details;
    std::vector<HintsBar*> hints;
    // Nodes with a `minSize`, so a compression below it can be reported with the JSON path.
    struct Sized {
        QPointer<QWidget> widget;
        std::string json_path;
        std::array<int, 2> min_size{};
    };
    std::vector<Sized> sized;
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
// `leaves` says where image leaves get their art; without a provider they stay empty.
[[nodiscard]] std::variant<BuiltLayer, BuildProblem> BuildHost(const Node& root,
                                                               std::string_view base_path,
                                                               CommandRegistry& commands,
                                                               const IconMap& icons = {},
                                                               const LeafContext& leaves = {});

} // namespace DesktopTheme
