// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QString>
#include <QWidget>

#include "yuzu/theme/choice.h"
#include "yuzu/theme/manifest.h"

class QComboBox;
class QFormLayout;
class QLabel;

namespace DesktopTheme {

// The theme part of Configure -> UI: "Interface theme" and "Library theme", each a combo of the
// packages that have that layer, followed by one combo per option group of the chosen package (the
// group's name, its choices' names), rebuilt when the package changes. Library variants stay with
// the game list mode and the filter menu, so a package keeps its variant only while it stays chosen.
class AppearancePicker : public QWidget {
    Q_OBJECT

public:
    // Applies a picked choice through the one ThemeHost path; returns why it failed, or nullopt.
    using ApplyFn = std::function<std::optional<QString>(const ThemeChoice&)>;

    AppearancePicker(std::vector<Manifest> packages, ThemeChoice current, ApplyFn apply,
                     QWidget* parent = nullptr);
    ~AppearancePicker() override;

    // What the combos say now.
    [[nodiscard]] ThemeChoice Choice() const;
    // The choice last applied (the current one at first).
    [[nodiscard]] const ThemeChoice& Applied() const {
        return applied;
    }
    // OK/Apply: nothing happens when the picked choice equals the applied one (omitted options count
    // as their group's default); a failure keeps the picked values and the applied choice and
    // returns the problem for the caller to show.
    [[nodiscard]] std::optional<QString> Apply();

protected:
    void changeEvent(QEvent* event) override;

private:
    struct Row {
        bool library = false;
        QLabel* label = nullptr;
        QComboBox* package = nullptr;
        // Group ID -> its combo, in the package's order.
        std::vector<std::pair<std::string, QComboBox*>> groups;
    };

    void FillPackages(Row& row, const std::string& selected);
    void RebuildGroups(Row& row);
    const Layer* LayerOf(const Row& row, const std::string& package_id) const;
    // The choice with every declared group present (defaults filled) and unknown groups dropped.
    ThemeChoice Normalized(ThemeChoice choice) const;
    void Retranslate();

    std::vector<Manifest> packages;
    ApplyFn apply_fn;
    ThemeChoice applied;
    QFormLayout* form = nullptr;
    Row ui_row;
    Row library_row;
};

} // namespace DesktopTheme
