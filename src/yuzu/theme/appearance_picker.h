// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <QString>
#include <QWidget>

#include "yuzu/theme/choice.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"
#include "yuzu/theme/theme_host.h"

class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QUrl;

namespace DesktopTheme {

// Writes an editable copy of a package into `themes_dir`: a free ID `<id>-copy[-N]` (neither a listed
// package nor an existing folder), `name` as its name, every file of `source_dir` (":/themes/<id>"
// for a built-in, the package root for an external one) copied into a temporary folder that only
// becomes `themes_dir/<new id>` once all of it was written and loads as a package. Returns the new
// ID, or why it failed (the temporary folder is removed).
[[nodiscard]] std::variant<std::string, QString> CreateEditableCopy(
    const QString& source_dir, const std::string& source_id, const QString& name,
    const std::vector<Manifest>& listed, const std::filesystem::path& themes_dir);

// The theme part of Configure -> UI: "Interface theme" and "Library theme", each a combo of the
// packages that have that layer, followed by one combo per option group of the chosen package (the
// group's name, its choices' names), rebuilt when the package changes. Library variants stay with
// the game list mode and the filter menu, so a package keeps its variant only while it stays chosen.
class AppearancePicker : public QWidget {
    Q_OBJECT

public:
    // Applies a picked choice through the one ThemeHost path; returns why it failed, or nullopt.
    using ApplyFn = std::function<std::optional<QString>(const ThemeChoice&)>;

    // The catalog the picker lists: the packages, and the root folder of each external one (a
    // package without a root is built in, read from ":/themes/<id>").
    struct Packages {
        std::vector<Manifest> manifests;
        std::map<std::string, std::filesystem::path> external_roots;
    };

    struct Context {
        Packages packages;
        ThemeChoice current;
        // OK/Apply: preview and commit (saved). On failure the host is back on the saved choice.
        ApplyFn apply;
        // Preview: applied in memory, never saved.
        ApplyFn preview;
        // Puts back what was on before the first preview.
        std::function<void()> cancel;
        // Reloads the catalog from disk (the host too) and returns it.
        std::function<Packages()> reload;
        // The user's themes/ folder, where copies are written.
        std::filesystem::path themes_dir;
        // Opening-time layer recovery, already worded (LayerRecoveryNote); empty when none.
        QString recovery_note;
        // Opens a folder; QDesktopServices::openUrl when empty.
        std::function<bool(const QUrl&)> open_url;
    };

    AppearancePicker(Context context, QWidget* parent = nullptr);
    // A preview still on when the picker goes (the dialog closed without OK/Apply) is cancelled.
    ~AppearancePicker() override;

    // The line the tab shows after an opening-time recovery: the package, why (the catalog's reason
    // for leaving it out when it has one, else the host's) and that Classic is used.
    [[nodiscard]] static QString LayerRecoveryNote(const ApplyProblem& problem,
                                                   const std::vector<PackageProblem>& skipped);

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
    // The Preview button: applies the picked choice without saving; returns why it failed.
    std::optional<QString> Preview();
    [[nodiscard]] bool IsPreviewing() const {
        return previewing;
    }

protected:
    void changeEvent(QEvent* event) override;

private:
    struct Row {
        bool library = false;
        QLabel* label = nullptr;
        QComboBox* package = nullptr;
        QWidget* actions = nullptr; // the row under the combo with the two buttons
        QPushButton* copy = nullptr;
        QPushButton* open_folder = nullptr;
        // Group ID -> its combo, in the package's order.
        std::vector<std::pair<std::string, QComboBox*>> groups;
    };

    void FillPackages(Row& row, const std::string& selected);
    void RebuildGroups(Row& row);
    const Layer* LayerOf(const Row& row, const std::string& package_id) const;
    // The choice with every declared group present (defaults filled) and unknown groups dropped.
    ThemeChoice Normalized(ThemeChoice choice) const;
    void Retranslate();
    void UpdateButtons(Row& row);
    void CreateCopy(Row& row);
    void OpenFolder(const Row& row);
    void ShowStatus(const QString& text);

    std::vector<Manifest> packages;
    std::map<std::string, std::filesystem::path> external_roots;
    Context context;
    ThemeChoice applied;
    bool previewing = false;
    QFormLayout* form = nullptr;
    QPushButton* preview_button = nullptr;
    QLabel* status = nullptr;
    QLabel* recovery = nullptr;
    Row ui_row;
    Row library_row;
};

} // namespace DesktopTheme
