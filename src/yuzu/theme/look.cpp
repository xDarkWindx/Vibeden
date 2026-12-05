// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/look.h"

#include <utility>

#include <QFontDatabase>
#include <QPainter>
#include <QRect>
#include <qdrawutil.h>

#include "common/logging.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/leaves.h"
#include "yuzu/theme/path_util.h"
#include "yuzu/theme/style.h"

namespace DesktopTheme {

LookFonts::LookFonts(LookFonts&& other) noexcept
    : ids(std::exchange(other.ids, {})), families(std::exchange(other.families, {})) {}

LookFonts& LookFonts::operator=(LookFonts&& other) noexcept {
    if (this != &other) {
        Release();
        ids = std::exchange(other.ids, {});
        families = std::exchange(other.families, {});
    }
    return *this;
}

LookFonts::~LookFonts() {
    Release();
}

void LookFonts::Release() {
    for (const int id : ids) {
        QFontDatabase::removeApplicationFont(id);
    }
    ids.clear();
    families.clear();
}

void LookFonts::RegisterOne(const Look& look, const std::string& path, const ResourceMap& resources,
                            const std::string& package) {
    if (look.font.empty() || families.contains(look.font)) {
        return;
    }
    const auto file = resources.find("font:" + look.font);
    if (file == resources.end()) {
        return; // a family name, not a file of the package
    }
    const int id = QFontDatabase::addApplicationFont(QStringFromPath(file->second));
    const auto loaded = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList{};
    if (loaded.isEmpty()) {
        if (id >= 0) {
            QFontDatabase::removeApplicationFont(id);
        }
        LOG_ERROR(Frontend, "Theme '{}' {}.font: the font file {} could not be loaded; the layer's font stays",
                  package, path, Utf8FromPath(file->second));
        return;
    }
    ids.push_back(id);
    families.emplace(look.font, loaded.front());
}

void LookFonts::Register(const Node& root, std::string_view base_path, const ResourceMap& resources,
                         const std::string& package) {
    const auto walk = [&](const auto& self, const Node& node, const std::string& path) -> void {
        if (node.look) {
            RegisterOne(*node.look, path + ".look", resources, package);
        }
        if (node.title_bar.look) {
            RegisterOne(*node.title_bar.look, path + ".titleBar.look", resources, package);
        }
        for (std::size_t i = 0; i < node.row_fields.size(); ++i) {
            if (node.row_fields[i].look) {
                RegisterOne(*node.row_fields[i].look, path + ".rowFields[" + std::to_string(i) + "].look",
                            resources, package);
            }
        }
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            self(self, node.children[i], path + ".children[" + std::to_string(i) + "]");
        }
    };
    walk(walk, root, std::string(base_path));
}

QString LookFamily(const Look& look, const LeafContext& context) {
    if (look.font.empty()) {
        return {};
    }
    if (const auto family = context.look_families.find(look.font); family != context.look_families.end()) {
        return family->second;
    }
    // A file that did not load (logged by LookFonts) keeps the inherited family.
    return context.resources.contains("font:" + look.font) ? QString{} : QString::fromStdString(look.font);
}

QFont LookFont(const Look& look, const QFont& base, const LeafContext& context) {
    QFont font = base;
    if (const QString family = LookFamily(look, context); !family.isEmpty()) {
        font.setFamily(family);
    }
    if (look.size > 0) {
        font.setPointSize(look.size);
    }
    return font;
}

std::optional<QColor> LookColor(const std::optional<std::string>& hex) {
    if (!hex) {
        return std::nullopt;
    }
    const auto rgba = ParseHex(*hex);
    if (!rgba) {
        return std::nullopt;
    }
    return QColor(rgba->r, rgba->g, rgba->b, rgba->a);
}

QImage LookImage(const std::string& relative, const LeafContext& context, const std::string& path,
                 std::vector<std::string>& notes) {
    const auto file = context.resources.find("package:" + relative);
    std::string error = "not among the package's validated files";
    QImage image;
    if (file != context.resources.end()) {
        image = ReadPackageImage(file->second, error);
    }
    if (image.isNull()) {
        notes.push_back(path + ": not drawn (" + error + ")");
    }
    return image;
}

void PaintNineSlice(QPainter& painter, const QRect& target, const QImage& image,
                    const std::array<int, 4>& slice) {
    if (image.isNull()) {
        return;
    }
    const QMargins cut(slice[3], slice[0], slice[1], slice[2]);
    qDrawBorderPixmap(&painter, target, cut, QPixmap::fromImage(image), image.rect(), cut,
                      QTileRules(Qt::StretchTile));
}

namespace {

QString BorderImage(const Frame& frame, const LeafContext& context) {
    const auto file = context.resources.find("package:" + frame.image);
    if (file == context.resources.end()) {
        return {};
    }
    const QString url = QStringFromPath(file->second).replace(QLatin1Char('\\'), QLatin1Char('/'));
    const auto& cut = frame.slice;
    return QStringLiteral(" border-image: url(\"%1\") %2 %3 %4 %5 stretch stretch;"
                          " border-width: %2px %3px %4px %5px;")
        .arg(url)
        .arg(cut[0])
        .arg(cut[1])
        .arg(cut[2])
        .arg(cut[3]);
}

} // namespace

QString ActionsLookSheet(const Look& look, const LeafContext& context) {
    QString normal;
    if (look.frame) {
        normal += BorderImage(*look.frame, context);
    }
    const auto color = LookColor(look.color);
    if (color) {
        normal += QStringLiteral(" color: %1;").arg(color->name(QColor::HexArgb));
    }
    if (const auto background = LookColor(look.background)) {
        normal += QStringLiteral(" background: %1;").arg(background->name(QColor::HexArgb));
    }
    const int vpad = look.padding.value_or(2);
    const int hpad = std::max(4, vpad + 4);
    if (look.padding) {
        normal += QStringLiteral(" padding: %1px %2px;").arg(vpad).arg(hpad);
    }
    QString sheet;
    if (!normal.isEmpty()) {
        sheet += QStringLiteral("QToolButton {%1 }\n").arg(normal);
    }
    sheet += QStringLiteral(
                 "QToolButton[popupMode=\"2\"] { padding-right: %1px; }\n"
                 "QToolButton::menu-indicator { subcontrol-position: right center;"
                 " subcontrol-origin: padding; right: 3px; width: 8px; height: 8px; }\n")
                 .arg(hpad + 12);
    if (color) {
        QColor muted = *color;
        muted.setAlphaF(muted.alphaF() * 0.45);
        sheet += QStringLiteral("QToolButton:disabled { color: rgba(%1, %2, %3, %4); }\n")
                     .arg(muted.red())
                     .arg(muted.green())
                     .arg(muted.blue())
                     .arg(muted.alpha());
    }
    if (look.pressed_frame) {
        sheet += QStringLiteral("QToolButton:pressed, QToolButton:checked {%1 }\n")
                     .arg(BorderImage(*look.pressed_frame, context));
    }
    return sheet;
}

} // namespace DesktopTheme
