// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QPointer>

#include "yuzu/theme/manifest.h"

class GameList;
class QBoxLayout;
class QWidget;

namespace DesktopTheme {

class CommandRegistry;

// The two layers a window shows: the UI composition and the library composition. Variants are
// optional; an empty variant means the layer's base layout.
struct ThemeChoice {
    std::string ui_id = "classic";
    std::string ui_variant;
    std::string library_id = "classic";
    std::string library_variant;
    bool operator==(const ThemeChoice&) const = default;
};

struct ApplyProblem {
    std::string package;
    std::string json_path;
    std::string message;
};

// Owns the current composition around one GameList. Apply builds both layers hidden, and only when
// both built does it move the same GameList (and its collection and search field) into them, so a bad
// package leaves the window exactly as it was.
class ThemeHost : public QObject {
    Q_OBJECT

public:
    // `ui_layout` is the window layout that holds the game list today; the UI composition takes the
    // list's place in it.
    ThemeHost(GameList& library, QBoxLayout& ui_layout, CommandRegistry& commands,
              QObject* parent = nullptr);
    ~ThemeHost() override;

    void SetPackages(std::vector<Manifest> packages);

    // On success returns nullopt. `ui_width` and `library_width` select breakpoints.
    [[nodiscard]] std::optional<ApplyProblem> Apply(const ThemeChoice& choice, int ui_width,
                                                    int library_width);

    // The widget that stands for the whole library surface: show or hide it as one.
    [[nodiscard]] QWidget* HostWidget() const;
    [[nodiscard]] const ThemeChoice& Current() const {
        return current;
    }

private:
    const Manifest* Find(const std::string& id) const;

    GameList& library;
    QBoxLayout& ui_layout;
    CommandRegistry& commands;
    std::vector<Manifest> packages;
    ThemeChoice current;
    QPointer<QWidget> ui_root;
    bool applying = false;
};

} // namespace DesktopTheme
