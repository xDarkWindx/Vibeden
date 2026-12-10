// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/theme_host.h"

#include <algorithm>

#include <functional>

#include <QAbstractItemView>
#include <QActionGroup>
#include <QMenu>
#include <QToolButton>
#include <QApplication>
#include <QBoxLayout>
#include <QFrame>
#include <QVBoxLayout>
#include <QIcon>
#include <QPixmap>
#include <QSizePolicy>
#include <QTimer>
#include <QWidget>

#include "common/logging.h"
#include "qt_common/config/uisettings.h"
#include "yuzu/game/game_list.h"
#include "yuzu/theme/commands.h"
#include "yuzu/theme/controller_router.h"
#include "yuzu/theme/host.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/panel.h"
#include "yuzu/theme/style_apply.h"

namespace DesktopTheme {
namespace {

Settings::GameListMode ModeFor(View view) {
    switch (view) {
    case View::Tree:
        return Settings::GameListMode::TreeView;
    case View::Carousel:
        return Settings::GameListMode::CarouselView;
    case View::Grid:
    case View::List:
        break;
    }
    return Settings::GameListMode::GridView;
}

} // namespace

ThemeHost::ThemeHost(GameList& library_, QBoxLayout& ui_layout_, CommandRegistry& commands_,
                     StyleApplier* style_, SettingRegistry* settings_, QObject* parent)
    : QObject(parent), library(library_), ui_layout(ui_layout_), commands(commands_),
      style(style_), setting_registry(settings_) {
    if (style != nullptr) {
        // The window's background is painted on the widget that holds the composition.
        style->SetBackgroundHost(ui_layout.parentWidget());
    }
    if (auto* host = ui_layout.parentWidget()) {
        host->installEventFilter(this);
    }
    library.installEventFilter(this);
    connect(&commands, &CommandRegistry::PanelToggleRequested, this,
            [this](const QString& panel) { ChangePanel(panel.toStdString(), PanelEvent::Toggle); });
    // A package's own button for a variant of its library (8.8 item 2): the same choice as the
    // library's variant menu. The reader checked that the layer has it; a
    // composition built from another package's library logs and keeps the current one.
    connect(&commands, &CommandRegistry::LibraryVariantRequested, this, [this](const QString& variant) {
        const auto* package = Find(current.library_id);
        const std::string name = variant.toStdString();
        if (package == nullptr || !package->library || !package->library->variants.contains(name)) {
            LOG_WARNING(Frontend, "Theme '{}': library variant '{}' is not in this library", current.library_id, name);
            return;
        }
        // From the loop: the button that ran it belongs to the composition the change replaces.
        QTimer::singleShot(0, this, [this, name] {
            SelectLibraryVariant(name);
            // Saved like the player's own pick in Configure > UI (outside a preview, which saves on
            // its own commit).
            if (!preview_active && current.library_variant == name) {
                emit Committed(current);
            }
        });
    });
}

void ThemeHost::SetPanelStates(PanelStates states) {
    panel_states = std::move(states);
    for (const auto& panel : panels) {
        if (panel) {
            panel->SetState(LookupPanelState(panel_states, current.ui_id, panel->Id()));
        }
    }
}

std::vector<ThemeHost::PanelInfo> ThemeHost::Panels() const {
    std::vector<PanelInfo> out;
    for (const auto& panel : panels) {
        if (panel) {
            out.push_back({panel->Id(), panel->Title(), panel->State()});
        }
    }
    return out;
}

std::vector<StatusField> ThemeHost::ShownStatusFields() const {
    std::vector<StatusField> fields;
    for (const auto& leaf : status_leaves) {
        // isVisible: shown on screen, so a folded panel, a hidden layer or a minimized window
        // asks for nothing.
        if (leaf && leaf->isVisible() && std::ranges::find(fields, leaf->Field()) == fields.end()) {
            fields.push_back(leaf->Field());
        }
    }
    return fields;
}

void ThemeHost::SetStatus(const StatusSnapshot& snapshot) {
    last_status = snapshot;
    for (const auto& leaf : status_leaves) {
        if (leaf) {
            leaf->Update(last_status);
        }
    }
}

bool ThemeHost::ChangePanel(std::string_view id, PanelEvent event) {
    const auto it = std::ranges::find_if(
        panels, [id](const QPointer<PanelWidget>& panel) { return panel && panel->Id() == id; });
    if (it == panels.end()) {
        // A breakpoint or a variant without the panel: the command has nothing to act on.
        LOG_WARNING(Frontend, "Theme '{}': panel '{}' is not in the current layout", current.ui_id,
                    std::string(id));
        return false;
    }
    const auto next = NextPanelState((*it)->State(), event);
    (*it)->SetState(next);
    StorePanelState(panel_states, current.ui_id, id, next);
    emit PanelStatesChanged();
    return true;
}

QList<QWidget*> ThemeHost::FocusRegions() const {
    QList<QWidget*> regions;
    if (!ui_root) {
        return regions;
    }
    // Depth first in layout order. The action buttons of the theme, the collection's view and the
    // search field are regions; their own children are not.
    const std::function<void(QWidget*)> walk = [&](QWidget* widget) {
        for (auto* child : widget->children()) {
            auto* w = qobject_cast<QWidget*>(child);
            if (w == nullptr || !w->isVisibleTo(ui_root)) {
                continue;
            }
            if (w == library.CollectionPart()) {
                for (auto* view : w->findChildren<QAbstractItemView*>()) {
                    if (view->isVisibleTo(ui_root) && view->isEnabled()) {
                        regions.push_back(view);
                        break;
                    }
                }
            } else if (w == library.SearchPart()) {
                regions.push_back(w);
            } else if (auto* button = qobject_cast<QToolButton*>(w)) {
                if (button->isEnabled() && button->focusPolicy() != Qt::NoFocus) {
                    regions.push_back(button);
                }
            } else {
                walk(w);
            }
        }
    };
    walk(ui_root);
    return regions;
}

void ThemeHost::ShowFilterMenu() {
    // Variants of the library layer, then the filter and order commands (disabled until they exist).
    auto* menu = new QMenu(HostWidget());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("filterMenu"));
    if (const auto* package = Find(current.library_id); package != nullptr && package->library) {
        auto* group = new QActionGroup(menu);
        auto* base = menu->addAction(tr("Default layout"));
        base->setCheckable(true);
        base->setChecked(current.library_variant.empty());
        group->addAction(base);
        connect(base, &QAction::triggered, this, [this] {
            SelectLibraryVariant({});
        });
        for (const auto& [name, layout] : package->library->variants) {
            auto* action = menu->addAction(QString::fromStdString(name));
            action->setCheckable(true);
            action->setChecked(current.library_variant == name);
            group->addAction(action);
            connect(action, &QAction::triggered, this, [this, name] {
                SelectLibraryVariant(name);
                if (!preview_active && current.library_variant == name) {
                    emit Committed(current);
                }
            });
        }
        // The option groups of the library layer, in declared order, one submenu each.
        for (const auto& option : package->library->options) {
            const auto& group_label = option.name.empty() ? option.id : option.name;
            auto* submenu = menu->addMenu(QString::fromStdString(group_label));
            submenu->setObjectName(QStringLiteral("option:%1").arg(QString::fromStdString(option.id)));
            auto* choices = new QActionGroup(submenu);
            const auto selected = current.library_options.find(option.id);
            const std::string active = selected != current.library_options.end()
                                           ? selected->second
                                           : option.default_choice;
            QAction* active_action = nullptr;
            std::vector<std::pair<QAction*, std::string>> created;
            created.reserve(option.choices.size());
            for (const auto& choice : option.choices) {
                const auto& choice_label = choice.name.empty() ? choice.id : choice.name;
                auto* action = submenu->addAction(QString::fromStdString(choice_label));
                action->setCheckable(true);
                action->setChecked(choice.id == active);
                choices->addAction(action);
                if (choice.id == active) {
                    active_action = action;
                }
                created.emplace_back(action, choice.id);
            }
            for (const auto& [action, choice_id] : created) {
                connect(action, &QAction::triggered, this,
                        [this, group_id = option.id, value = choice_id,
                         active_action = QPointer<QAction>(active_action)] {
                            if (!SelectLibraryOption(group_id, value)) {
                                if (active_action) {
                                    // The composition stayed: so does the mark.
                                    active_action->setChecked(true);
                                }
                            } else if (!preview_active) {
                                emit Committed(current);
                            }
                        });
            }
        }
        menu->addSeparator();
    }
    for (const char* id : {"filter-favorites", "sort-title", "sort-playtime"}) {
        if (auto* action = commands.Resolve(id)) {
            menu->addAction(action);
        }
    }
    menu->popup(HostWidget()->mapToGlobal(HostWidget()->rect().center()));
}

