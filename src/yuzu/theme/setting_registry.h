// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <QObject>
#include <QString>

#include "yuzu/theme/setting_ids.h"

namespace DesktopTheme {

struct SettingOption {
    int value{};
    QString text; // the emulator's text, already translated
};

// One public setting (8.20 item 1). The theme code never reads the settings itself: the window hands
// over how to read, write and scope each one, so a theme control and the native control run the same
// operation.
struct SettingEntry {
    std::string id;     // one of SettingIds
    QString label;      // the emulator's text, already translated
    std::vector<SettingOption> options; // Enum only, in the order shown
    int minimum{};      // Range only
    int maximum{};
    int step{1};
    int page_step{1};
    std::function<int()> read;        // the effective value
    std::function<void(int)> write;   // the window's single write path for this setting
    std::function<bool()> per_game;   // true while a write goes to the running game's own config
};

// The settings a theme can show and change. The program has one, made by the window and handed to
// the ThemeHost when it is built (8.20 item 6); a test builds its own with counting functions.
// Opening, syncing and switching themes only read; Write is reached only by a player's gesture on a
// theme control.
class SettingRegistry : public QObject {
    Q_OBJECT

public:
    explicit SettingRegistry(QObject* parent = nullptr);

    // False (and an error line) for an ID that is not in SettingIds, a second entry with the same ID,
    // a missing function, or a shape that does not match the ID's type (an Enum without options, a
    // Range with minimum >= maximum or a step below 1).
    bool Register(SettingEntry entry);

    // Null for an ID without an entry.
    [[nodiscard]] const SettingEntry* Find(std::string_view id) const;

    // The label as a theme shows it: the scope is part of it ("(this game)") while a write would go
    // to the running game's own config.
    [[nodiscard]] static QString ScopedLabel(const SettingEntry& entry);

    // A player's gesture on a theme control: one log line (ID, value, scope, "theme") and the entry's
    // write. A value outside the entry (an option it does not have, a number out of range) is logged
    // and not written; an unknown ID too.
    void Write(std::string_view id, int value);

    // The window calls this whenever it has put a setting's value on its native control; every theme
    // control of `id` reads the value again, without writing.
    void NotifyChanged(std::string_view id);

signals:
    void Changed(const QString& id);

private:
    std::map<std::string, SettingEntry, std::less<>> entries;
};

} // namespace DesktopTheme
