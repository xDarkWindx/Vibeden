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
                            ? !entry.options.empty() || !entry.available
                            : entry.minimum < entry.maximum && entry.step >= 1 && entry.page_step >= 1;
    if (!shaped) {
        LOG_ERROR(Frontend, "Theme setting '{}' does not have the shape of its type", entry.id);
        return false;
    }
    const auto id = entry.id;
    const auto [it, added] = entries.emplace(id, std::move(entry));
    if (!added) {
        LOG_ERROR(Frontend, "Theme setting '{}' is already registered", id);
        return false;
    }
    if (!it->second.available) {
        LOG_WARNING(Frontend, "Theme setting '{}' is not available: {}", id, it->second.reason.toStdString());
    } else if (known->type == SettingType::Enum) {
        LogOutsideValue(it->second);
    }
    return true;
}

bool SettingRegistry::SetOptions(std::string_view id, std::vector<SettingOption> options, bool available,
                                 QString reason) {
    const auto it = entries.find(id);
    if (it == entries.end() || FindSettingId(id)->type != SettingType::Enum) {
        LOG_ERROR(Frontend, "Theme setting '{}' has no options to replace", std::string(id));
        return false;
    }
    auto& entry = it->second;
    const auto same_option = [](const SettingOption& a, const SettingOption& b) {
        return a.value == b.value && a.text == b.text;
    };
    if (entry.available == available && entry.reason == reason &&
        std::ranges::equal(entry.options, options, same_option)) {
        return true; // a sync with nothing new: no log, no signal
    }
    entry.options = std::move(options);
    entry.available = available;
    entry.reason = std::move(reason);
    if (!entry.available) {
        LOG_WARNING(Frontend, "Theme setting '{}' is not available: {}", entry.id, entry.reason.toStdString());
    } else {
        LOG_INFO(Frontend, "Theme setting '{}' now offers {} options", entry.id, entry.options.size());
        LogOutsideValue(entry);
    }
    emit Changed(QString::fromStdString(entry.id));
    return true;
}

const SettingEntry* SettingRegistry::Find(std::string_view id) const {
    const auto it = entries.find(id);
    return it == entries.end() ? nullptr : &it->second;
}

QString SettingRegistry::ScopedLabel(const SettingEntry& entry) {
    return entry.per_game() ? tr("%1 (this game)").arg(entry.label) : entry.label;
}

bool SettingRegistry::HasOption(const SettingEntry& entry, int value) {
    return std::ranges::any_of(entry.options, [value](const SettingOption& option) { return option.value == value; });
}

QString SettingRegistry::OutsideText(const SettingEntry& entry, int value) {
    QString name = entry.value_text ? entry.value_text(value) : QString{};
    if (name.isEmpty()) {
        name = QString::number(value);
    }
    return tr("%1 (not supported here)").arg(name);
}

void SettingRegistry::LogOutsideValue(const SettingEntry& entry) const {
    const int value = entry.read();
    if (!HasOption(entry, value)) {
        // Kept as it is: the theme shows it off and writes nothing until the player picks another.
        LOG_WARNING(Frontend, "Theme setting '{}': the current value {} is not among the {} options", entry.id,
                    value, entry.options.size());
    }
}

void SettingRegistry::LogWrite(const SettingEntry& entry, int value) const {
    // The trail of every write a theme control makes (8.20 item 5); the native controls keep theirs.
    LOG_INFO(Frontend, "Theme setting '{}' = {} ({}) from theme", entry.id, value,
             entry.per_game() ? "per-game" : "global");
}

void SettingRegistry::Write(std::string_view id, int value, Trail trail) {
    const auto* entry = Find(id);
    if (entry == nullptr) {
        LOG_ERROR(Frontend, "Theme setting '{}' has no entry; nothing written", std::string(id));
        return;
    }
    if (!entry->available) {
        LOG_ERROR(Frontend, "Theme setting '{}' is not available ({}); nothing written", entry->id,
                  entry->reason.toStdString());
        return;
    }
    const auto* known = FindSettingId(id);
    const bool valid = known->type == SettingType::Enum ? HasOption(*entry, value)
                                                        : value >= entry->minimum && value <= entry->maximum;
    if (!valid) {
        LOG_ERROR(Frontend, "Theme setting '{}': value {} is outside the setting; nothing written", entry->id,
                  value);
        return;
    }
    if (trail == Trail::Now) {
        EndGesture(id); // an unfinished gesture's line first, so the trail stays in order
        LogWrite(*entry, value);
    } else {
        gestures.insert_or_assign(entry->id, value);
    }
    entry->write(value);
}

void SettingRegistry::EndGesture(std::string_view id) {
    const auto it = gestures.find(id);
    if (it == gestures.end()) {
        return;
    }
    const int value = it->second;
    gestures.erase(it);
    if (const auto* entry = Find(id)) {
        LogWrite(*entry, value);
    }
}

void SettingRegistry::NotifyChanged(std::string_view id) {
    emit Changed(QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size())));
}

} // namespace DesktopTheme
