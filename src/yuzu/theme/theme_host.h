// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QSize>

#include <memory>

#include <set>

#include "yuzu/game/game_list.h"
#include "yuzu/theme/host.h"
#include "yuzu/theme/look.h"
#include "yuzu/theme/choice.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"
#include "yuzu/theme/settings_look.h"
#include "yuzu/theme/panel_state.h"
#include "yuzu/theme/status_leaf.h"

class GameList;
class QBoxLayout;
class QWidget;

namespace DesktopTheme {

class CommandRegistry;
class ControllerRouter;
class PanelWidget;
class SettingRegistry;
class StyleApplier;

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
    // `style` (optional) receives the resolved UI and library styles after each successful swap.
    // `settings` is the window's setting registry (8.20 item 6), fixed for the host's life: every
    // composition, preview included, shows the same settings; without it a `setting` leaf or a
    // `settings-menu` item does not build.
    ThemeHost(GameList& library, QBoxLayout& ui_layout, CommandRegistry& commands,
              StyleApplier* style = nullptr, SettingRegistry* settings = nullptr,
              QObject* parent = nullptr);
    ~ThemeHost() override;

    // `resources` holds, per package ID, the validated canonical paths of its local files (package.h);
    // icons are loaded only from there, never from a path composed with the package folder.
    void SetPackages(std::vector<Manifest> packages,
                     std::map<std::string, ResourceMap> resources = {},
                     std::map<std::string, std::size_t, std::less<>> warning_counts = {});

    // Transactional reload: applies `choice` against the new catalog; on failure, restores the
    // previous packages, resources, warning counts, and live composition untouched.
    [[nodiscard]] std::optional<ApplyProblem> ReloadTransactional(
        std::vector<Manifest> packages, std::map<std::string, ResourceMap> resources,
        std::map<std::string, std::size_t, std::less<>> warning_counts, const ThemeChoice& choice,
        QSize ui_size, QSize library_size);

    [[nodiscard]] const std::map<std::string, std::size_t, std::less<>>& WarningCounts() const {
        return warning_counts;
    }
    [[nodiscard]] std::size_t WarningCountFor(std::string_view package_id) const {
        const auto it = warning_counts.find(package_id);
        return it == warning_counts.end() ? 0 : it->second;
    }

    // On success returns nullopt. `ui_size` and `library_size` select width+aspect breakpoints.
    [[nodiscard]] std::optional<ApplyProblem> Apply(const ThemeChoice& choice, QSize ui_size,
                                                    QSize library_size);
    // Opening-time layer recovery (4.0e): falls back only the failing layer to Classic; if both
    // or Classic itself fail, returns the problem so the window keeps its direct GameList.
    [[nodiscard]] std::optional<ApplyProblem> ApplyWithLayerRecovery(const ThemeChoice& choice,
                                                                     QSize ui_size,
                                                                     QSize library_size);
    // The problem the last ApplyWithLayerRecovery recovered from (a layer now on Classic); empty
    // when that call applied the choice as it was, or failed.
    [[nodiscard]] const std::optional<ApplyProblem>& LayerRecovery() const {
        return layer_recovery;
    }

    // The widget that stands for the whole library surface: show or hide it as one.
    [[nodiscard]] QWidget* HostWidget() const;

    // The live composition's gameSurface and overlay slots (6b), null when the layout has none. The
    // owner fills them; on a swap it moves its widgets on CompositionSwapped, before the old ones go.
    [[nodiscard]] QWidget* GameSlot() const {
        return game_slot.data();
    }
    [[nodiscard]] QWidget* OverlaySlot() const {
        return overlay_slot.data();
    }
    // False while the live interface brings its own status bar (8.6 item 4, `nativeStatusBar`).
    [[nodiscard]] bool NativeStatusBar() const {
        return native_status_bar;
    }
    // False while the live interface hides the window's menu bar (`nativeMenuBar`).
    [[nodiscard]] bool NativeMenuBar() const {
        return native_menu_bar;
    }
    // False while the live interface draws the window's own title bar (`nativeFrame`).
    [[nodiscard]] bool NativeFrame() const {
        return native_frame;
    }
    // The live interface's settings window look (`settings`), or none for the stock window.
    [[nodiscard]] const std::optional<SettingsLook>& Settings() const {
        return settings_look;
    }
    // Shows the `visibleWhen` nodes for the run state, now and in every composition built after.
    void SetGameRunning(bool running);
    [[nodiscard]] bool GameRunning() const {
        return game_running;
    }

    // The places the focus can move between (L and R), in layout order: the theme's action buttons,
    // the collection's visible view and the search field.
    [[nodiscard]] QList<QWidget*> FocusRegions() const;
    // Menus the controller opens (minus and plus); they pop up over the library.
    void ShowFilterMenu();
    void ShowMainMenu();
    // The router whose available actions the hint bars of every composition show.
    void SetControllerRouter(ControllerRouter* router);
    // True when the active library layout hides a details panel (a narrow breakpoint, a variant);
    // the main menu then offers it on demand, as a popup over the library (returned, or null).
    [[nodiscard]] bool DetailsHidden() const;
    QWidget* ShowDetails();
    [[nodiscard]] const std::vector<Manifest>& Packages() const {
        return packages;
    }
    // Preview: the same atomic swap, in memory. The first call keeps the choice and the library's
    // view state; Cancel puts both back (and the style with them), Commit keeps the previewed choice
    // and announces it once, for both layers together, so the owner can save it. Nothing is saved
    // by a preview.
    [[nodiscard]] std::optional<ApplyProblem> Preview(const ThemeChoice& choice, QSize ui_size,
                                                      QSize library_size);
    [[nodiscard]] bool IsPreviewing() const {
        return preview_active;
    }
    void Cancel();
    bool Commit();
    // Takes the overlay layer of `choice` (package, variant, options) into the current choice without
    // rebuilding the window, and announces it as Committed when `announce` (an opening-time fallback
    // does not, so the saved choice stays). False, logged, while a preview or an apply is running.
    bool SetOverlay(const ThemeChoice& choice, bool announce);

