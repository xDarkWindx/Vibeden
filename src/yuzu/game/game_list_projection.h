// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QAbstractProxyModel>

class GameListProjection final : public QAbstractProxyModel {
public:
    explicit GameListProjection(QAbstractItemModel& source, QObject* parent = nullptr);

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& index) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    bool hasChildren(const QModelIndex& parent = {}) const override;
    QModelIndex mapToSource(const QModelIndex& index) const override;
    QModelIndex mapFromSource(const QModelIndex& index) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex&, const QVariant&, int) override { return false; }
    bool setItemData(const QModelIndex&, const QMap<int, QVariant>&) override { return false; }
    bool clearItemData(const QModelIndex&) override { return false; }
    bool setHeaderData(int, Qt::Orientation, const QVariant&, int) override { return false; }
    bool canDropMimeData(const QMimeData*, Qt::DropAction, int, int,
                         const QModelIndex&) const override { return false; }
    bool dropMimeData(const QMimeData*, Qt::DropAction, int, int,
                      const QModelIndex&) override { return false; }

    void SetFilter(const QString& filter);
    void SetPopulating(bool populating);
    int TotalGames() const;

private:
    void BeginSourceChange();
    void EndSourceChange();
    void CollectGames(const QModelIndex& parent);
    void Rebuild();

    QList<QPersistentModelIndex> rows;
    QHash<QPersistentModelIndex, int> row_by_source;
    QString filter;
    int total_games = 0;
    int source_change_depth = 0;
    bool populating = false;
};
