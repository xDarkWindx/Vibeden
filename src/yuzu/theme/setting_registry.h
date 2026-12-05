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
    std::vector<SettingOption> options; // Enum only, in the order shown; SetOptions replaces them
    // False while nothing can be chosen (the Null renderer has no VSync): the controls are off and
    // show `reason`. An unavailable Enum may have no options.
    bool available{true};
    QString reason;
    // Enum only, optional: names a value that is not among the options (a mode this device lacks),
    // shown off as "<name> (not supported here)"; empty or absent shows the number.
    std::function<QString(int)> value_text;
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
// Opening, syncing, switching themes and a change of options only read; Write is reached only by a
// player's gesture on a theme control.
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

    // The text of an Enum value that is not among the entry's options (8.22 item 3).
    [[nodiscard]] static QString OutsideText(const SettingEntry& entry, int value);
    [[nodiscard]] static bool HasOption(const SettingEntry& entry, int value);

    // When the trail line of a write is logged: at once (a pick), or once at the end of the gesture
    // with its final value (a slider moving step by step, 8.22 item 6).
    enum class Trail { Now, AtGestureEnd };

    // A player's gesture on a theme control: the entry's write and its trail line (ID, value, scope,
    // "theme"). A value outside the entry (an option it does not have, a number out of range), an
    // unavailable entry and an unknown ID are logged and not written.
    void Write(std::string_view id, int value, Trail trail = Trail::Now);

    // Logs the trail line of the last AtGestureEnd write of `id`, once; nothing when the gesture
    // wrote nothing.
    void EndGesture(std::string_view id);

    // The window's list for an Enum changed (another device or backend, 8.22 item 5): replaces the
    // options and the availability and, when they differ, logs the new state (and a value now
    // outside the list) and emits Changed. Never writes. False for an unknown ID or a Range.
    bool SetOptions(std::string_view id, std::vector<SettingOption> options, bool available, QString reason);

    // The window calls this whenever it has put a setting's value on its native control; every theme
    // control of `id` reads the value again, without writing.
    void NotifyChanged(std::string_view id);

signals:
    void Changed(const QString& id);

private:
    void LogWrite(const SettingEntry& entry, int value) const;
    void LogOutsideValue(const SettingEntry& entry) const;

    std::map<std::string, SettingEntry, std::less<>> entries;
    std::map<std::string, int, std::less<>> gestures; // the last value of each unfinished gesture
};

} // namespace DesktopTheme
