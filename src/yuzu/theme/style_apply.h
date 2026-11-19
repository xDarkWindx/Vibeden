// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <optional>

#include <QFont>
#include <QPalette>
#include <QString>

#include "yuzu/theme/style.h"

class QWidget;

namespace DesktopTheme {

// Applies a resolved style: the UI layer's style to the whole application (palette, a generated QSS on
// top of the file-based one, font), the library layer's style locally to its composition root. A
// layer without a style puts back exactly what the application had, so nothing of the previous theme
// is left behind.
class StyleApplier {
public:
    // `title_bar(dark)` is told the appearance the window should use: a value for a themed UI layer,
    // nullopt to follow the application setting again.
    explicit StyleApplier(std::function<void(std::optional<bool> dark)> title_bar = {});
    ~StyleApplier();

    // The application's own colors, the fallback for roles a package omits.
    [[nodiscard]] StyleBase Base() const;

    // The QSS file the application loaded (UpdateUITheme); generated rules go after it.
    void SetBaseStyleSheet(const QString& sheet);

    void ApplyUi(const std::optional<ResolvedStyle>& style,
                 const std::optional<std::filesystem::path>& font_file);
    void ApplyLibrary(QWidget* root, const std::optional<ResolvedStyle>& style,
                      const std::optional<std::filesystem::path>& font_file);

    [[nodiscard]] static QPalette MakePalette(const ResolvedStyle& style, const QPalette& base);
    [[nodiscard]] static QString MakeStyleSheet(const ResolvedStyle& style);

private:
    QFont LoadFont(const ResolvedStyle& style, const std::optional<std::filesystem::path>& file,
                   const QFont& base, int& font_id);

    std::function<void(std::optional<bool>)> title_bar;
    QPalette original_palette;
    QFont original_font;
    QString base_sheet;
    int ui_font_id = -1;
    int library_font_id = -1;
    std::optional<ResolvedStyle> ui_style;
    std::optional<std::filesystem::path> ui_font_file;
};

} // namespace DesktopTheme
