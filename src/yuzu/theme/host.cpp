// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/host.h"

#include <algorithm>
#include <set>
#include <string>
#include <type_traits>

#include <QAction>
#include <QBoxLayout>
#include <QCoreApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QSizePolicy>
#include <QWindow>
#include <QStackedLayout>
#include <QToolButton>

#include "yuzu/theme/commands.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/look.h"
#include "yuzu/theme/panel.h"
#include "yuzu/theme/setting_registry.h"
#include "yuzu/theme/status_leaf.h"

namespace DesktopTheme {
namespace {

// `dragWindow`: a press on the container itself (or on a child that ignores it, such as a text)
// moves the window through the platform, so snapping works; a double click maximizes or restores.
class WindowDragFilter final : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* widget = static_cast<QWidget*>(watched);
        QWidget* window = widget->window();
        if (window == nullptr || window->isFullScreen()) {
            return false;
        }
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton && window->windowHandle() != nullptr) {
                window->windowHandle()->startSystemMove();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                window->isMaximized() ? window->showNormal() : window->showMaximized();
                return true;
            }
        }
        return false;
    }
};

class Builder {
public:
    Builder(CommandRegistry& commands_, BuiltLayer& out_, const IconMap& icons_,
            const LeafContext& leaves_, const Node& root)
        : commands(commands_), out(out_), icons(icons_), leaves(leaves_) {
        IndexPanels(root);
    }

    // Returns null for a node that builds nothing; the caller skips it. Throws BuildProblem.
    QWidget* Build(const Node& node, const std::string& path, Kind parent) {
        QWidget* widget = nullptr;
        switch (node.kind) {
        case Kind::Row:
        case Kind::Column:
            widget = BuildBox(node, path);
            break;
        case Kind::Stack:
            widget = BuildStack(node, path);
            break;
        case Kind::Actions:
            widget = BuildActions(node, path, parent);
            break;
        case Kind::LibraryHost:
            Claim(out.library_slot, path, "library host");
            widget = out.library_slot = MakeSlot("libraryHost");
            break;
        case Kind::Collection:
            Claim(out.collection_slot, path, "collection");
            widget = out.collection_slot = MakeSlot("collection");
            out.collection_view = node.view;
            out.collection_node = &node;
            break;
        case Kind::Search:
            if (out.search_slot != nullptr) {
                out.notes.push_back(path + ": a second search field is not built");
                return nullptr;
            }
            widget = out.search_slot = MakeSlot("search");
            out.search_node = &node;
            break;
        case Kind::Gradient:
            widget = new GradientLeaf(node);
            break;
        case Kind::Details:
            widget = BuildDetails(node, path);
            break;
        case Kind::Text: {
            auto* text = new TextLeaf(node.field, node.visible);
            if (node.look) {
                text->ApplyLook(LookFamily(*node.look, leaves), node.look->size, LookColor(node.look->color),
                                node.look->align, node.look->vertical_align);
            }
            text->ApplyFormat(node);
            if (!node.icon.empty()) {
                text->SetIcon(LookImage(node.icon, leaves, path + ".icon", out.notes));
            }
            out.texts.push_back(text);
            widget = text;
            break;
        }
        case Kind::Image: {
            auto* image = new ImageLeaf(node, leaves);
            out.images.push_back(image);
            fallback_targets[image] = node.when_missing;
            widget = image;
            break;
        }
        case Kind::GameSurface:
            Claim(out.game_slot, path, "game surface");
            widget = out.game_slot = MakeSlot("gameSurface");
            break;
        case Kind::Overlay:
            Claim(out.overlay_slot, path, "overlay");
            widget = out.overlay_slot = MakeSlot("overlay");
            break;
        case Kind::Panel:
            widget = BuildPanel(node, path);
            break;
        case Kind::Status: {
            // ThemeHost feeds it the window's status snapshot after the swap.
            auto* status = new StatusLeaf(node);
            if (node.look) {
                QImage frame;
                if (node.look->frame) {
                    frame = LookImage(node.look->frame->image, leaves, path + ".look.frame", out.notes);
                }
                status->ApplyLook(*node.look, LookFont(*node.look, status->font(), leaves), std::move(frame));
            }
            if (std::ranges::any_of(node.state_image, [](const std::string& image) { return !image.empty(); })) {
                std::array<QImage, 4> images;
                for (std::size_t i = 0; i < images.size(); ++i) {
                    if (!node.state_image[i].empty()) {
                        images[i] = LookImage(node.state_image[i], leaves,
                                              path + ".states." + std::string(ShaderStateNames[i].second) + ".image",
                                              out.notes);
                    }
                }
                status->SetStateImages(std::move(images));
            }
            out.statuses.push_back(status);
            widget = status;
            break;
        }
        case Kind::Setting: {
            // A build without the window's setting registry cannot show a setting: say so, at the node.
            if (leaves.settings == nullptr || leaves.settings->Find(node.key) == nullptr) {
                Fail(path + ".key", "The setting '" + node.key + "' is not registered in this program");
            }
            auto* setting = new SettingLeaf(node.key, *leaves.settings);
            if (node.look) {
                setting->ApplyLook(LookFont(*node.look, setting->font(), leaves), LookColor(node.look->color));
            }
            widget = setting;
            break;
        }
        case Kind::Hints: {
            // The router is bound by ThemeHost after the swap; until then the bar is empty.
            auto* hints = new HintsBar;
            out.hints.push_back(hints);
            widget = hints;
            break;
        }
        }
        if (widget != nullptr && !node.id.empty()) {
            widget->setObjectName(QString::fromStdString(node.id));
        }
        if (widget != nullptr) {
            ApplySize(widget, node, path);
        }
        return widget;
    }

