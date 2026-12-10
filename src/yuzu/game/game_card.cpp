// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>

#include <QPainter>
#include <QPainterPath>
#include <qdrawutil.h>
#include "game_card.h"
#include "qt_common/config/uisettings.h"

QPixmap CardDecorCache::Get(QSize logical, qreal dpr, bool selected, const CardStyle& s,
                            bool glow_room, bool hovered) {
    if (logical.isEmpty()) {
        return {};
    }
    const bool hover = !selected && hovered;
    const QString key = QStringLiteral("%1x%2@%3|%4|%5|%6|%7|%8|%9|%10|%11|%12|%13")
                            .arg(logical.width())
                            .arg(logical.height())
                            .arg(dpr)
                            .arg(selected)
                            .arg(hover)
                            .arg(s.surface.rgba())
                            .arg(s.border.rgba())
                            .arg(s.accent.rgba())
                            .arg(s.gradient ? (*s.gradient)[0].rgba() ^ ((*s.gradient)[1].rgba() << 1) : 0U)
                            .arg(s.radius)
                            .arg(selected ? s.glow : 0)
                            .arg(glow_room ? s.glow : 0)
                            .arg(s.frame.cacheKey()) +
                        (s.look ? s.look->Key() : QString{});
    if (const auto* hit = cache.object(key)) {
        return *hit;
    }
    ++renders;
    const QSize physical(std::max(1, qRound(logical.width() * dpr)),
                         std::max(1, qRound(logical.height() * dpr)));
    QPixmap pixmap(physical);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const int glow = selected ? s.glow : 0;
    // With room for the glow the body keeps the same rectangle selected or not, so what is drawn
    // inside it (art, title) never moves nor reaches the border; without it only the selected
    // body is inset (rows).
    const int inset = glow_room ? s.glow : glow;
    const QRectF card = QRectF(QPointF(0, 0), QSizeF(logical)).adjusted(inset + 0.5, inset + 0.5,
                                                                         -inset - 0.5, -inset - 0.5);
    const QColor glow_color = s.gradient ? (*s.gradient)[0] : s.accent;
    for (int ring = s.look ? 0 : glow; ring >= 1; --ring) {
        // Fading rings outside the card: a soft glow without a blur pass.
        QColor c = glow_color;
        c.setAlphaF(0.45f * (1.0f - static_cast<float>(ring) / static_cast<float>(glow + 1)));
        painter.setPen(QPen(c, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(card.adjusted(-ring, -ring, ring, ring), s.radius + ring,
                                s.radius + ring);
    }
    if (s.look) {
        // cardLook: a soft glow of its own color, then the fill and the ring of the state.
        const auto& look = *s.look;
        if (selected && look.glow.alpha() > 0) {
            for (int ring = glow; ring >= 1; --ring) {
                QColor c = look.glow;
                const float t = 1.0f - static_cast<float>(ring) / static_cast<float>(glow + 1);
                c.setAlphaF(look.glow.alphaF() * t * t);
                painter.setPen(QPen(c, 2.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(card.adjusted(-ring, -ring, ring, ring), s.radius + ring,
                                        s.radius + ring);
            }
        }
        const QColor fill = selected ? look.selected_fill : hover ? look.hover_fill : look.fill;
        const int width = selected ? look.ring_width : 0;
        painter.setPen(width > 0 ? QPen(look.ring, width) : QPen(Qt::NoPen));
        painter.setBrush(fill);
        const qreal half = width / 2.0;
        painter.drawRoundedRect(card.adjusted(half - 0.5, half - 0.5, -half + 0.5, -half + 0.5),
                                s.radius, s.radius);
        painter.end();
        auto* stored = new QPixmap(pixmap);
        cache.insert(key, stored, std::max(1, physical.width() * physical.height() * 4 / 1024));
        return pixmap;
    }
    if (!s.frame.isNull()) {
        const auto& cut = s.slice;
        qDrawBorderPixmap(&painter, card.toAlignedRect(), QMargins(cut[3], cut[0], cut[1], cut[2]),
                          QPixmap::fromImage(s.frame));
    } else {
        QBrush fill(s.surface);
        QPen pen(s.border, 1);
        if (selected && s.gradient) {
            QLinearGradient gradient(card.topLeft(), card.topRight());
            gradient.setColorAt(0, (*s.gradient)[0]);
            gradient.setColorAt(1, (*s.gradient)[1]);
            fill = QBrush(gradient);
            pen = QPen(QBrush(gradient), 2);
        } else if (selected) {
            fill = QBrush(s.accent);
            pen = QPen(s.accent.lighter(130), 2);
        } else if (hover) {
            const QColor tint = s.accent.isValid() ? s.accent : s.text;
            const auto blend = [](const QColor& a, const QColor& b, qreal t) {
                return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                                        a.greenF() + (b.greenF() - a.greenF()) * t,
                                        a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF());
            };
            fill = QBrush(blend(s.surface, tint, 0.12));
            pen = QPen(blend(s.border, tint, 0.55), 1.5);
        }
        painter.setPen(pen);
        painter.setBrush(fill);
        painter.drawRoundedRect(card, s.radius, s.radius);
    }
    painter.end();
    auto* stored = new QPixmap(pixmap);
    cache.insert(key, stored, std::max(1, physical.width() * physical.height() * 4 / 1024));
    return pixmap;
}

GameCard::GameCard(QObject* parent) : QStyledItemDelegate{parent} {
    setObjectName("GameCard");
}

void GameCard::SetStyle(CardStyle style) {
    card_style = std::move(style);
    decor.Clear();
}

QSize GameCard::ArtSize() const {
    // Cover art is portrait; a card with an `icon` field shows the game's square icon instead. The
    // collection's cardSize sets the art's width, or with "fit" its height from the strip; without it
    // the configured icon size does (zero, "no icons", still needs one).
    const bool square = card_style.HasIconField();
    if (card_style.card_size == DesktopTheme::CardSizeFit && fit_art_height > 0) {
        return {square ? fit_art_height : std::max(1, fit_art_height * 3 / 4), fit_art_height};
    }
    const int base = card_style.card_size > 0
                         ? card_style.card_size
                         : std::max(96, static_cast<int>(UISettings::values.game_icon_size.GetValue()));
    const int width = std::max(32, static_cast<int>(std::lround(base * card_style.card_scale)));
    return {width, square ? width : width * 4 / 3};
}

void GameCard::SetFitHeight(int height, const QFont& font) {
    // Never below a thumbnail: a strip too low for it cuts the card instead of drawing a speck.
    fit_art_height = std::max(48, height - TextChrome(font) - card_style.glow * 2);
}

QSize GameCard::ThemedContentSize(const QFont& font) const {
    const QSize art = ArtSize();
    // The focus glow lives inside the cell, around the body (PaintThemed): it adds to the size
    // instead of eating into the art and the title.
    const int glow = card_style.glow;
    return {art.width() + Margin() * 2 + glow * 2, art.height() + TextChrome(font) + glow * 2};
}

int GameCard::TextChrome(const QFont& font) const {
    const int lines = card_style.TextLines();
    int height = Margin() * 2 + (lines > 0 ? Margin() : 0);
    for (int line = 1; line <= lines; ++line) {
        height += card_style.LineHeight(line, font);
    }
    return height;
}

void GameCard::PaintThemed(QPainter* painter, const QStyleOptionViewItem& option,
                           const QModelIndex& index) const {
    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    const QRect card = getCardRect(option, index);
    const qreal dpr = painter->device() != nullptr ? painter->device()->devicePixelRatioF() : 1.0;
    painter->drawPixmap(card.topLeft(), decor.Get(card.size(), dpr, selected, card_style, true, hovered));

    // Art and title sit in the body, which leaves the glow's room around it.
    const QRect body = card.adjusted(card_style.glow, card_style.glow, -card_style.glow, -card_style.glow);
    const QSize art_size = ArtSize();
    const int margin = Margin();
    const QRect art_rect(body.left() + margin, body.top() + margin,
                         body.width() - margin * 2, std::min(art_size.height(), body.height()));
    QPixmap art = index.data(GameListItemPath::ArtRole).value<QPixmap>();
    if (art.isNull()) {
        // No cover and no decoded icon yet: the entry's default icon keeps the card readable.
        art = index.data(Qt::DecorationRole).value<QPixmap>();
    }
    if (!art.isNull()) {
        QSizeF fit = art.deviceIndependentSize();
        fit.scale(art_rect.size(), Qt::KeepAspectRatio);
        const QPointF at(art_rect.left() + (art_rect.width() - fit.width()) / 2,
                         art_rect.top() + (art_rect.height() - fit.height()) / 2);
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (card_style.art_radius > 0) {
            painter->save();
            QPainterPath corners;
            corners.addRoundedRect(QRectF(at, fit), card_style.art_radius, card_style.art_radius);
            painter->setClipPath(corners, Qt::IntersectClip);
            painter->drawPixmap(QRectF(at, fit), art, QRectF(QPointF(0, 0), art.size()));
            painter->restore();
        } else {
            painter->drawPixmap(QRectF(at, fit), art, QRectF(QPointF(0, 0), art.size()));
        }
    }

    // The gradient's text was chosen over the whole gradient, not its first stop (4b-D3).
    const QColor on_card = !selected ? card_style.text
                           : card_style.gradient && card_style.on_gradient.isValid()
                               ? card_style.on_gradient
                               : ReadableOn(card_style.accent, card_style.text, card_style.surface);
    const int ordinal = index.row() + 1;
    int top = art_rect.bottom() + margin;
    for (int line = 1; line <= card_style.TextLines(); ++line) {
        const int height = card_style.LineHeight(line, option.font);
        const QRect text_rect(body.left() + margin, top, body.width() - margin * 2, height);
        top += height;
        // A field's look colors it when the card is not selected; a selected card's text reads on
        // its fill.
        DrawFieldLine(*painter, text_rect, line, card_style, index, ordinal, option.font, [&](std::size_t i) {
            if (selected) {
                return on_card;
            }
            return card_style.FieldColor(i).value_or(line == 1 ? on_card : card_style.text_muted);
        });
    }
}

void GameCard::paint(QPainter* painter, const QStyleOptionViewItem& option,
                     const QModelIndex& index) const {
    if (!index.isValid())
        return;

    if (card_style.Themed()) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        PaintThemed(painter, option, index);
        painter->restore();
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    constexpr int cardCornerRadius = 10;

    const QRect cardRect = getCardRect(option, index);

    QPalette palette = option.palette;
    QColor backgroundColor = palette.window().color();
    QColor borderColor = palette.dark().color();
    QColor textColor = palette.text().color();

    // highlight on select or hover
    if (option.state & QStyle::State_Selected) {
        backgroundColor = palette.highlight().color();
        borderColor = palette.highlight().color().lighter(150);
        textColor = palette.highlightedText().color();
    } else if (option.state & QStyle::State_MouseOver) {
        backgroundColor = backgroundColor.lighter(120);
    }

    painter->setBrush(backgroundColor);
    painter->setPen(QPen(borderColor, 1));
    painter->drawRoundedRect(cardRect, cardCornerRadius, cardCornerRadius);

    const u32 icon_size = UISettings::values.game_icon_size.GetValue();
    QPixmap icon_pixmap = index.data(Qt::DecorationRole).value<QPixmap>();

    QRect iconRect;
    if (!icon_pixmap.isNull()) {
        QSize scaled = icon_pixmap.size();
        scaled.scale(icon_size, icon_size, Qt::KeepAspectRatio);

        iconRect = {cardRect.left() + (cardRect.width() - scaled.width()) / 2,
                    cardRect.top() + cardMargin - 1, scaled.width(), scaled.height()};

        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

        painter->save();
        QPainterPath clip_path;
        clip_path.addRoundedRect(iconRect, cardCornerRadius, cardCornerRadius);
        painter->setClipPath(clip_path);
        painter->drawPixmap(iconRect, icon_pixmap);
        painter->restore();
    } else {
        iconRect = {cardRect.left() + cardMargin, cardRect.top() + cardMargin,
                    static_cast<int>(icon_size), static_cast<int>(icon_size)};
    }

    if (UISettings::values.show_game_name.GetValue()) {
        QRect textRect = cardRect;
        textRect.setTop(iconRect.bottom() + cardMargin);
        textRect.adjust(cardMargin, 0, -cardMargin, -cardMargin);

        QString title = index.data(Qt::DisplayRole).toString().split(QLatin1Char('\n')).first();

        painter->setPen(textColor);
        QFont font = option.font;
        font.setBold(true);
        font.setPixelSize(std::max(11.0, std::sqrt(static_cast<double>(icon_size))));
        painter->setFont(font);

        painter->drawText(textRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, title);
    }

    painter->restore();
}

QRect GameCard::getCardRect(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const int cell_width = option.rect.width();

    const int card_width = cell_width - m_padding;

    int card_left, card_top, card_height;

    if (m_columns >= 1) {
        // grid mode

        // center everything in-line, such that the leftmost and rightmost cards
        // have ~ equal padding to the edge of the viewport
        // spacing between each card is larger, but equal to each other
        const int column = index.row() % m_columns;

        const int row_width = m_columns * cell_width;
        const int total_gap = row_width - cardMargin * 2 - m_columns * card_width;
        const int gap = (m_columns > 1) ? (total_gap / (m_columns - 1)) : 0;
        card_left =
            option.rect.left() - column * cell_width + cardMargin + column * (card_width + gap) + 4;

        // fill cell vertically
        card_top = option.rect.top() + cardMargin;
        card_height = option.rect.height() - cardMargin - 1;
    } else {
        // carousel mode
        card_left = option.rect.left() + cardMargin + 4;

        // the delegate itself takes up the full height, but the card itself
        // gets centered
        const int content_height = m_contentSize.height() - cardMargin;
        const int cell_height = option.rect.height();

        card_height = std::min(content_height, cell_height - cardMargin * 2) - 1;
        card_top = option.rect.top() + (cell_height - card_height) / 2;
    }

    return QRect(card_left, card_top, card_width - cardMargin, card_height);
}

bool GameCard::hitTest(const QPoint& point, const QModelIndex& index, const QWidget* widget,
                       const QRect& cellRect) const {
    QStyleOptionViewItem option;
    option.initFrom(widget);
    option.rect = cellRect;
    return getCardRect(option, index).contains(point);
}

QSize GameCard::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    return m_size;
}

void GameCard::setSize(const QSize& newSize, const QSize& contentSize, const int padding,
                       const int columns) {
    m_size = newSize;
    m_contentSize = contentSize;
    m_padding = padding;
    m_columns = columns;
}
