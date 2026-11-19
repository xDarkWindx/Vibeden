// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <optional>

#include <QFont>
#include <QPalette>
#include <QPointer>
#include <QStringList>
#include <QSize>
#include <QString>

#include "yuzu/theme/style.h"

class QWidget;

namespace DesktopTheme {

// Applies a resolved style: the UI layer's style to the whole application (palette, a generated QSS on
// top of the file-based one, font), the library layer's style locally to its composition root. A
// layer without a style puts back exactly what the application had, so nothing of the previous theme
// is left behind.
// Files from the validated resource map that a style refers to.
struct StyleFiles {
    std::optional<std::filesystem::path> font;
    std::optional<std::filesystem::path> background;
    std::optional<std::filesystem::path> frame;
};

class StyleApplier {
public:
    // `title_bar(dark)` is told the appearance the window should use: a value for a themed UI layer,
    // nullopt to follow the application setting again.
    // `available_styles` lists the Qt style names of this build (QStyleFactory::keys() by default).
    explicit StyleApplier(std::function<void(std::optional<bool> dark)> title_bar = {},
                          std::function<QStringList()> available_styles = {});
    ~StyleApplier();

    // The application's own colors, the fallback for roles a package omits.
    [[nodiscard]] StyleBase Base() const;

    // The QSS file the application loaded (UpdateUITheme); generated rules go after it.
    void SetBaseStyleSheet(const QString& sheet);

    // For a change of the application's own look (UpdateUITheme): Restore() puts the saved palette,
    // font, style and sheet back, the caller changes them, and Rebase() takes what is there now as the
    // new original and applies the active package on top again. Without it a package would restore
    // the look of the moment the applier was created.
    void Restore();
    void Rebase();

    void ApplyUi(const std::optional<ResolvedStyle>& style, const StyleFiles& files);
    void ApplyLibrary(QWidget* root, const std::optional<ResolvedStyle>& style,
                      const StyleFiles& files);

    // The widget the window background is painted on (the central widget); null disables backgrounds.
    void SetBackgroundHost(QWidget* host);
    // The live background layer, and how many times it scaled its image (once per size).
    [[nodiscard]] QWidget* BackgroundLayerWidget() const;
    [[nodiscard]] int BackgroundRenders() const;
    // The device-pixel size of the scaled background (the layer's logical size times the screen scale).
    [[nodiscard]] QSize BackgroundDeviceSize() const;

    // The Qt style the application runs on (QApplication::style() is a stylesheet proxy once a QSS is set).
    [[nodiscard]] QString CurrentWidgetStyle() const {
        return current_style_name;
    }

    // False when this Qt build does not carry the style (native is always available).
    [[nodiscard]] bool HasWidgetStyle(WidgetStyle style) const;

    [[nodiscard]] static QPalette MakePalette(const ResolvedStyle& style, const QPalette& base);
    [[nodiscard]] static QString MakeStyleSheet(const ResolvedStyle& style,
                                                const std::optional<std::filesystem::path>& frame_file);

private:
    QFont LoadFont(const ResolvedStyle& style, const std::optional<std::filesystem::path>& file,
                   const QFont& base, int& font_id);

    std::function<void(std::optional<bool>)> title_bar;
    std::function<QStringList()> available_styles;
    QPalette original_palette;
    QFont original_font;
    QString original_style_name;
    QString current_style_name;
    QString base_sheet;
    int ui_font_id = -1;
    int library_font_id = -1;
    std::optional<ResolvedStyle> ui_style;
    StyleFiles ui_files;
    QPointer<QWidget> background_host;
    QPointer<QWidget> background_layer;
};

} // namespace DesktopTheme
