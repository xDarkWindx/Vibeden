// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/setting_registry.h"

#include <algorithm>

#include "common/logging.h"

namespace DesktopTheme {

SettingRegistry::SettingRegistry(QObject* parent) : QObject(parent) {}

bool SettingRegistry::Register(SettingEntry entry) {
    const auto* known = FindSettingId(entry.id);
    if (known == nullptr) {
        LOG_ERROR(Frontend, "Theme setting '{}' is not part of the format", entry.id);
        return false;
    }
    if (!entry.read || !entry.write || !entry.per_game) {
        LOG_ERROR(Frontend, "Theme setting '{}' lacks a read, write or scope function", entry.id);
        return false;
    }
    const bool shaped = known->type == SettingType::Enum
                            ? !entry.options.empty()
                            : entry.minimum < entry.maximum && entry.step >= 1 && entry.page_step >= 1;
    if (!shaped) {
        LOG_ERROR(Frontend, "Theme setting '{}' does not have the shape of its type", entry.id);
        return false;
    }
    const auto id = entry.id;
    if (!entries.emplace(id, std::move(entry)).second) {
        LOG_ERROR(Frontend, "Theme setting '{}' is already registered", id);
        return false;
    }
    return true;
}

const SettingEntry* SettingRegistry::Find(std::string_view id) const {
    const auto it = entries.find(id);
    return it == entries.end() ? nullptr : &it->second;
}

QString SettingRegistry::ScopedLabel(const SettingEntry& entry) {
    return entry.per_game() ? tr("%1 (this game)").arg(entry.label) : entry.label;
}

void SettingRegistry::Write(std::string_view id, int value) {
    const auto* entry = Find(id);
    if (entry == nullptr) {
        LOG_ERROR(Frontend, "Theme setting '{}' has no entry; nothing written", std::string(id));
        return;
    }
    const auto* known = FindSettingId(id);
    const bool valid =
        known->type == SettingType::Enum
            ? std::ranges::any_of(entry->options, [value](const SettingOption& option) { return option.value == value; })
            : value >= entry->minimum && value <= entry->maximum;
    if (!valid) {
        LOG_ERROR(Frontend, "Theme setting '{}': value {} is outside the setting; nothing written", entry->id,
                  value);
        return;
    }
    // The trail of every write a theme control makes (8.20 item 5); the native controls keep theirs.
    LOG_INFO(Frontend, "Theme setting '{}' = {} ({}) from theme", entry->id, value,
             entry->per_game() ? "per-game" : "global");
    entry->write(value);
}

void SettingRegistry::NotifyChanged(std::string_view id) {
    emit Changed(QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size())));
}

} // namespace DesktopTheme
