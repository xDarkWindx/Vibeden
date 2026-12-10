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
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QModelIndex>
#include <QPainter>
#include <QString>

#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/model.h"
#include "yuzu/theme/manifest.h"

// The look of one row field (8.8 item 1), resolved by ThemeHost: an empty family and a zero size keep
// the view's font; the color is that of an entry that is not selected.
struct FieldLook {
    QString family;
    int point_size = 0;
    std::optional<QColor> color;
};

// How a themed collection paints its entries: the row fields of the collection node and the layer
// colors, resolved once per theme swap (ThemeHost) and read by the card and row delegates.
// `cardLook` of a collection: the card's own fills, the selected card's ring and glow, and the art's
// inset. With it a collection without row fields still paints themed (art-only) cards.
struct CardLook {
    QColor fill = Qt::transparent;
    QColor hover_fill = Qt::transparent;
    QColor selected_fill = Qt::transparent;
    QColor ring = Qt::transparent;
    QColor glow = Qt::transparent;
    int ring_width = 0;
    int padding = 8;
    [[nodiscard]] QString Key() const {
        return QStringLiteral("%1.%2.%3.%4.%5.%6.%7")
            .arg(fill.rgba()).arg(hover_fill.rgba()).arg(selected_fill.rgba()).arg(ring.rgba())
            .arg(glow.rgba()).arg(ring_width).arg(padding);
    }
};

struct CardStyle {
    // Row fields were declared: cards become cover cards with these fields under the art, rows show
    // them on their lines. Without them the Classic cards and rows are painted as before.
    std::vector<DesktopTheme::RowField> fields;
    std::vector<FieldLook> field_looks; // parallel to `fields`; shorter means no look
    bool card_rows = false;
    QColor surface, border, text, text_muted, accent;
    std::optional<std::array<QColor, 2>> gradient; // accentGradient
    QColor on_gradient; // text on a selected card's gradient, sampled along it (4b-D3)
    int glow = 0;                                  // focusGlow, logical pixels
    int art_radius = 0;                            // the collection's artRadius (8.8 item 3)
    int card_size = 0; // cardSize (8.8 item 4): art width, DesktopTheme::CardSizeFit, 0 the icon size
    int radius = 10;
    QImage frame;                                  // nine-slice frame, already decoded
    std::array<int, 4> slice{};                    // top, right, bottom, left
    std::optional<CardLook> look;                  // cardLook
    double card_scale = 1.0; // the card-size-* commands: a factor on the art's width

    [[nodiscard]] bool Themed() const {
        return !fields.empty() || look.has_value();
    }
    [[nodiscard]] bool HasIconField() const {
        for (const auto& field : fields) {
            if (field.field == "icon") {
                return true;
            }
        }
        return false;
    }
    // The font of field `i`: `base` with its look's family and size.
    [[nodiscard]] QFont FieldFont(std::size_t i, const QFont& base) const {
        QFont font = base;
        if (i < field_looks.size()) {
            if (!field_looks[i].family.isEmpty()) {
                font.setFamily(field_looks[i].family);
            }
            if (field_looks[i].point_size > 0) {
                font.setPointSize(field_looks[i].point_size);
            }
        }
        return font;
    }
    [[nodiscard]] std::optional<QColor> FieldColor(std::size_t i) const {
        return i < field_looks.size() ? field_looks[i].color : std::nullopt;
    }
    // The text lines the fields fill (the icon is drawn, not written): 1 or 2, 0 without fields.
    [[nodiscard]] int TextLines() const {
        int lines = 0;
        for (const auto& field : fields) {
            if (field.field != "icon") {
                lines = std::max(lines, field.line);
            }
        }
        return lines;
    }
    // The height of text line `line`: the tallest font of its fields, `base` when it has none.
    [[nodiscard]] int LineHeight(int line, const QFont& base) const {
        int height = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (fields[i].line == line && fields[i].field != "icon") {
                height = std::max(height, QFontMetrics(FieldFont(i, base)).lineSpacing());
            }
        }
        return height > 0 ? height : QFontMetrics(base).lineSpacing();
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

// Draws text line `line` of the entry at `index` in `rect`: the start fields from the left (the last
// one that does not fit is elided), the end fields from the right, each in its own font and in
// `color(i)`. False when the line has no text.
template <typename ColorOf>
bool DrawFieldLine(QPainter& painter, const QRect& rect, int line, const CardStyle& style,
                   const QModelIndex& index, int ordinal, const QFont& base, ColorOf color) {
    struct Part {
        std::size_t field;
        QString text;
    };
    std::vector<Part> start, end;
    for (std::size_t i = 0; i < style.fields.size(); ++i) {
        const auto& field = style.fields[i];
        if (field.line != line || field.field == "icon") {
            continue;
        }
        auto text = RowFieldText(index, field.field, ordinal);
        if (!text.isEmpty()) {
            (field.align == DesktopTheme::Align::End ? end : start).push_back({i, std::move(text)});
        }
    }
    if (start.empty() && end.empty()) {
        return false;
    }
    const int gap = QFontMetrics(base).horizontalAdvance(QStringLiteral("  "));
    int right = rect.right() + 1;
    for (auto part = end.rbegin(); part != end.rend(); ++part) {
        const QFont font = style.FieldFont(part->field, base);
        const int width = QFontMetrics(font).horizontalAdvance(part->text);
        painter.setFont(font);
        painter.setPen(color(part->field));
        painter.drawText(QRect(right - width, rect.top(), width, rect.height()),
                         Qt::AlignRight | Qt::AlignVCenter, part->text);
        right -= width + gap;
    }
    int left = rect.left();
    for (const auto& part : start) {
        const int room = right - left;
        if (room <= 0) {
            break;
        }
        const QFont font = style.FieldFont(part.field, base);
        const QFontMetrics metrics(font);
        const QString shown = metrics.elidedText(part.text, Qt::ElideRight, room);
        painter.setFont(font);
        painter.setPen(color(part.field));
        painter.drawText(QRect(left, rect.top(), room, rect.height()), Qt::AlignLeft | Qt::AlignVCenter,
                         shown);
        left += metrics.horizontalAdvance(shown) + gap;
    }
    return true;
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