void ThemeHost::SelectLibraryVariant(const std::string& variant) {
    auto choice = current;
    choice.library_variant = variant;
    if (const auto problem = Apply(choice, CurrentUiSize(), CurrentLibrarySize())) {
        LOG_ERROR(Frontend, "Theme '{}' variant '{}' not applied: {} {}", problem->package,
                  variant, problem->json_path, problem->message);
        emit VariantApplyFailed(*problem);
    }
}

namespace {

// The first details panel the resolved layout hides (itself or by a hidden ancestor).
const Node* FindHiddenDetails(const Node& node, bool hidden_above) {
    const bool hidden = hidden_above || !node.visible;
    if (node.kind == Kind::Details && hidden) {
        return &node;
    }
    for (const auto& child : node.children) {
        if (const auto* found = FindHiddenDetails(child, hidden)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

bool ThemeHost::DetailsHidden() const {
    return library_node != nullptr && FindHiddenDetails(*library_node, false) != nullptr;
}

void ThemeHost::SetControllerRouter(ControllerRouter* router) {
    controller_router = router;
    for (const auto& bar : hint_bars) {
        if (bar) {
            bar->SetRouter(router);
        }
    }
}

bool ThemeHost::SelectLibraryOption(const std::string& group, const std::string& value) {
    auto choice = current;
    choice.library_options[group] = value;
    if (const auto problem = Apply(choice, CurrentUiSize(), CurrentLibrarySize())) {
        LOG_ERROR(Frontend, "Theme '{}' option '{}={}' not applied: {} {}", problem->package, group,
                  value, problem->json_path, problem->message);
        emit VariantApplyFailed(*problem);
        return false;
    }
    return true;
}

void ThemeHost::ShowMainMenu() {
    auto* menu = new QMenu(HostWidget());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("mainMenu"));
    if (auto* settings = commands.Resolve("settings")) {
        menu->addAction(settings);
    }
    if (DetailsHidden()) {
        // A narrow layout folded the panel away: it stays reachable on demand.
        auto* details = menu->addAction(tr("Details"));
        details->setObjectName(QStringLiteral("showDetails"));
        connect(details, &QAction::triggered, this, &ThemeHost::ShowDetails);
    }
    menu->popup(HostWidget()->mapToGlobal(HostWidget()->rect().center()));
}

QWidget* ThemeHost::ShowDetails() {
    const Node* hidden = library_node != nullptr ? FindHiddenDetails(*library_node, false) : nullptr;
    if (hidden == nullptr) {
        LOG_INFO(Frontend, "Theme details popup ignored: the layout shows its details panel");
        return nullptr;
    }
    Node shown = *hidden;
    shown.visible = true;
    auto built = BuildHost(shown, "$.library.details", commands, {}, library_leaves);
    if (auto* failure = std::get_if<BuildProblem>(&built)) {
        LOG_ERROR(Frontend, "Theme details popup not built: {} {}", failure->json_path,
                  failure->message);
        return nullptr;
    }
    auto& layer = std::get<BuiltLayer>(built);
    auto* popup = new QFrame(HostWidget(), Qt::Popup);
    popup->setObjectName(QStringLiteral("detailsPopup"));
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameShape(QFrame::StyledPanel);
    auto* box = new QVBoxLayout(popup);
    box->addWidget(layer.root);
    const auto entry = library.CurrentEntry();
    for (auto* text : layer.texts) {
        text->Update(entry);
    }
    for (auto* image : layer.images) {
        image->Update(entry);
    }
    popup->resize(std::max(320, layer.root->sizeHint().width()), 360);
    popup->move(HostWidget()->mapToGlobal(HostWidget()->rect().center()) -
                QPoint(popup->width() / 2, popup->height() / 2));
    popup->show();
    return popup;
}

std::optional<ApplyProblem> ThemeHost::Preview(const ThemeChoice& choice, QSize ui_size,
                                               QSize library_size) {
    const bool first = !preview_active;
    const ThemeChoice previous = current;
    auto view = std::make_shared<GameList::ViewState>(library.SaveViewState());
    auto problem = Apply(choice, ui_size, library_size);
    if (problem) {
        return problem; // nothing changed, so a first preview does not start
    }
    if (first) {
        preview_active = true;
        preview_previous = previous;
        preview_view = std::move(view);
    }
    return std::nullopt;
}

void ThemeHost::Cancel() {
    if (!preview_active) {
        return;
    }
    preview_active = false;
    if (const auto problem = Apply(preview_previous, CurrentUiSize(), CurrentLibrarySize())) {
        LOG_ERROR(Frontend, "Theme '{}' not restored after a preview: {} {}", problem->package,
                  problem->json_path, problem->message);
    }
    library.RestoreViewState(*preview_view);
    preview_view.reset();
}

bool ThemeHost::Commit() {
    if (!preview_active) {
        return false;
    }
    preview_active = false;
    preview_view.reset();
    emit Committed(current);
    return true;
}

bool ThemeHost::SetOverlay(const ThemeChoice& choice, bool announce) {
    if (preview_active || applying) {
        LOG_ERROR(Frontend, "Overlay theme '{}' not taken: a theme preview or change is running",
                  choice.overlay_id);
        return false;
    }
    current.overlay_id = choice.overlay_id;
    current.overlay_variant = choice.overlay_variant;
    current.overlay_options = choice.overlay_options;
    if (announce) {
        emit Committed(current);
    }
    return true;
}

void ThemeHost::Reapply() {
    if (applied_ui_key.empty()) {
        return;
    }
    if (const auto problem = Apply(current, CurrentUiSize(), CurrentLibrarySize())) {
        LOG_ERROR(Frontend, "Theme '{}' not reapplied: {} {}", problem->package, problem->json_path,
                  problem->message);
    }
}

bool ThemeHost::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::LanguageChange && watched == ui_layout.parentWidget() &&
        !reapply_queued) {
        // Every widget gets the event; the actions are retranslated by then, so rebuild from the loop.
        reapply_queued = true;
        QTimer::singleShot(0, this, [this] {
            reapply_queued = false;
            Reapply();
        });
    }
    if (event->type() == QEvent::Resize &&
        (watched == ui_layout.parentWidget() || watched == &library)) {
        OnResized();
    }
    return QObject::eventFilter(watched, event);
}

QSize ThemeHost::CurrentUiSize() const {
    if (auto* host = ui_layout.parentWidget(); host != nullptr && !host->size().isEmpty()) {
        return host->size();
    }
    return HostWidget()->size();
}

QSize ThemeHost::CurrentLibrarySize() const {
    if (!library.size().isEmpty()) {
        return library.size();
    }
    return CurrentUiSize();
}

void ThemeHost::OnResized() {
    if (applying || applied_ui_key.empty()) {
        return;
    }
    // Compare the resolution keys each layer's real size selects, so a drag rebuilds once
    // per breakpoint crossed (width or aspect) and not once per pixel.
    const auto* ui_package = Find(current.ui_id);
    const auto* library_package = Find(current.library_id);
    if (ui_package == nullptr || library_package == nullptr || !ui_package->ui ||
        !library_package->library) {
        return;
    }
    const QSize ui_size = CurrentUiSize();
    const QSize lib_size = CurrentLibrarySize();
    const auto ui_res = ResolveLayout(*ui_package->ui, current.ui_variant, current.ui_options,
                                      ui_size.width(), ui_size.height(), false);
    const auto lib_res = ResolveLayout(*library_package->library, current.library_variant,
                                       current.library_options, lib_size.width(), lib_size.height(), false);
    if (ui_res.error) {
        LOG_ERROR(Frontend, "Theme '{}' not rebuilt for UI size {}x{}: {} {}", current.ui_id,
                  ui_size.width(), ui_size.height(), ui_res.error->path, ui_res.error->message);
        emit ResizeApplyFailed(
            ApplyProblem{current.ui_id, ui_res.error->path, ui_res.error->message});
        return;
    }
    if (lib_res.error) {
        LOG_ERROR(Frontend, "Theme '{}' not rebuilt for library size {}x{}: {} {}",
                  current.library_id, lib_size.width(), lib_size.height(), lib_res.error->path,
                  lib_res.error->message);
        emit ResizeApplyFailed(
            ApplyProblem{current.library_id, lib_res.error->path, lib_res.error->message});
        return;
    }
    if (ui_res.key == applied_ui_key && lib_res.key == applied_library_key) {
        CheckCompression();
        return;
    }
    if (const auto problem = Apply(current, ui_size, lib_size)) {
        LOG_ERROR(Frontend, "Theme '{}' not rebuilt for size {}x{}: {} {}", problem->package,
                  lib_size.width(), lib_size.height(), problem->json_path, problem->message);
        emit ResizeApplyFailed(*problem);
    }
}

void ThemeHost::CheckCompression() {
    for (const auto& node : sized_nodes) {
        auto* widget = node.sized.widget.data();
        if (widget == nullptr || !widget->isVisible()) {
            continue;
        }
        const auto& min = node.sized.min_size;
        const bool compressed = (min[0] > 0 && widget->width() < min[0]) ||
                                (min[1] > 0 && widget->height() < min[1]);
        if (!compressed) {
            continue;
        }
        // Once per resolved combination and declared size, so a drag does not log every pixel.
        const auto key = *node.resolution_key + "|" + node.sized.json_path + "|" +
                         std::to_string(min[0]) + "x" + std::to_string(min[1]);
        if (!compression_logged.insert(key).second) {
            continue;
        }
        ++compression_warnings;
        LOG_WARNING(Frontend, "Theme layout {} compressed to {}x{} below its minSize {}x{} ({})",
                    node.sized.json_path, widget->width(), widget->height(), min[0], min[1],
                    *node.resolution_key);
    }
}

ThemeHost::~ThemeHost() = default;

void ThemeHost::SetPackages(std::vector<Manifest> list,
                            std::map<std::string, ResourceMap> resource_index,
                            std::map<std::string, std::size_t, std::less<>> counts) {
    packages = std::move(list);
    library_node = nullptr; // it pointed into the old catalog
    // The keys from the old catalog are invalid; the next Apply sets them again.
    applied_ui_key.clear();
    applied_library_key.clear();
    resources = std::move(resource_index);
    warning_counts = std::move(counts);
}

namespace {

// Decodes the style icons of one layer from the validated resource map. A file that fails to decode
// despite validation (a missing svg plugin, say) is logged and left out; the button keeps its text.
IconMap LoadIcons(const ResolvedStyleKeys& resolved, const std::string& package,
                  const ResourceMap* files) {
    IconMap icons;
    for (const auto& [command, rel] : resolved.style.icons) {
        const auto key_it = resolved.icon_keys.find(command);
        const std::string key =
            key_it != resolved.icon_keys.end() ? key_it->second : std::string{};
        const auto file =
            (files != nullptr && !key.empty()) ? files->find(key) : ResourceMap::const_iterator{};
        if (files == nullptr || key.empty() || file == files->end()) {
            LOG_WARNING(Frontend, "Theme '{}' icon {} ({}) has no validated file, not loaded",
                        package, key, rel);
            continue;
        }
        std::string error;
        const QImage image = ReadPackageImage(file->second, error);
        if (image.isNull()) {
            LOG_WARNING(Frontend, "Theme '{}' icon {} could not be read: {}", package, key, error);
            continue;
        }
        icons.emplace(command, QIcon(QPixmap::fromImage(image)));
    }
    return icons;
}

} // namespace

const Manifest* ThemeHost::Find(const std::string& id) const {
    const auto it = std::ranges::find(packages, id, &Manifest::id);
    return it == packages.end() ? nullptr : &*it;
}

QWidget* ThemeHost::HostWidget() const {
    return ui_root ? ui_root.data() : static_cast<QWidget*>(&library);
}

std::optional<ApplyProblem> ThemeHost::Apply(const ThemeChoice& choice, QSize ui_size,
                                             QSize library_size) {
    if (applying) {
        return ApplyProblem{choice.ui_id, "$", "A theme change is already in progress"};
    }
    applying = true;
    struct Reset {
        bool& flag;
        ~Reset() {
            flag = false;
        }
    } reset{applying};

    const auto problem = [](const std::string& package, std::string path, std::string message) {
        return ApplyProblem{package, std::move(path), std::move(message)};
    };

    // 1. Resolve both layers from the catalog; nothing live is touched yet.
    const auto* ui_package = Find(choice.ui_id);
    if (ui_package == nullptr) {
        return problem(choice.ui_id, "$", "Theme package is not available");
    }
    if (!ui_package->ui) {
        return problem(choice.ui_id, "$.ui", "Package has no UI layer");
    }
    const auto* library_package = Find(choice.library_id);
    if (library_package == nullptr) {
        return problem(choice.library_id, "$", "Theme package is not available");
    }
    if (!library_package->library) {
        return problem(choice.library_id, "$.library", "Package has no library layer");
    }
    const auto ui_style_keys =
        ResolveLayerStyleWithKeys(*ui_package->ui, "$.ui", choice.ui_options);
    const auto library_style_keys =
        ResolveLayerStyleWithKeys(*library_package->library, "$.library", choice.library_options);
    const auto& ui_style = ui_style_keys.style;
    const auto& library_style = library_style_keys.style;
    if (const auto wanted = ui_style.widget_style;
        wanted && style != nullptr && !style->HasWidgetStyle(*wanted)) {
        // An unavailable Qt style is a package error, not a silent fallback: the layer stays as it was.
        return problem(choice.ui_id, "$.ui.style.widgetStyle",
                       "The widget style is not available in this Qt build");
    }
    const auto report_clamps = [](const std::string& package, const ResolvedLayout& resolved) {
        for (const auto& warning : resolved.warnings) {
            LOG_WARNING(Frontend, "Theme '{}' {} clamped {} -> {}: {}", package,
                        warning.json_path, warning.raw_value, warning.used_value, warning.message);
        }
    };
    const auto ui_res = ResolveLayout(*ui_package->ui, choice.ui_variant, choice.ui_options,
                                      ui_size.width(), ui_size.height());
    report_clamps(choice.ui_id, ui_res);
    if (ui_res.error) {
        return problem(choice.ui_id, ui_res.error->path, ui_res.error->message);
    }
    if (ui_res.node == nullptr) {
        return problem(choice.ui_id, "$.ui.variants." + choice.ui_variant,
                       "Unknown variant or layer without a layout");
    }
    const auto library_res =
        ResolveLayout(*library_package->library, choice.library_variant, choice.library_options,
                      library_size.width(), library_size.height());
    report_clamps(choice.library_id, library_res);
    if (library_res.error) {
        return problem(choice.library_id, library_res.error->path, library_res.error->message);
    }
    if (library_res.node == nullptr) {
        return problem(choice.library_id, "$.library.variants." + choice.library_variant,
                       "Unknown variant or layer without a layout");
    }
    for (const auto& msg : ui_res.fallback_logs) {
        LOG_WARNING(Frontend, "Theme '{}': {}", choice.ui_id, msg);
    }
    for (const auto& msg : library_res.fallback_logs) {
        LOG_WARNING(Frontend, "Theme '{}': {}", choice.library_id, msg);
    }

    // 2. Build both trees hidden. A failure in either discards both.
    const auto ui_files = resources.find(choice.ui_id);
    const auto library_files = resources.find(choice.library_id);
    const auto ui_icons = LoadIcons(ui_style_keys, choice.ui_id,
                                    ui_files != resources.end() ? &ui_files->second : nullptr);
    const auto library_icons = LoadIcons(
        library_style_keys, choice.library_id,
        library_files != resources.end() ? &library_files->second : nullptr);
    // Image leaves of the library layer: the library's media provider, the package's validated files,
    // and the layer's accent rule (accentFrom: cover keeps AA contrast with the layer's text).
    LeafContext leaf_context;
    leaf_context.media = library.Media();
    if (library_files != resources.end()) {
        leaf_context.resources = library_files->second;
    }
    leaf_context.accent_from_cover = library_style.accent_from.has_value();
    const auto library_resolved =
        ResolveStyle(library_style, style != nullptr ? style->Base() : StyleBase{});
    const auto qcolor = [](Rgba c) { return QColor(c.r, c.g, c.b, c.a); };
    leaf_context.text = qcolor(library_resolved.text);
    leaf_context.accent = qcolor(library_resolved.accent);
    // The library's look fonts (texts and row fields, 8.8 item 1), registered like the UI layer's.
    LookFonts library_fonts;
    if (library_files != resources.end()) {
        library_fonts.Register(*library_res.node, "$.library.layout", library_files->second, choice.library_id);
        leaf_context.look_families = library_fonts.Families();
    }
    // The UI layer's leaves read the package's files (a panel's frame), the library's media
    // provider (for idle metadata previews in UI panels) and the window's setting registry (8.20).
    LeafContext ui_leaves;
    ui_leaves.media = library.Media();
    ui_leaves.settings = setting_registry;
    const auto ui_resolved =
        ResolveStyle(ui_style, style != nullptr ? style->Base() : StyleBase{});
    ui_leaves.text = qcolor(ui_resolved.text);
    ui_leaves.accent = qcolor(ui_resolved.accent);
    // The looks' font files, registered for this composition; released with it if it does not build.
    LookFonts ui_fonts;
    if (ui_files != resources.end()) {
        ui_leaves.resources = ui_files->second;
        ui_fonts.Register(*ui_res.node, "$.ui.layout", ui_files->second, choice.ui_id);
        ui_leaves.look_families = ui_fonts.Families();
    }
    std::optional<SettingsLook> next_settings;
    if (const auto& spec = ui_package->ui->settings) {
        static_assert(std::tuple_size_v<decltype(SettingsLook::categories)> == SettingsCategoryIds.size());
        std::vector<std::string> settings_notes;
        const auto icon = [&](const std::string& relative, const std::string& where) {
            return relative.empty()
                       ? QIcon{}
                       : QIcon(QPixmap::fromImage(LookImage(relative, ui_leaves, where, settings_notes)));
        };
        SettingsLook look;
        look.cover = spec->cover;
        look.sidebar_width = spec->sidebar_width;
        look.title = QString::fromStdString(spec->title);
        look.back = !spec->back_label.empty() || !spec->back_icon.empty();
        look.back_label = QString::fromStdString(spec->back_label);
        look.back_icon = icon(spec->back_icon, "$.ui.settings.back.icon");
        look.search = spec->search;
        look.search_placeholder = QString::fromStdString(spec->search_placeholder);
        look.search_icon = icon(spec->search_icon, "$.ui.settings.search.icon");
        for (std::size_t i = 0; i < SettingsCategoryIds.size(); ++i) {
            const auto found = spec->categories.find(SettingsCategoryIds[i]);
            if (found == spec->categories.end()) {
                continue;
            }
            const auto where = "$.ui.settings.categories." + std::string(SettingsCategoryIds[i]);
            look.categories[i] = {QString::fromStdString(found->second.label),
                                  QString::fromStdString(found->second.subtitle),
                                  icon(found->second.icon, where + ".icon")};
        }
        for (const auto& note : settings_notes) {
            LOG_WARNING(Frontend, "Theme '{}' {}", choice.ui_id, note);
        }
        next_settings = std::move(look);
    }
    auto ui_built = BuildHost(*ui_res.node, "$.ui.layout", commands, ui_icons, ui_leaves);
    if (auto* failure = std::get_if<BuildProblem>(&ui_built)) {
        return problem(choice.ui_id, failure->json_path, failure->message);
    }
    auto library_built =
        BuildHost(*library_res.node, "$.library.layout", commands, library_icons, leaf_context);
    if (auto* failure = std::get_if<BuildProblem>(&library_built)) {
        delete std::get<BuiltLayer>(ui_built).root;
        return problem(choice.library_id, failure->json_path, failure->message);
    }
    auto& ui_layer = std::get<BuiltLayer>(ui_built);
    auto& library_layer = std::get<BuiltLayer>(library_built);
    if (ui_layer.library_slot == nullptr || library_layer.collection_slot == nullptr) {
        delete ui_layer.root;
        delete library_layer.root;
        return problem(choice.ui_id, "$", "The layers lack the library host or the collection");
    }

    // 3. Commit: only moves and parenting from here, none of which can fail.
    // The surface may be hidden on purpose (placeholder shown, game in the single window): a swap
    // must not bring it back.
    const bool was_hidden = HostWidget()->isHidden();
    QPointer<QWidget> focus = QApplication::focusWidget();
    if (focus && !library.isAncestorOf(focus)) {
        focus = nullptr;
    }
    const bool had_focus = focus != nullptr;
    const auto in_part = [&](QWidget* part) {
        return focus && (focus == part || part->isAncestorOf(focus));
    };
    if (focus && !in_part(library.CollectionPart()) && !in_part(library.SearchPart())) {
        // The focus was in a widget of the old composition (a details panel a breakpoint folded,
        // its play button): that widget dies with it, so the collection takes the focus.
        focus = nullptr;
    }
    const int index = ui_root ? ui_layout.indexOf(ui_root.data()) : ui_layout.indexOf(&library);

    library_layer.collection_slot->layout()->addWidget(library.CollectionPart());
    if (library_layer.search_slot != nullptr) {
        library_layer.search_slot->layout()->addWidget(library.SearchPart());
    }
    if (library_layer.search_slot == nullptr) {
        // Keep the field alive outside the old composition, which is about to be disposed of.
        library.SearchPart()->setParent(&library);
    }
    library.SetSearchPlaced(library_layer.search_slot != nullptr);
    if (const Node* search = library_layer.search_node;
        search != nullptr && (!search->placeholder.empty() || !search->icon.empty() || search->shortcut_hint)) {
        QIcon icon;
        if (!search->icon.empty()) {
            std::vector<std::string> notes;
            const QImage image = LookImage(search->icon, leaf_context, "$.library.layout search.icon", notes);
            for (const auto& note : notes) {
                LOG_WARNING(Frontend, "Theme '{}': {}", choice.library_id, note);
            }
            if (!image.isNull()) {
                icon = QIcon(QPixmap::fromImage(image));
            }
        }
        library.SetSearchLook(QString::fromStdString(search->placeholder), icon, search->shortcut_hint);
    } else {
        library.ResetSearchLook();
    }
    QWidget* previous_library_root = library.SetComposition(library_layer.root);
    const auto view = library_layer.collection_view;
    GameList::CollectionSpec collection;
    collection.mode = view ? std::optional{ModeFor(*view)} : std::nullopt;
    collection.text_list = view == View::List;
    if (const auto* node = library_layer.collection_node) {
        collection.carousel = {node->focus_anchor, node->neighbor_scale, node->overlap,
                               node->visible_neighbors, node->tilt, node->tilt_step};
        auto& card = collection.style;
        card.fields = node->row_fields;
        for (const auto& field : node->row_fields) {
            FieldLook look;
            if (field.look) {
                look.family = LookFamily(*field.look, leaf_context);
                look.point_size = field.look->size;
                look.color = LookColor(field.look->color);
            }
            card.field_looks.push_back(std::move(look));
        }
        card.card_rows = node->card_rows;
        card.art_radius = node->art_radius;
        if (node->card_look) {
            const auto& spec = *node->card_look;
            CardLook look;
            const auto color = [](const std::optional<std::string>& hex) {
                return LookColor(hex).value_or(QColor(Qt::transparent));
            };
            look.fill = color(spec.fill);
            look.hover_fill = color(spec.hover_fill);
            look.selected_fill = color(spec.selected_fill);
            look.ring = color(spec.ring);
            look.glow = color(spec.glow);
            look.ring_width = spec.ring_width;
            look.padding = spec.padding;
            card.look = look;
        }
        card.card_size = node->card_size;
        card.surface = qcolor(library_resolved.surface_alt);
        card.border = qcolor(library_resolved.border);
        card.text = qcolor(library_resolved.text);
        card.text_muted = qcolor(library_resolved.text_muted);
        card.accent = qcolor(library_resolved.accent);
        card.radius = library_resolved.radius;
        card.glow = library_style.focus_glow.value_or(0);
        if (library_style.accent_gradient) {
            const auto first = ParseHex((*library_style.accent_gradient)[0]);
            const auto second = ParseHex((*library_style.accent_gradient)[1]);
            if (first && second) {
                card.gradient = std::array<QColor, 2>{qcolor(*first), qcolor(*second)};
                const std::array<Rgba, 2> on{library_resolved.text, library_resolved.surface_alt};
                card.on_gradient = qcolor(BestOnGradient(*first, *second, on));
            }
        }
        if (library_style.frame && library_files != resources.end()) {
            // The cards cut the same validated frame image the widgets get through the sheet.
            if (const auto file = library_files->second.find(library_style_keys.frame_key);
                file != library_files->second.end()) {
                std::string error;
                card.frame = ReadPackageImage(file->second, error);
                if (card.frame.isNull()) {
                    LOG_WARNING(Frontend, "Theme '{}' card frame not read: {}", choice.library_id,
                                error);
                }
                card.slice = library_style.frame->slice;
            }
        }
    }
    library.SetCollection(std::move(collection));

    ui_layer.root->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui_layer.library_slot->layout()->addWidget(&library);
    ui_layout.insertWidget(index < 0 ? 0 : index, ui_layer.root);
    if (ui_root) {
        ui_layout.removeWidget(ui_root.data());
        ui_root->deleteLater();
    }
    ui_root = ui_layer.root;
    if (previous_library_root != nullptr) {
        // Hidden at once: until the deferred delete it is still a child of the list.
        previous_library_root->hide();
        previous_library_root->deleteLater();
    }
    // The list sat directly in the window on the first swap, where hiding the surface hid the list
    // itself; from now on the surface root carries that state, so the list must not stay hidden.
    library.show();
    ui_root->setVisible(!was_hidden);
    const QPointer<QWidget> old_game_slot = game_slot;
    const QPointer<QWidget> old_overlay_slot = overlay_slot;
    game_slot = ui_layer.game_slot;
    overlay_slot = ui_layer.overlay_slot;
    run_visible = std::move(ui_layer.run_visible);
    ApplyRunVisibility(run_visible, game_running);
    // Panels take the player's saved state for this package; their buttons go through the same
    // command and state as `panel-toggle` and the menu.
    panels.clear();
    for (auto* panel : ui_layer.panels) {
        panel->SetState(LookupPanelState(panel_states, choice.ui_id, panel->Id()));
        connect(panel, &PanelWidget::CollapseClicked, this, [this, id = panel->Id()] {
            if (auto* action = commands.Resolve(std::string(PanelTogglePrefix) + id)) {
                action->trigger();
            } else {
                ChangePanel(id, PanelEvent::Toggle);
            }
        });
        connect(panel, &PanelWidget::CloseClicked, this,
                [this, id = panel->Id()] { ChangePanel(id, PanelEvent::Close); });
        panels.emplace_back(panel);
    }
    status_leaves.clear();
    for (auto* leaf : ui_layer.statuses) {
        leaf->Update(last_status);
        status_leaves.emplace_back(leaf);
    }

    // Reparented widgets are shown again from the event loop, so focus is restored after that: the
    // focused widget if it is still shown, else the collection's visible view.
    QTimer::singleShot(0, this, [this, focus, had_focus] {
        if (!had_focus) {
            return; // the library did not own the focus: leave it where it was
        }
        if (focus && focus->isVisible()) {
            focus->setFocus();
            return;
        }
        for (auto* view : library.CollectionPart()->findChildren<QAbstractItemView*>()) {
            if (view->isVisible()) {
                view->setFocus();
                return;
            }
        }
    });

    if (style != nullptr) {
        // Resolved once per swap. A layer that declares no look puts the application's own styling back.
        const auto resolve = [&](const Style& declared) -> std::optional<ResolvedStyle> {
            if (!DeclaresLook(declared)) {
                return std::nullopt;
            }
            return ResolveStyle(declared, style->Base());
        };
        // Files of one layer, only from the validated resource map.
        const auto files_of = [&](const std::string& package, const ResolvedStyleKeys& resolved) {
            StyleFiles files;
            const auto map = resources.find(package);
            if (map == resources.end()) {
                return files;
            }
            const auto find = [&](const std::string& key) -> std::optional<std::filesystem::path> {
                if (key.empty()) {
                    return std::nullopt;
                }
                const auto file = map->second.find(key);
                return file == map->second.end() ? std::nullopt
                                                 : std::optional<std::filesystem::path>(file->second);
            };
            files.font = find(resolved.font_key);
            if (resolved.style.background) {
                files.background = find(resolved.background_key);
            }
            if (resolved.style.frame) {
                files.frame = find(resolved.frame_key);
            }
            if (!resolved.style.sheet.empty()) {
                files.sheet = find(resolved.sheet_key);
                files.sheet_tokens = resolved.style.sheet_tokens;
                for (const auto& [key, path] : map->second) {
                    if (key.starts_with("package:")) {
                        files.sheet_images.emplace(key, path);
                    }
                }
            }
            return files;
        };
        style->ApplyUi(resolve(ui_style), files_of(choice.ui_id, ui_style_keys));
        // The icon set is the UI layer's too, apart from its colors: "system" keeps the system
        // palette and still names its icons.
        StyleApplier::ApplyIconSet(ui_style.icon_set.value_or(DefaultIconSet));
        style->ApplyLibrary(library_layer.root, resolve(library_style),
                            files_of(choice.library_id, library_style_keys));
    }

    current = choice;
    // The previous composition's look fonts go now; its widgets are already hidden for deletion.
    look_fonts = std::move(ui_fonts);
    library_look_fonts = std::move(library_fonts);
    native_status_bar = ui_package->ui->native_status_bar;
    native_menu_bar = ui_package->ui->native_menu_bar;
    native_frame = ui_package->ui->native_frame;
    settings_look = std::move(next_settings);
    applied_ui_key = ui_res.key;
    applied_library_key = library_res.key;
    library_node = library_res.node;
    library_leaves = std::move(leaf_context);
    ++applied_count;

    // The presentation leaves in both UI and library layers follow the selection; each connection dies with its leaf.
    const auto entry = library.CurrentEntry();
    for (const auto* layer : {&ui_layer, &library_layer}) {
        for (auto* text : layer->texts) {
            connect(&library, &GameList::SelectedEntryChanged, text,
                    [text](const EntrySnapshot& e) { text->Update(e); });
            text->Update(entry);
        }
        for (auto* image : layer->images) {
            connect(&library, &GameList::SelectedEntryChanged, image,
                    [image](const EntrySnapshot& e) { image->Update(e); });
            image->Update(entry);
        }
    }
    hint_bars.clear();
    for (const auto* layer : {&ui_layer, &library_layer}) {
        for (auto* bar : layer->hints) {
            bar->SetRouter(controller_router);
            hint_bars.emplace_back(bar);
        }
    }
    sized_nodes.clear();
    for (auto& sized : ui_layer.sized) {
        sized_nodes.push_back({std::move(sized), &applied_ui_key});
    }
    for (auto& sized : library_layer.sized) {
        sized_nodes.push_back({std::move(sized), &applied_library_key});
    }
    if (!sized_nodes.empty()) {
        // After the event loop has laid the new composition out.
        QTimer::singleShot(0, this, [this] { CheckCompression(); });
    }
    for (const auto* layer : {&ui_layer, &library_layer}) {
        for (const auto& note : layer->notes) {
            LOG_WARNING(Frontend, "Theme '{}' {}", layer == &ui_layer ? choice.ui_id : choice.library_id,
                        note);
        }
    }
    // The owner moves its game and overlay into the new slots now; whatever it left in the old ones
    // would die with the old composition, so it is taken out, hidden and logged instead.
    emit CompositionSwapped();
    for (const auto& old_slot : {old_game_slot, old_overlay_slot}) {
        if (!old_slot) {
            continue;
        }
        for (auto* guest : old_slot->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
            LOG_ERROR(Frontend, "Theme swap left '{}' in the old {} slot; kept hidden outside it",
                      guest->objectName().toStdString(), old_slot->objectName().toStdString());
            old_slot->layout()->removeWidget(guest);
            guest->hide();
            guest->setParent(ui_layout.parentWidget());
        }
    }
    return std::nullopt;
}

void ThemeHost::SetGameRunning(bool running) {
    game_running = running;
    ApplyRunVisibility(run_visible, running);
}

std::optional<ApplyProblem> ThemeHost::ApplyWithLayerRecovery(const ThemeChoice& choice,
                                                              QSize ui_size, QSize library_size) {
    layer_recovery.reset();
    auto problem = Apply(choice, ui_size, library_size);
    if (!problem) {
        return std::nullopt;
    }
    LOG_ERROR(Frontend, "Theme '{}' failed ({} {}): attempting per-layer recovery",
              problem->package, problem->json_path, problem->message);
    const ApplyProblem original = *problem;
    // Every successful fallback below records what it recovered from, for the settings to show.
    const auto recovered_from = [&]() -> std::optional<ApplyProblem> {
        layer_recovery = original;
        return std::nullopt;
    };

    ThemeChoice recovered = choice;
    const bool ui_failed = problem->json_path.starts_with("$.ui") ||
                           (problem->package == choice.ui_id && choice.ui_id != choice.library_id);
    if (ui_failed) {
        recovered.ui_id = "classic";
        recovered.ui_variant.clear();
        recovered.ui_options.clear();
        if (recovered != choice) {
            auto retry = Apply(recovered, ui_size, library_size);
            if (!retry) {
                return recovered_from();
            }
            problem = std::move(retry);
        }
    }

    if (recovered.library_id != "classic" || !recovered.library_variant.empty() ||
        !recovered.library_options.empty()) {
        ThemeChoice lib_recovered = recovered;
        lib_recovered.library_id = "classic";
        lib_recovered.library_variant.clear();
        lib_recovered.library_options.clear();
        auto retry = Apply(lib_recovered, ui_size, library_size);
        if (!retry) {
            return recovered_from();
        }
        problem = std::move(retry);
    }

    if (recovered.ui_id != "classic" || !recovered.ui_variant.empty() ||
        !recovered.ui_options.empty()) {
        if (auto retry = Apply(ThemeChoice{}, ui_size, library_size); !retry) {
            return recovered_from();
        } else {
            problem = std::move(retry);
        }
    }
    return problem;
}

std::optional<ApplyProblem> ThemeHost::ReloadTransactional(
    std::vector<Manifest> list, std::map<std::string, ResourceMap> resource_index,
    std::map<std::string, std::size_t, std::less<>> counts, const ThemeChoice& choice,
    QSize ui_size, QSize library_size) {
    auto old_packages = std::move(packages);
    auto old_resources = std::move(resources);
    auto old_warnings = std::move(warning_counts);
    auto old_ui_key = applied_ui_key;
    auto old_library_key = applied_library_key;
    // Moving the vector keeps its buffer, so the node stays valid if the old catalog comes back.
    const auto* old_library_node = library_node;
    auto old_library_leaves = library_leaves;

    SetPackages(std::move(list), std::move(resource_index), std::move(counts));
    auto problem = Apply(choice, ui_size, library_size);
    if (problem) {
        packages = std::move(old_packages);
        resources = std::move(old_resources);
        warning_counts = std::move(old_warnings);
        applied_ui_key = std::move(old_ui_key);
        applied_library_key = std::move(old_library_key);
        library_node = old_library_node;
        library_leaves = std::move(old_library_leaves);
        return problem;
    }
    return std::nullopt;
}

} // namespace DesktopTheme
