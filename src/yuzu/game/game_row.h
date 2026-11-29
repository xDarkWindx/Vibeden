// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QListView>
#include <QStringList>
#include <QStyledItemDelegate>

#include "yuzu/game/game_card.h"

// Paints a row of the tree (its name column) or of the flat text list with the collection's row
// fields on one or two lines, start or end aligned, and as a card when `cardRows` asks for it. An
// `icon` field draws the art the list asked for at the field's own size, else the entry's default
// icon. Without row fields and cards it is not installed: the Classic rows stay as they were.
class GameRowDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit GameRowDelegate(QObject* parent = nullptr);

    void SetStyle(CardStyle style);
    [[nodiscard]] const CardStyle& Style() const {
        return style;
    }
    // The entry's 1-based position in the active visible order (the tree skips folders and filtered
    // rows); GameList provides it, the delegate has no view of the order.
    void SetOrdinal(std::function<int(const QModelIndex&)> ordinal_of);

    // The two text lines of `index` as painted: start fields, then end fields after a tab.
    [[nodiscard]] QStringList LineTexts(const QModelIndex& index) const;
    [[nodiscard]] const CardDecorCache& Decor() const {
        return decor;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    [[nodiscard]] int Lines() const;

    CardStyle style;
    std::function<int(const QModelIndex&)> ordinal_of;
    mutable CardDecorCache decor;
};

// The flat text view (`view: list`): the same projection as the grid and the carousel, one entry per
// row, painted by GameRowDelegate.
class GameRowList : public QListView {
    Q_OBJECT

public:
    explicit GameRowList(QWidget* parent = nullptr);

    [[nodiscard]] GameRowDelegate* Delegate() const {
        return delegate;
    }

private:
    GameRowDelegate* delegate;
};