    // Declared visibility is applied after the widget is in its layout: QStackedLayout shows the
    // first widget it receives (it becomes current), which would undo an earlier hide (4b-B10).
    // A `visibleWhen` node is recorded; ThemeHost applies the run state once the tree is live.
    void ApplyVisibility(QWidget* widget, const Node& node) {
        if (widget == nullptr) {
            return;
        }
        if (!node.visible) {
            widget->setVisible(false);
        }
        if (node.visible_when != VisibleWhen::Always) {
            out.run_visible.push_back({widget, node.visible_when, node.visible});
        }
    }

private:
    [[noreturn]] static void Fail(const std::string& path, std::string message) {
        throw BuildProblem{path, std::move(message)};
    }

    static void Claim(const QWidget* existing, const std::string& path, const char* what) {
        if (existing != nullptr) {
            Fail(path, std::string("Duplicate ") + what);
        }
    }

    // minSize is a preferred size (SizedWidget); maxSize is a hard cap, which never stops a shrink.
    void ApplySize(QWidget* widget, const Node& node, const std::string& path) {
        if (node.min_size[0] > 0 || node.min_size[1] > 0) {
            // Every Build path creates a SizedWidget (boxes, stacks, slots, holders and leaves).
            static_cast<SizedWidget*>(widget)->SetPreferredMinimum(
                QSize(node.min_size[0], node.min_size[1]));
            out.sized.push_back({widget, path, node.min_size});
        }
        if (node.max_size[0] > 0 || node.max_size[1] > 0) {
            widget->setMaximumSize(node.max_size[0] > 0 ? node.max_size[0] : QWIDGETSIZE_MAX,
                                   node.max_size[1] > 0 ? node.max_size[1] : QWIDGETSIZE_MAX);
        }
    }

    QWidget* BuildDetails(const Node& node, const std::string& path) {
        auto* panel = new SizedWidget;
        panel->setProperty("themeDetails", true);
        auto* layout = new QBoxLayout(QBoxLayout::TopToBottom, panel);
        ApplyMetrics(layout, node);
        out.details.push_back(panel);
        if (!node.children.empty()) {
            AddChildren(panel, layout, node, path);
            return panel;
        }
        // The v1 panel: title, synopsis (collapses when absent), play time and the play button.
        static const Node defaults = [] {
            Node column;
            column.kind = Kind::Details;
            for (const char* field : {"title", "description", "playTime"}) {
                Node text;
                text.kind = Kind::Text;
                text.field = field;
                column.children.push_back(std::move(text));
            }
            Node play;
            play.kind = Kind::Actions;
            play.items = {"play"};
            play.emphasis = Emphasis::Primary;
            column.children.push_back(std::move(play));
            return column;
        }();
        AddChildren(panel, layout, defaults, path);
        layout->addStretch(1);
        return panel;
    }

