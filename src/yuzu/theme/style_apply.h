// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>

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
    // `style.sheet`: the validated .qss file, the colors of its @name@ tokens and the package's
    // validated files its url(...) images resolve through ("package:<path>" keys).
    std::optional<std::filesystem::path> sheet;
    std::map<std::string, std::string, std::less<>> sheet_tokens;
    std::map<std::string, std::filesystem::path, std::less<>> sheet_images;
};

// The package sheet of `files` with its tokens and images resolved, or empty without one. Each url
// becomes the validated file's absolute path; anything the validator would refuse is left out and
// logged.
[[nodiscard]] QString PackageSheet(const StyleFiles& files);

class StyleApplier {
public:
    // `title_bar(dark)` is told the appearance the window should use: a value for a themed UI layer,
    // nullopt to follow the application setting again.
    // `available_styles` lists the Qt style names of this build (QStyleFactory::keys() by default).
    // `structure` is the application's structural sheet (structure.qss): it goes under every theme,
    // with its tokens filled for the active surface (StructureSheet). Empty adds nothing.
    explicit StyleApplier(std::function<void(std::optional<bool> dark)> title_bar = {},
                          std::function<QStringList()> available_styles = {},
                          QString structure = {});
    ~StyleApplier();

    // The application's own colors, the fallback for roles a package omits.
    [[nodiscard]] StyleBase Base() const;

    // "Is it dark?" of the active UI style: the relative luminance of its surface, or of the
    // application's own window color when no package style is on (the system colors).
    [[nodiscard]] bool IsDark() const;
    // True while the UI layer declares no look, so the system palette is what shows.
    [[nodiscard]] bool FollowsSystem() const {
        return !ui_style.has_value();
    }

    // Sets the Qt icon theme of the whole application to one embedded set (manifest.h IconSets).
    static void ApplyIconSet(IconSet set);
    [[nodiscard]] static QString IconThemeName(IconSet set);

    // The structural sheet with its status colors for a dark or a light surface.
    [[nodiscard]] static QString StructureSheet(const QString& structure, bool dark);

    // For a change of the application's own look (UpdateUITheme): Restore() puts the saved palette,
    // font and style back (not the sheet: the caller writes it), the caller changes them, and Rebase()
    // takes what is there now, the QSS file included, as the new original and applies the active
    // package on top again. With no package active Restore() does nothing and Rebase() records, then
    // puts the structural sheet back for the new colors and tells the title bar.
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
    void PutOriginalsBack();
    // base_sheet, then the structural sheet for `dark`, each line-separated when present.
    QString ComposedBase(bool dark) const;
    QFont LoadFont(const ResolvedStyle& style, const std::optional<std::filesystem::path>& file,
                   const QFont& base, int& font_id);

    std::function<void(std::optional<bool>)> title_bar;
    std::function<QStringList()> available_styles;
    QPalette original_palette;
    QFont original_font;
    QString original_style_name;
    QString current_style_name;
    QString base_sheet;
    QString structure;
    int ui_font_id = -1;
    int library_font_id = -1;
    std::optional<ResolvedStyle> ui_style;
    StyleFiles ui_files;
    QPointer<QWidget> background_host;
    QPointer<QWidget> background_layer;
};

} // namespace DesktopTheme
