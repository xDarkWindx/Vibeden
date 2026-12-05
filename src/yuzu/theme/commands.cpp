// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/commands.h"

#include <QAction>

#include "common/logging.h"

namespace DesktopTheme {

CommandRegistry::CommandRegistry(QObject* parent) : QObject(parent) {}

bool CommandRegistry::Bind(std::string_view id, QAction* action) {
    if (!IsCommandId(id) || action == nullptr) {
        LOG_ERROR(Frontend, "Theme command '{}' is not part of the format", std::string(id));
        return false;
    }
    if (!bound.emplace(std::string(id), action).second) {
        LOG_ERROR(Frontend, "Theme command '{}' is already bound", std::string(id));
        return false;
    }
    return true;
}

bool CommandRegistry::IsBound(std::string_view id) const {
    return bound.find(id) != bound.end() || PanelToggleTarget(id).has_value() ||
           LibraryVariantTarget(id).has_value();
}

QAction* CommandRegistry::Resolve(std::string_view id) {
    if (const auto it = bound.find(id); it != bound.end()) {
        return it->second;
    }
    if (const auto panel = PanelToggleTarget(id)) {
        auto& action = panel_toggles[std::string(id)];
        if (action == nullptr) {
            // One instance per panel, like a bound command: every button naming it shares it.
            action = new QAction(tr("Collapse or expand"), this);
            connect(action, &QAction::triggered, this,
                    [this, name = QString::fromUtf8(panel->data(), static_cast<qsizetype>(panel->size()))] {
                        emit PanelToggleRequested(name);
                    });
        }
        return action;
    }
    if (const auto variant = LibraryVariantTarget(id)) {
        auto& action = library_variants[std::string(id)];
        if (action == nullptr) {
            // The package's label names it on the button; this text is the tooltip and the menu item.
            const auto name = QString::fromUtf8(variant->data(), static_cast<qsizetype>(variant->size()));
            action = new QAction(tr("Show layout %1").arg(name), this);
            connect(action, &QAction::triggered, this,
                    [this, name] { emit LibraryVariantRequested(name); });
        }
        return action;
    }
    if (!IsCommandId(id)) {
        return nullptr;
    }
    auto& placeholder = placeholders[std::string(id)];
    if (placeholder == nullptr) {
        // These commands have no operation in the frontend yet. A visible, disabled control tells the
        // user the theme asked for it instead of dropping it silently.
        static constexpr std::pair<std::string_view, const char*> labels[] = {
            {"filter-favorites", QT_TR_NOOP("Filter favorites")},
            {"sort-title", QT_TR_NOOP("Sort by title")},
            {"sort-playtime", QT_TR_NOOP("Sort by play time")},
        };
        QString text = QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size()));
        for (const auto& [name, label] : labels) {
            if (name == id) {
                text = tr(label);
            }
        }
        placeholder = new QAction(text, this);
        placeholder->setEnabled(false);
        placeholder->setToolTip(tr("Not available in this version"));
    }
    return placeholder;
}

} // namespace DesktopTheme