    static QWidget* MakeSlot(const char* name) {
        auto* slot = new SizedWidget;
        slot->setObjectName(QLatin1String(name));
        auto* layout = new QVBoxLayout(slot);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        slot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        return slot;
    }

public:
    // `whenMissing`: each fallback image follows the presence of the art it stands in for. Until a
    // game is selected the main image has no art either way, so the fallback stays hidden.
    void LinkFallbacks() {
        for (auto* fallback : out.images) {
            const auto& target_id = fallback_targets[fallback];
            if (target_id.empty()) {
                continue;
            }
            ImageLeaf* target = nullptr;
            for (auto* image : out.images) {
                if (image != fallback && image->objectName() == QString::fromStdString(target_id)) {
                    target = image;
                }
            }
            if (target == nullptr) {
                out.notes.push_back(fallback->objectName().toStdString() + ": whenMissing names no image '" +
                                    target_id + "'; it always shows");
                continue;
            }
            fallback->SetSuppressed(true);
            QObject::connect(target, &ImageLeaf::PresenceChanged, fallback,
                             [fallback](bool has_art) { fallback->SetSuppressed(has_art); });
        }
    }

private:
    static void ApplyDrag(QWidget* widget, const Node& node) {
        if (node.drag_window) {
            widget->setProperty("themeDragWindow", true);
            widget->installEventFilter(new WindowDragFilter(widget));
        }
    }

