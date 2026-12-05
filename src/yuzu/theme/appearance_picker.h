// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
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

class QCheckBox;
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

// The theme part of Configure -> UI: "Interface theme", "Library theme" and "Overlay theme", each a
// combo of the packages that have that layer, followed by one combo per option group of the chosen
// package (the group's name, its choices' names), rebuilt when the package changes. Library variants
// stay with the game list mode and the filter menu, and overlay variants with the Themes menu, so a
// package keeps its variant only while it stays chosen.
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
        // Every combo change: preview and commit (saved). On failure the host is back on the saved
        // choice. OK and Cancel of the dialog do not touch the theme: Cancel does not revert one
        // already applied.
        ApplyFn apply;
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
    // Run on every combo change: nothing happens when the picked choice equals the applied one
    // (omitted options count as their group's default); a failure puts the combos back on the
    // applied choice and returns the problem (the change itself shows it in the status line).
    std::optional<QString> Apply();

protected:
    void changeEvent(QEvent* event) override;

private:
    enum class Which { Ui, Library, Overlay };
    // A layer's option groups as the rows show them: IDs and labels only.
    struct GroupView {
        std::string id;
        std::string name;
        std::string default_choice;
        std::vector<std::pair<std::string, std::string>> choices; // ID, label
    };

    struct Row {
        Which which = Which::Ui;
        QWidget* divider = nullptr;
        QLabel* label = nullptr;
        QComboBox* package = nullptr;
        QWidget* actions = nullptr; // the row under the combo with the two buttons
        QPushButton* copy = nullptr;
        QPushButton* open_folder = nullptr;
        // Group ID -> its combo, in the package's order.
        std::vector<std::pair<std::string, QComboBox*>> groups;
    };

    void FillPackages(Row& row, const std::string& selected);
    void FillUnified();
    void ApplyUnified(const std::string& package_id);
    void SyncRowVisibility();
    void SyncOptionAcrossLayers(const Row& source, const std::string& group_id,
                                const std::string& option_id);
    [[nodiscard]] bool IsMixed() const;
    void RebuildGroups(Row& row);
    // Nullopt when the package does not declare the row's layer.
    std::optional<std::vector<GroupView>> GroupsOf(const Row& row, const std::string& package_id) const;
    std::array<Row*, 3> Rows() {
        return {&ui_row, &library_row, &overlay_row};
    }
    // The choice with every declared group present (defaults filled) and unknown groups dropped.
    ThemeChoice Normalized(ThemeChoice choice) const;
    void Retranslate();
    void UpdateButtons(Row& row);
    void CreateCopy(Row& row);
    void OpenFolder(const Row& row);
    void ReloadCatalog();
    void ShowStatus(const QString& text, bool is_error = false);
    void ApplyPicked();
    // 8.6 item 5: after the interface combo changed, the chosen package's library and overlay layers
    // (when it has them) are selected in their rows too.
    void TakeJoinedLayers();

    std::vector<Manifest> packages;
    std::map<std::string, std::filesystem::path> external_roots;
    Context context;
    ThemeChoice applied;
    QFormLayout* form = nullptr;
    QLabel* unified_label = nullptr;
    QComboBox* unified_combo = nullptr;
    QCheckBox* customize_layers = nullptr;
    QLabel* status = nullptr;
    QLabel* recovery = nullptr;
    QPushButton* reload_button = nullptr;
    Row ui_row;
    Row library_row;
    Row overlay_row;
};

} // namespace DesktopTheme
