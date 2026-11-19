// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/style_apply.h"

#include <QApplication>
#include <QColor>
#include <QFontDatabase>
#include <QWidget>

#include "common/logging.h"

namespace DesktopTheme {
namespace {

QColor ToQColor(Rgba c) {
    return QColor(c.r, c.g, c.b, c.a);
}

QString Css(Rgba c) {
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.r).arg(c.g).arg(c.b).arg(c.a);
}

Rgba FromQColor(const QColor& c) {
    return {static_cast<std::uint8_t>(c.red()), static_cast<std::uint8_t>(c.green()),
            static_cast<std::uint8_t>(c.blue()), static_cast<std::uint8_t>(c.alpha())};
}

int Padding(Density density) {
    switch (density) {
    case Density::Compact:
        return 2;
    case Density::Large:
        return 8;
    case Density::Normal:
        break;
    }
    return 4;
}

} // namespace

StyleApplier::StyleApplier(std::function<void(std::optional<bool>)> title_bar_)
    : title_bar(std::move(title_bar_)), original_palette(QApplication::palette()),
      original_font(QApplication::font()) {}

StyleApplier::~StyleApplier() {
    if (ui_font_id >= 0) {
        QFontDatabase::removeApplicationFont(ui_font_id);
    }
    if (library_font_id >= 0) {
        QFontDatabase::removeApplicationFont(library_font_id);
    }
}

StyleBase StyleApplier::Base() const {
    return {FromQColor(original_palette.color(QPalette::Window)),
            FromQColor(original_palette.color(QPalette::WindowText)),
            FromQColor(original_palette.color(QPalette::Highlight)),
            FromQColor(original_palette.color(QPalette::Highlight))};
}

void StyleApplier::SetBaseStyleSheet(const QString& sheet) {
    base_sheet = sheet;
    if (ui_style) {
        ApplyUi(ui_style, ui_font_file);
    }
}

QPalette StyleApplier::MakePalette(const ResolvedStyle& s, const QPalette& base) {
    QPalette palette = base;
    const auto set = [&](QPalette::ColorRole role, Rgba color) {
        palette.setColor(role, ToQColor(color));
    };
    const Rgba on_accent = OnColor(s.accent, s.text, s.surface);
    set(QPalette::Window, s.surface);
    set(QPalette::Base, s.surface);
    set(QPalette::AlternateBase, s.surface_alt);
    set(QPalette::Button, s.surface_alt);
    set(QPalette::WindowText, s.text);
    set(QPalette::Text, s.text);
    set(QPalette::ButtonText, s.text);
    set(QPalette::BrightText, s.text);
    set(QPalette::ToolTipBase, s.surface_alt);
    set(QPalette::ToolTipText, s.text);
    set(QPalette::PlaceholderText, s.text_muted);
    set(QPalette::Highlight, s.accent);
    set(QPalette::HighlightedText, on_accent);
    set(QPalette::Link, s.accent);
    set(QPalette::LinkVisited, s.text_muted);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        palette.setColor(QPalette::Disabled, role, ToQColor(s.text_muted));
    }
    return palette;
}

QString StyleApplier::MakeStyleSheet(const ResolvedStyle& s) {
    const int pad = Padding(s.density);
    QString sheet;
    sheet += QStringLiteral(
        "QLineEdit, QComboBox, QSpinBox, QPushButton, QToolButton {"
        " border: 1px solid %1; border-radius: %2px; padding: %3px; }\n"
        "QAbstractItemView { background: %4; alternate-background-color: %5; color: %6;"
        " border: 1px solid %1; selection-background-color: %7; selection-color: %8; outline: none; }\n"
        "QAbstractItemView::item { padding: %3px; }\n"
        "QHeaderView::section { background: %5; color: %6; border: 1px solid %1; padding: %3px; }\n"
        "QMenu { background: %4; color: %6; border: 1px solid %1; }\n"
        "QMenu::item:selected { background: %7; color: %8; }\n"
        "QToolTip { background: %5; color: %6; border: 1px solid %1; }\n")
                 .arg(Css(s.border))
                 .arg(s.radius)
                 .arg(pad)
                 .arg(Css(s.surface))
                 .arg(Css(s.surface_alt))
                 .arg(Css(s.text))
                 .arg(Css(s.accent))
                 .arg(Css(OnColor(s.accent, s.text, s.surface)));
    return sheet;
}

QFont StyleApplier::LoadFont(const ResolvedStyle& style,
                             const std::optional<std::filesystem::path>& file, const QFont& base,
                             int& font_id) {
    if (font_id >= 0) {
        QFontDatabase::removeApplicationFont(font_id);
        font_id = -1;
    }
    QFont font = base;
    QString family = QString::fromStdString(style.font);
    if (file) {
        // The file comes from the validated resource map: register it and use the family it holds.
        font_id = QFontDatabase::addApplicationFont(QString::fromStdString(file->string()));
        const auto families = QFontDatabase::applicationFontFamilies(font_id);
        if (families.isEmpty()) {
            LOG_WARNING(Frontend, "Theme font file could not be registered: {}", file->string());
            font_id = -1;
        } else {
            family = families.front();
        }
    }
    if (!family.isEmpty()) {
        font.setFamily(family);
    }
    return font;
}

void StyleApplier::ApplyUi(const std::optional<ResolvedStyle>& style,
                           const std::optional<std::filesystem::path>& font_file) {
    ui_style = style;
    ui_font_file = font_file;
    if (!style) {
        if (ui_font_id >= 0) {
            QFontDatabase::removeApplicationFont(ui_font_id);
            ui_font_id = -1;
        }
        QApplication::setPalette(original_palette);
        QApplication::setFont(original_font);
        qApp->setStyleSheet(base_sheet);
        if (title_bar) {
            title_bar(std::nullopt);
        }
        return;
    }
    QApplication::setFont(LoadFont(*style, font_file, original_font, ui_font_id));
    QApplication::setPalette(MakePalette(*style, original_palette));
    qApp->setStyleSheet(base_sheet + QLatin1Char('\n') + MakeStyleSheet(*style));
    if (title_bar) {
        title_bar(style->dark);
    }
}

void StyleApplier::ApplyLibrary(QWidget* root, const std::optional<ResolvedStyle>& style,
                                const std::optional<std::filesystem::path>& font_file) {
    if (!style) {
        if (library_font_id >= 0) {
            QFontDatabase::removeApplicationFont(library_font_id);
            library_font_id = -1;
        }
        root->setPalette(QPalette());
        root->setStyleSheet({});
        root->setFont(QFont());
        return;
    }
    root->setFont(LoadFont(*style, font_file, QApplication::font(), library_font_id));
    root->setPalette(MakePalette(*style, QApplication::palette()));
    root->setStyleSheet(MakeStyleSheet(*style));
}

} // namespace DesktopTheme