    // The package icon of a menu or dropdown button, at the button's icon size.
    QIcon ButtonIcon(const Node& node, const std::string& path) {
        if (node.button_icon.empty()) {
            return {};
        }
        const QImage image = LookImage(node.button_icon, leaves, path + ".buttonIcon", out.notes);
        return image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(image));
    }

    static void ApplyMetrics(QLayout* layout, const Node& node) {
        layout->setContentsMargins(node.padding, node.padding, node.padding, node.padding);
        layout->setSpacing(node.gap);
    }

    QWidget* BuildPanel(const Node& node, const std::string& path) {
        QImage frame;
        if (node.frame) {
            // Only from the package's validated files, like the image leaves.
            const auto file = leaves.resources.find("package:" + node.frame->image);
            std::string error = "not among the package's validated files";
            if (file != leaves.resources.end()) {
                frame = ReadPackageImage(file->second, error);
            }
            if (frame.isNull()) {
                out.notes.push_back(path + ".frame: not drawn (" + error + ")");
            }
        }
        PanelArt art;
        const auto& bar = node.title_bar;
        if (bar.frame) {
            art.title_frame = LookImage(bar.frame->image, leaves, path + ".titleBar.frame", out.notes);
        }
        if (!bar.collapse_glyph.empty()) {
            art.collapse_glyph = LookImage(bar.collapse_glyph, leaves, path + ".titleBar.glyphs.collapse", out.notes);
        }
        if (!bar.close_glyph.empty()) {
            art.close_glyph = LookImage(bar.close_glyph, leaves, path + ".titleBar.glyphs.close", out.notes);
        }
        if (bar.look) {
            if (bar.look->frame) {
                art.title_look_frame =
                    LookImage(bar.look->frame->image, leaves, path + ".titleBar.look.frame", out.notes);
            }
            if (!bar.look->font.empty() || bar.look->size > 0) {
                art.title_font = LookFont(*bar.look, QFont(), leaves);
            }
        }
        auto* panel = new PanelWidget(node, std::move(frame), std::move(art));
        AddChildren(panel, panel->BodyLayout(), node, path);
        out.panels.push_back(panel);
        return panel;
    }

    QWidget* BuildBox(const Node& node, const std::string& path) {
        auto* widget = new SizedWidget;
        auto* layout = new QBoxLayout(node.kind == Kind::Row ? QBoxLayout::LeftToRight
                                                              : QBoxLayout::TopToBottom,
                                      widget);
        ApplyMetrics(layout, node);
        AddChildren(widget, layout, node, path);
        ApplyDrag(widget, node);
        return widget;
    }

    QWidget* BuildStack(const Node& node, const std::string& path) {
        auto* widget = new SizedWidget;
        auto* layout = new QStackedLayout(widget);
        layout->setStackingMode(QStackedLayout::StackAll);
        ApplyMetrics(layout, node);
        AddChildren(widget, layout, node, path);
        // Declared order is the painting order (the last on top), so raise each in turn. The
        // current widget is the topmost visible one: setCurrentIndex shows its widget, so a hidden
        // child is never made current (4b-B10).
        for (int i = 0; i < layout->count(); ++i) {
            layout->widget(i)->raise();
        }
        for (int i = layout->count() - 1; i >= 0; --i) {
            if (!layout->widget(i)->isHidden()) {
                layout->setCurrentIndex(i);
                break;
            }
        }
        ApplyDrag(widget, node);
        return widget;
    }

    template <typename Layout>
    void AddChildren(QWidget* widget, Layout* layout, const Node& node, const std::string& path) {
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            const auto& child = node.children[i];
            QWidget* built = nullptr;
            try {
                built = Build(child, path + ".children[" + std::to_string(i) + "]", node.kind);
            } catch (...) {
                delete widget; // the partial tree dies with its parent
                throw;
            }
            if (built == nullptr) {
                continue;
            }
            if constexpr (std::is_same_v<Layout, QBoxLayout>) {
                layout->addWidget(built, child.grow);
            } else {
                layout->addWidget(built);
            }
            ApplyVisibility(built, child);
        }
    }

    // `settings-menu:<id>` items name a panel anywhere in the layout, built before or after them.
    void IndexPanels(const Node& node) {
        if (node.kind == Kind::Panel) {
            panels_by_id.emplace(node.id, &node);
        }
        for (const auto& child : node.children) {
            IndexPanels(child);
        }
    }

    static void CollectSettings(const Node& node, std::vector<std::string>& keys) {
        if (node.kind == Kind::Setting) {
            keys.push_back(node.key);
        }
        for (const auto& child : node.children) {
            CollectSettings(child, keys);
        }
    }

    // The menu of a `settings-menu:<panel>` item (8.20 item 4): the panel's setting leaves in declared
    // order. The reader checked the panel and its leaves; a missing registry or a key it lacks is a
    // problem here, at the item.
    QMenu* BuildSettingsMenu(std::string_view panel, const std::string& where, QWidget* parent) {
        const auto found = panels_by_id.find(std::string(panel));
        std::vector<std::string> keys;
        if (found != panels_by_id.end()) {
            CollectSettings(*found->second, keys);
        }
        if (keys.empty()) {
            Fail(where, "settings-menu names no panel with a setting leaf");
        }
        for (const auto& key : keys) {
            if (leaves.settings == nullptr || leaves.settings->Find(key) == nullptr) {
                Fail(where, "The setting '" + key + "' is not registered in this program");
            }
        }
        auto* menu = new QMenu(parent);
        menu->setObjectName(QStringLiteral("settingsMenu"));
        FillSettingsMenu(*menu, keys, *leaves.settings);
        return menu;
    }

    void NoteUnbound(const std::string& id) {
        if (!commands.IsBound(id)) {
            unbound.insert(id);
        }
    }

    QWidget* BuildActions(const Node& node, const std::string& path, Kind parent) {
        const bool vertical = parent == Kind::Column || parent == Kind::Details;
        auto* holder = new SizedWidget;
        auto* layout = new QBoxLayout(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight,
                                      holder);
        layout->setContentsMargins(0, 0, 0, 0);
        if (node.presentation == Presentation::Dropdown) {
            // One button with the checked item's text; its menu holds the items themselves.
            auto* button = new QToolButton(holder);
            auto* menu = new QMenu(button);
            std::vector<std::pair<QAction*, QString>> entries;
            for (std::size_t index = 0; index < node.items.size(); ++index) {
                auto* action = commands.Resolve(node.items[index]);
                if (action == nullptr || SettingsMenuTarget(node.items[index])) {
                    delete holder;
                    Fail(path + ".items[" + std::to_string(index) + "]",
                         "A dropdown item must be a command");
                }
                NoteUnbound(node.items[index]);
                menu->addAction(action);
                const QString label = index < node.item_labels.size() && !node.item_labels[index].empty()
                                          ? QString::fromStdString(node.item_labels[index])
                                          : QString{};
                entries.emplace_back(action, label);
            }
            button->setMenu(menu);
            button->setPopupMode(QToolButton::InstantPopup);
            button->setProperty("themeDropdown", true);
            const QIcon icon = ButtonIcon(node, path);
            if (!icon.isNull()) {
                button->setIcon(icon);
            }
            button->setToolButtonStyle(icon.isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonTextBesideIcon);
            const QString fixed = QString::fromStdString(node.button_label);
            const auto refresh = [button, entries, fixed] {
                QString text = fixed;
                for (const auto& [action, label] : entries) {
                    if (action->isCheckable() && action->isChecked()) {
                        text = label.isEmpty() ? action->text().remove(QLatin1Char('&')) : label;
                        break;
                    }
                }
                if (text.isEmpty() && !entries.empty()) {
                    text = entries.front().second.isEmpty()
                               ? entries.front().first->text().remove(QLatin1Char('&'))
                               : entries.front().second;
                }
                button->setText(text);
            };
            for (const auto& [action, label] : entries) {
                QObject::connect(action, &QAction::changed, button, refresh);
                QObject::connect(action, &QAction::toggled, button, refresh);
            }
            refresh();
            button->setAccessibleName(QString::fromStdString(node.button_label));
            layout->addWidget(button);
            return holder;
        }
        if (node.presentation == Presentation::Menu) {
            auto* button = new QToolButton(holder);
            auto* menu = new QMenu(button);
            for (std::size_t index = 0; index < node.items.size(); ++index) {
                const auto& id = node.items[index];
                if (const auto panel = SettingsMenuTarget(id)) {
                    QMenu* settings_menu = nullptr;
                    try {
                        settings_menu = BuildSettingsMenu(*panel, path + ".items[" + std::to_string(index) + "]", menu);
                    } catch (...) {
                        delete holder;
                        throw;
                    }
                    settings_menu->setTitle(SettingsMenuText(node, index));
                    menu->addMenu(settings_menu);
                    continue;
                }
                auto* action = commands.Resolve(id);
                if (action == nullptr) {
                    delete holder;
                    Fail(path, "Unknown command " + id);
                }
                NoteUnbound(id);
                menu->addAction(action);
            }
            button->setMenu(menu);
            button->setPopupMode(QToolButton::InstantPopup);
            button->setText(node.button_label.empty()
                                ? QCoreApplication::translate("DesktopTheme", "Menu")
                                : QString::fromStdString(node.button_label));
            button->setAccessibleName(QCoreApplication::translate("DesktopTheme", "Actions"));
            if (const QIcon icon = ButtonIcon(node, path); !icon.isNull()) {
                button->setIcon(icon);
                button->setToolButtonStyle(node.button_label.empty() ? Qt::ToolButtonIconOnly
                                                                     : Qt::ToolButtonTextBesideIcon);
                button->setToolTip(button->text());
            }
            layout->addWidget(button);
            return holder;
        }
        if (node.look) {
            // 8.6 item 1: the buttons' frame, pressed frame, colors and padding, scoped to this group.
            holder->setStyleSheet(ActionsLookSheet(*node.look, leaves));
            for (const auto* frame : {&node.look->frame, &node.look->pressed_frame}) {
                if (*frame && !leaves.resources.contains("package:" + (*frame)->image)) {
                    out.notes.push_back(path + ".look: frame " + (*frame)->image + " not drawn (not among the package's validated files)");
                }
            }
        }
        for (std::size_t index = 0; index < node.items.size(); ++index) {
            const auto& id = node.items[index];
            if (const auto panel = SettingsMenuTarget(id)) {
                auto* button = new QToolButton(holder);
                QMenu* settings_menu = nullptr;
                try {
                    settings_menu = BuildSettingsMenu(*panel, path + ".items[" + std::to_string(index) + "]", button);
                } catch (...) {
                    delete holder;
                    throw;
                }
                button->setMenu(settings_menu);
                button->setPopupMode(QToolButton::InstantPopup);
                button->setToolButtonStyle(Qt::ToolButtonTextOnly);
                button->setText(SettingsMenuText(node, index));
                button->setAccessibleName(QCoreApplication::translate("DesktopTheme", "Quick settings"));
                button->setProperty("themeSettingsMenu", QString::fromUtf8(panel->data(), static_cast<qsizetype>(panel->size())));
                if (node.look) {
                    button->setFont(LookFont(*node.look, button->font(), leaves));
                    if (node.look->frame) {
                        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                    }
                }
                if (node.emphasis == Emphasis::Primary) {
                    button->setProperty("themeEmphasis", QStringLiteral("primary"));
                }
                layout->addWidget(button);
                continue;
            }
            auto* action = commands.Resolve(id);
            if (action == nullptr) {
                delete holder;
                Fail(path, "Unknown command " + id);
            }
            NoteUnbound(id);
            auto* button = new QToolButton(holder);
            button->setDefaultAction(action);
            if (action->menu() != nullptr) {
                // A window menu (menu-*): open it on the first click.
                button->setPopupMode(QToolButton::InstantPopup);
            }
            if (node.look) {
                button->setFont(LookFont(*node.look, button->font(), leaves));
                if (node.look->frame) {
                    // Skinned buttons share the group's width, like a row of hardware keys.
                    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                }
            }
            if (node.emphasis == Emphasis::Primary) {
                // The style sheet paints the primary button with the accent (style_apply.cpp).
                button->setProperty("themeEmphasis", QStringLiteral("primary"));
            }
            if (node.presentation == Presentation::IconButtons) {
                // Without an icon an icon-only button would be blank: keep the text then.
                button->setToolButtonStyle(action->icon().isNull() ? Qt::ToolButtonTextOnly
                                                                   : Qt::ToolButtonIconOnly);
                button->setToolTip(action->text().remove(QLatin1Char('&')));
            } else {
                button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            }
            if (const auto icon = icons.find(id); icon != icons.end()) {
                button->setIcon(icon->second);
                // QToolButton copies the action's data again when it changes (retranslation, state),
                // and the action has no icon of its own: put the theme's back. The action notifies its
                // widgets first and emits changed() after, so this runs last.
                QObject::connect(action, &QAction::changed, button,
                                 [button, themed = icon->second] { button->setIcon(themed); });
                if (node.presentation == Presentation::IconButtons) {
                    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                }
            }
            button->setAccessibleName(action->text().remove(QLatin1Char('&')));
            // The accessible name comes from the action, so a retranslation (which changes the action's
            // text) carries over to it; the tooltip already follows the action by itself.
            QObject::connect(action, &QAction::changed, button, [button, action] {
                button->setAccessibleName(action->text().remove(QLatin1Char('&')));
            });
            if (index < node.item_labels.size() && !node.item_labels[index].empty()) {
                // 8.9 item 1: the package's text on the button, the action's in the tooltip. QToolButton
                // copies the action's text and tooltip again when it changes, so they are put back after.
                const auto label = QString::fromStdString(node.item_labels[index]);
                const auto relabel = [button, action, label] {
                    button->setText(label);
                    button->setToolTip(action->text().remove(QLatin1Char('&')));
                };
                relabel();
                QObject::connect(action, &QAction::changed, button, relabel);
            }
            layout->addWidget(button);
        }
        return holder;
    }

    // The package's label of item `index`, or the emulator's text for a settings menu.
    static QString SettingsMenuText(const Node& node, std::size_t index) {
        if (index < node.item_labels.size() && !node.item_labels[index].empty()) {
            return QString::fromStdString(node.item_labels[index]);
        }
        return QCoreApplication::translate("DesktopTheme", "Quick settings");
    }

    CommandRegistry& commands;
    BuiltLayer& out;
    const IconMap& icons;
    const LeafContext& leaves;
    std::map<const ImageLeaf*, std::string> fallback_targets;
    std::set<std::string> unbound;
    std::map<std::string, const Node*, std::less<>> panels_by_id;

