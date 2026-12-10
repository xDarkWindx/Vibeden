// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <QIcon>
#include <QString>

namespace DesktopTheme {

// The live UI layer's `settings` (manifest SettingsSpec) with its images decoded; the settings window
// rearranges itself around it. Categories follow SettingsCategoryIds.
struct SettingsLook {
    struct Category {
        QString label;
        QString subtitle;
        QIcon icon;
    };
    bool cover = false;
    int sidebar_width = 0;
    QString title;
    QString back_label;
    QIcon back_icon;
    bool back = false;
    bool search = false;
    QString search_placeholder;
    QIcon search_icon;
    std::array<Category, 6> categories;
};

} // namespace DesktopTheme
