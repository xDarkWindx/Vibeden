// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QAbstractProxyModel>

#include "common/common_types.h"

// The platform of a title from its program ID: Switch 2 titles are 0x04 in the top byte (the same
// rule the loader's Switch 1 counterpart lookup uses); every other nonzero ID is Switch 1.
enum class LibraryPlatform { All, Switch2, Switch1 };
[[nodiscard]] constexpr LibraryPlatform PlatformOfProgram(u64 program_id) {
    if (program_id == 0) {
        return LibraryPlatform::All;
    }
    return (program_id >> 56) == 0x04 ? LibraryPlatform::Switch2 : LibraryPlatform::Switch1;
}

// The order of the flat views. Source keeps the scan order (folders, then files as found).
enum class LibrarySort { Source, Title, PlayTime };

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
    // Only the games of `platform` (All: every game); TotalGames still counts every game.
    void SetPlatform(LibraryPlatform platform);
    // The flat order; `play_time` gives the seconds played of a program ID (PlayTime only).
    void SetSort(LibrarySort sort, std::function<u64(u64)> play_time = {});
    void SetPopulating(bool populating);
    int TotalGames() const;

private:
    void BeginSourceChange();
    void EndSourceChange();
    void CollectGames(const QModelIndex& parent);
    void Rebuild();

    QList<QPersistentModelIndex> rows;
    QHash<QPersistentModelIndex, int> row_by_source;
    void SortRows();

    QString filter;
    LibraryPlatform platform = LibraryPlatform::All;
    LibrarySort sort = LibrarySort::Source;
    std::function<u64(u64)> play_time;
    int total_games = 0;
    int source_change_depth = 0;
    bool populating = false;
};