    // The player's panel states (8.4 item 2), per UI package; set once from the saved setting, and
    // announced by PanelStatesChanged whenever a command, a button or the menu changes one.
    void SetPanelStates(PanelStates states);
    [[nodiscard]] const PanelStates& GetPanelStates() const {
        return panel_states;
    }
    struct PanelInfo {
        std::string id;
        QString title;
        PanelState state{PanelState::Open};
    };
    // The panels of the live composition, in layout order.
    [[nodiscard]] std::vector<PanelInfo> Panels() const;
    // Applies `event` to the panel `id` of the live composition and saves the result; false (logged)
    // when the composition has no such panel.
    bool ChangePanel(std::string_view id, PanelEvent event);

    // The `status` leaves of the live composition (8.4 item 3). The window asks which fields a shown
    // leaf needs, reads only those at the status bar cadence, and hands the snapshot over; a
    // composition built later starts from the last one.
    [[nodiscard]] std::vector<StatusField> ShownStatusFields() const;
    void SetStatus(const StatusSnapshot& snapshot);
    [[nodiscard]] const StatusSnapshot& LastStatus() const {
        return last_status;
    }
    // Font files the live composition's looks registered (8.6 item 1; the library's too, 8.8 item 1),
    // released at the next swap.
    [[nodiscard]] std::size_t LookFontCount() const {
        return look_fonts.Count() + library_look_fonts.Count();
    }
    // The library layer's (texts and row fields, 8.8 item 1).
    [[nodiscard]] const std::map<std::string, QString, std::less<>>& LibraryLookFamilies() const {
        return library_look_fonts.Families();
    }
    [[nodiscard]] const std::map<std::string, QString, std::less<>>& LookFamilies() const {
        return look_fonts.Families();
    }

    // Builds the current choice again with the objects it already has (the collection, its selection
    // and the search text stay): a language change does this so labels and names are the new ones.
    void Reapply();

    // How many compositions were built (a change of width or aspect across a breakpoint builds a new one).
    [[nodiscard]] int AppliedCount() const {
        return applied_count;
    }
    [[nodiscard]] const ThemeChoice& Current() const {
        return current;
    }
    // minSize compressions logged so far (one per resolved combination, node and declared size).
    [[nodiscard]] int CompressionWarnings() const {
        return compression_warnings;
    }

signals:
    void Committed(const DesktopTheme::ThemeChoice& choice);
    // A resize re-resolved the layouts and the new composition failed to build.
    void ResizeApplyFailed(const DesktopTheme::ApplyProblem& problem);
    void VariantApplyFailed(const DesktopTheme::ApplyProblem& problem);
    // A new composition is live (emitted synchronously, the old one still alive): move anything placed
    // in the old slots into GameSlot()/OverlaySlot() or out now. What is left there is rescued, logged.
    void CompositionSwapped();
    // A panel state changed; GetPanelStates() has the new set to save.
    void PanelStatesChanged();

private:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void OnResized();
    void SelectLibraryVariant(const std::string& variant);
    // False (and VariantApplyFailed) when the composition with the choice does not build.
    bool SelectLibraryOption(const std::string& group, const std::string& value);
    void CheckCompression();
    QSize CurrentUiSize() const;
    QSize CurrentLibrarySize() const;
    const Manifest* Find(const std::string& id) const;

    GameList& library;
    QBoxLayout& ui_layout;
    CommandRegistry& commands;
    StyleApplier* style;
    SettingRegistry* const setting_registry;
    std::vector<Manifest> packages;
    std::map<std::string, ResourceMap> resources;
    ThemeChoice current;
    QPointer<QWidget> ui_root;
    bool applying = false;
    bool reapply_queued = false;
    int applied_count = 0;
    bool preview_active = false;
    ThemeChoice preview_previous;
    std::shared_ptr<GameList::ViewState> preview_view;
    // The resolution keys the live composition was built from; a resize rebuilds only when these change.
    std::string applied_ui_key;
    std::string applied_library_key;
    std::map<std::string, std::size_t, std::less<>> warning_counts;
    struct SizedNode {
        BuiltLayer::Sized sized;
        const std::string* resolution_key; // applied_ui_key or applied_library_key
    };
    std::vector<SizedNode> sized_nodes;
    // The resolved library layout of the live composition (owned by the package's layer cache).
    const Node* library_node = nullptr;
    // The leaf context the live library layer was built with; the details popup rebuilds a hidden
    // panel with it, so its images resolve package files and follow accentFrom too (4b-D7).
    LeafContext library_leaves;
    QPointer<ControllerRouter> controller_router;
    std::vector<QPointer<HintsBar>> hint_bars;
    std::set<std::string> compression_logged;
    int compression_warnings = 0;
    std::optional<ApplyProblem> layer_recovery;
    QPointer<QWidget> game_slot;
    QPointer<QWidget> overlay_slot;
    std::vector<BuiltLayer::RunVisible> run_visible;
    bool game_running = false;
    std::vector<QPointer<PanelWidget>> panels;
    PanelStates panel_states;
    std::vector<QPointer<StatusLeaf>> status_leaves;
    StatusSnapshot last_status;
    LookFonts look_fonts;
    LookFonts library_look_fonts;
    bool native_status_bar = true;
    bool native_menu_bar = true;
    bool native_frame = true;
    std::optional<SettingsLook> settings_look;
};

} // namespace DesktopTheme
