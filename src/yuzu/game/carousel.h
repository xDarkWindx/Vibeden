// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QListView>
#include <QString>

#include "yuzu/game/row_fields.h"

class GameCard;
class QResizeEvent;

class GameCarousel : public QListView {
    Q_OBJECT

public:
    explicit GameCarousel(QWidget* parent = nullptr);

    void SetModel(QAbstractItemModel* model);
    void UpdateIconSize();
    // Themed cards (row fields declared) size their cells from the card content, not the icon size.
    void SetCardStyle(const CardStyle& style);
    [[nodiscard]] GameCard* Card() const {
        return m_gameCard;
    }

    QModelIndex indexAt(const QPoint& point) const override;

private:
    GameCard* m_gameCard = nullptr;
};