public:
    // One note per layer naming the commands that have no operation and are shown disabled.
    void FinishNotes() {
        if (unbound.empty()) {
            return;
        }
        std::string line = "commands without an operation are shown disabled:";
        for (const auto& id : unbound) {
            line += " " + id;
        }
        out.notes.push_back(std::move(line));
    }
};

} // namespace

void ApplyRunVisibility(const std::vector<BuiltLayer::RunVisible>& nodes, bool running) {
    for (const auto& node : nodes) {
        if (node.widget) {
            node.widget->setVisible(ShownWhen(node.when, node.declared, running));
        }
    }
}

std::variant<BuiltLayer, BuildProblem> BuildHost(const Node& root, std::string_view base_path,
                                                 CommandRegistry& commands, const IconMap& icons,
                                                 const LeafContext& leaves) {
    BuiltLayer result;
    Builder builder(commands, result, icons, leaves, root);
    try {
        result.root = builder.Build(root, std::string(base_path), Kind::Column);
        builder.ApplyVisibility(result.root, root);
        builder.LinkFallbacks();
        builder.FinishNotes();
    } catch (BuildProblem& problem) {
        return std::move(problem);
    }
    if (result.root == nullptr) {
        return BuildProblem{std::string(base_path), "The layout builds no widget"};
    }
    return result;
}

} // namespace DesktopTheme
