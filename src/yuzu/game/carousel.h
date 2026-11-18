// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QListView>
#include <QString>

class GameCard;
class QResizeEvent;

class GameCarousel : public QListView {
    Q_OBJECT

public:
    explicit GameCarousel(QWidget* parent = nullptr);

    void SetModel(QAbstractItemModel* model);
    void UpdateIconSize();

    QModelIndex indexAt(const QPoint& point) const override;

private:
    GameCard* m_gameCard = nullptr;
};
