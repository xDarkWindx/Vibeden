// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <QColor>
#include <QImage>
#include <QModelIndex>
#include <QString>

#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/model.h"
#include "yuzu/theme/manifest.h"

// How a themed collection paints its entries: the row fields of the collection node and the layer
// colors, resolved once per theme swap (ThemeHost) and read by the card and row delegates.
struct CardStyle {
    // Row fields were declared: cards become cover cards with these fields under the art, rows show
    // them on their lines. Without them the Classic cards and rows are painted as before.
    std::vector<DesktopTheme::RowField> fields;
    bool card_rows = false;
    QColor surface, border, text, text_muted, accent;
    std::optional<std::array<QColor, 2>> gradient; // accentGradient
    QColor on_gradient; // text on a selected card's gradient, sampled along it (4b-D3)
    int glow = 0;                                  // focusGlow, logical pixels
    int radius = 10;
    QImage frame;                                  // nine-slice frame, already decoded
    std::array<int, 4> slice{};                    // top, right, bottom, left

    [[nodiscard]] bool Themed() const {
        return !fields.empty();
    }
    [[nodiscard]] bool HasIconField() const {
        for (const auto& field : fields) {
            if (field.field == "icon") {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] int IconFieldSize() const {
        for (const auto& field : fields) {
            if (field.field == "icon") {
                return field.size;
            }
        }
        return 0;
    }
};

// The text of one row field for the entry at `index` (a view index of the tree or the projection; both
// forward the roles and keep the columns). `ordinal` is the entry's 1-based visible position.
inline QString RowFieldText(const QModelIndex& index, const std::string& field, int ordinal) {
    if (field == "title") {
        const auto title = index.data(GameListItemPath::TitleRole).toString();
        return title.isEmpty() ? index.data(Qt::DisplayRole).toString().section(QLatin1Char('\n'), 0, 0)
                               : title;
    }
    if (field == "programId") {
        const auto id = index.data(GameListItemPath::ProgramIdRole).toULongLong();
        return id == 0 ? QString{} : QStringLiteral("%1").arg(id, 16, 16, QLatin1Char('0')).toUpper();
    }
    if (field == "fileType") {
        return index.data(GameListItemPath::FileTypeRole).toString();
    }
    if (field == "size") {
        return index.siblingAtColumn(GameListModel::COLUMN_SIZE).data(Qt::DisplayRole).toString();
    }
    if (field == "playTime") {
        return index.siblingAtColumn(GameListModel::COLUMN_PLAY_TIME).data(Qt::DisplayRole).toString();
    }
    if (field == "ordinal") {
        return ordinal > 0 ? QString::number(ordinal) : QString{};
    }
    return {}; // "icon" is drawn, not written
}

// Whichever of `first` and `second` reads better on `background` (WCAG relative luminance).
inline QColor ReadableOn(const QColor& background, const QColor& first, const QColor& second) {
    const auto luminance = [](const QColor& c) {
        const auto linear = [](float v) {
            return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * linear(c.redF()) + 0.7152f * linear(c.greenF()) + 0.0722f * linear(c.blueF());
    };
    const auto ratio = [&](const QColor& a, const QColor& b) {
        const float la = luminance(a);
        const float lb = luminance(b);
        return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
    };
    return ratio(background, first) >= ratio(background, second) ? first : second;
}
