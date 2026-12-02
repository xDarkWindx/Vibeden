// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/game_row.h"

#include <algorithm>

#include <QApplication>
#include <QPainter>

namespace {

constexpr int RowPadding = 6;

bool IsGame(const QModelIndex& index) {
    return index.data(GameListItem::TypeRole).value<GameListItemType>() == GameListItemType::Game;
}

} // namespace

GameRowDelegate::GameRowDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void GameRowDelegate::SetStyle(CardStyle style_) {
    style = std::move(style_);
    decor.Clear();
}

void GameRowDelegate::SetOrdinal(std::function<int(const QModelIndex&)> ordinal_of_) {
    ordinal_of = std::move(ordinal_of_);
}

int GameRowDelegate::Lines() const {
    int lines = 1;
    for (const auto& field : style.fields) {
        if (field.field != "icon") {
            lines = std::max(lines, field.line);
        }
    }
    return lines;
}

QStringList GameRowDelegate::LineTexts(const QModelIndex& index) const {
    QStringList lines(Lines());
    if (!IsGame(index)) {
        // Folders, favorites and the add-folder entry keep their own text.
        lines[0] = index.data(Qt::DisplayRole).toString();
        return lines;
    }
    const int ordinal = ordinal_of ? ordinal_of(index) : index.row() + 1;
    if (style.fields.empty()) {
        lines[0] = RowFieldText(index, "title", ordinal);
        return lines;
    }
    QStringList end(Lines());
    for (const auto& field : style.fields) {
        if (field.field == "icon") {
            continue;
        }
        const auto text = RowFieldText(index, field.field, ordinal);
        if (text.isEmpty()) {
            continue;
        }
        auto& side = field.align == DesktopTheme::Align::End ? end[field.line - 1]
                                                             : lines[field.line - 1];
        side += (side.isEmpty() ? QString{} : QStringLiteral("  ")) + text;
    }
    for (int line = 0; line < lines.size(); ++line) {
        if (!end[line].isEmpty()) {
            lines[line] += QLatin1Char('\t') + end[line];
        }
    }
    return lines;
}

QSize GameRowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    int text_height = 0;
    for (int line = 1; line <= Lines(); ++line) {
        text_height += style.LineHeight(line, option.font);
    }
    const int icon = IsGame(index) ? style.IconFieldSize() : 0;
    return {option.rect.width() > 0 ? option.rect.width() : 200,
            std::max(text_height, icon) + RowPadding * 2};
}

void GameRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                            const QModelIndex& index) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const bool selected = opt.state & QStyle::State_Selected;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const qreal dpr = painter->device() != nullptr ? painter->device()->devicePixelRatioF() : 1.0;
    if (style.card_rows) {
        const bool hovered = opt.state & QStyle::State_MouseOver;
        const QRect card = opt.rect.adjusted(2, 1, -2, -1);
        painter->drawPixmap(card.topLeft(), decor.Get(card.size(), dpr, selected, style, false, hovered));
    } else {
        // The view's own selection and hover background, without its text and icon.
        opt.text.clear();
        opt.icon = QIcon();
        const QWidget* widget = option.widget;
        QStyle* qstyle = widget != nullptr ? widget->style() : QApplication::style();
        qstyle->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
    }
    int left = opt.rect.left() + RowPadding;
    const int icon_size = IsGame(index) ? style.IconFieldSize() : 0;
    if (icon_size > 0) {
        QPixmap art = index.data(GameListItemPath::ArtRole).value<QPixmap>();
        if (art.isNull()) {
            // No decoded icon (yet, or the entry has none): the default icon of the list.
            art = index.data(Qt::DecorationRole).value<QPixmap>();
        }
        const QRect icon_rect(left, opt.rect.top() + (opt.rect.height() - icon_size) / 2, icon_size,
                              icon_size);
        if (!art.isNull()) {
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            QSizeF fit = art.deviceIndependentSize();
            fit.scale(icon_rect.size(), Qt::KeepAspectRatio);
            painter->drawPixmap(QRectF(QPointF(icon_rect.left() + (icon_size - fit.width()) / 2,
                                               icon_rect.top() + (icon_size - fit.height()) / 2),
                                       fit),
                                art, QRectF(QPointF(0, 0), art.size()));
        }
        left += icon_size + RowPadding;
    }
    const QColor background = selected ? (style.gradient ? (*style.gradient)[0] : style.accent)
                                       : style.surface;
    // On the selected gradient, the text chosen over the whole gradient (4b-D3).
    const QColor main_text = style.card_rows && selected
                                 ? (style.gradient && style.on_gradient.isValid()
                                        ? style.on_gradient
                                        : ReadableOn(background, style.text, style.surface))
                                 : opt.palette.color(selected ? QPalette::HighlightedText
                                                              : QPalette::Text);
    const auto line_color = [&](int line) {
        return line == 1 || selected ? main_text
                                     : (style.text_muted.isValid() ? style.text_muted : main_text);
    };
    const int right_bound = option.widget != nullptr
                                ? std::min(opt.rect.right(), option.widget->contentsRect().right())
                                : opt.rect.right();
    const int width = std::max(0, right_bound - (RowPadding + 4) - left);
    if (IsGame(index) && !style.fields.empty()) {
        // Each field in its own font; a field's look colors it when the row is not selected (8.8).
        int text_height = 0;
        for (int line = 1; line <= Lines(); ++line) {
            text_height += style.LineHeight(line, opt.font);
        }
        const int ordinal = ordinal_of ? ordinal_of(index) : index.row() + 1;
        int top = opt.rect.top() + (opt.rect.height() - text_height) / 2;
        for (int line = 1; line <= Lines(); ++line) {
            const int height = style.LineHeight(line, opt.font);
            DrawFieldLine(*painter, QRect(left, top, width, height), line, style, index, ordinal, opt.font,
                          [&](std::size_t i) {
                              return selected ? main_text : style.FieldColor(i).value_or(line_color(line));
                          });
            top += height;
        }
        painter->restore();
        return;
    }
    // Folders, favorites, the add-folder entry and rows without fields: the view's font.
    const QFontMetrics metrics(opt.font);
    const QStringList lines = LineTexts(index);
    const int top = opt.rect.top() + (opt.rect.height() - lines.size() * metrics.lineSpacing()) / 2;
    painter->setFont(opt.font);
    for (int line = 0; line < lines.size(); ++line) {
        const QRect text_rect(left, top + line * metrics.lineSpacing(), width, metrics.lineSpacing());
        const auto parts = lines[line].split(QLatin1Char('\t'));
        painter->setPen(line_color(line + 1));
        painter->drawText(text_rect, Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(parts.value(0), Qt::ElideRight, text_rect.width()));
        if (parts.size() > 1) {
            painter->drawText(text_rect, Qt::AlignRight | Qt::AlignVCenter, parts[1]);
        }
    }
    painter->restore();
}

GameRowList::GameRowList(QWidget* parent) : QListView(parent) {
    delegate = new GameRowDelegate(this);
    setItemDelegate(delegate);
    setViewMode(QListView::ListMode);
    setResizeMode(QListView::Adjust);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setAlternatingRowColors(true);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setContextMenuPolicy(Qt::CustomContextMenu);
}
