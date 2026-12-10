// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QCache>
#include <QPixmap>
#include <QStyledItemDelegate>

#include "yuzu/game/row_fields.h"

// The background of a themed card or row: fill, border, the accent gradient and the focus glow of a
// selected entry, and the nine-slice frame, rendered once per (physical size, state, style) and then
// only blitted. Nothing of it is computed per frame (4.0b, 4.0d).
class CardDecorCache {
public:
    // `glow_room`: the body is inset by the style's glow whether selected or not (cover cards,
    // whose content must not move when the glow appears); rows leave it off.
    [[nodiscard]] QPixmap Get(QSize logical, qreal dpr, bool selected, const CardStyle& style,
                              bool glow_room = false, bool hovered = false);
    void Clear() {
        cache.clear();
    }
    // How many backgrounds were rendered (not served from the cache).
    [[nodiscard]] int Renders() const {
        return renders;
    }

private:
    QCache<QString, QPixmap> cache{8 * 1024}; // cost in KiB: 8 MiB of backgrounds at most
    int renders = 0;
};

/**
 * A stylized "card"-like delegate for the game grid view.
 * Adapted from QML
 */
class GameCard : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit GameCard(QObject* parent = nullptr);

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    QRect getCardRect(const QStyleOptionViewItem &option, const QModelIndex &index) const;

    bool hitTest(const QPoint& point, const QModelIndex& index,
                 const QWidget* widget, const QRect& cellRect) const;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setSize(const QSize& newSize, const QSize& contentSize, const int padding, const int columns);

    // A themed collection (row fields declared) paints cover cards; otherwise the Classic card.
    void SetStyle(CardStyle style);
    [[nodiscard]] const CardStyle& Style() const {
        return card_style;
    }
    // The logical size of the art of a themed card, which is also what the cards ask the media
    // provider for (times the screen scale); the content size adds the field lines and margins.
    [[nodiscard]] QSize ArtSize() const;
    [[nodiscard]] QSize ThemedContentSize(const QFont& font) const;
    // The height a themed card adds to its art: margins and the field lines in their fonts.
    [[nodiscard]] int TextChrome(const QFont& font) const;
    // cardSize "fit" (8.8 item 4): the height a card may take, so that its art shrinks to leave room for
    // the fields and the glow.
    void SetFitHeight(int height, const QFont& font);
    [[nodiscard]] const CardDecorCache& Decor() const {
        return decor;
    }

private:
    void PaintThemed(QPainter* painter, const QStyleOptionViewItem& option,
                     const QModelIndex& index) const;

    static constexpr int cardMargin = 8;
    // The themed card's inset of the art and text: cardLook's padding, else cardMargin.
    [[nodiscard]] int Margin() const {
        return card_style.look ? card_style.look->padding : cardMargin;
    }

    QSize m_size;
    QSize m_contentSize;
    int m_padding;
    int m_columns;
    CardStyle card_style;
    int fit_art_height = 0; // cardSize "fit": the art height the last SetFitHeight left
    mutable CardDecorCache decor;
};
