// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/game_list_projection.h"

#include <algorithm>

#include "yuzu/game/common.h"

GameListProjection::GameListProjection(QAbstractItemModel& source, QObject* parent)
    : QAbstractProxyModel(parent) {
    QAbstractProxyModel::setSourceModel(&source);
    connect(&source, &QAbstractItemModel::rowsAboutToBeInserted, this,
            &GameListProjection::BeginSourceChange);
    connect(&source, &QAbstractItemModel::rowsAboutToBeRemoved, this,
            &GameListProjection::BeginSourceChange);
    connect(&source, &QAbstractItemModel::rowsAboutToBeMoved, this,
            &GameListProjection::BeginSourceChange);
    connect(&source, &QAbstractItemModel::layoutAboutToBeChanged, this,
            &GameListProjection::BeginSourceChange);
    connect(&source, &QAbstractItemModel::modelAboutToBeReset, this,
            &GameListProjection::BeginSourceChange);
    connect(&source, &QAbstractItemModel::rowsInserted, this, &GameListProjection::EndSourceChange);
    connect(&source, &QAbstractItemModel::rowsRemoved, this, &GameListProjection::EndSourceChange);
    connect(&source, &QAbstractItemModel::rowsMoved, this, &GameListProjection::EndSourceChange);
    connect(&source, &QAbstractItemModel::layoutChanged, this, &GameListProjection::EndSourceChange);
    connect(&source, &QAbstractItemModel::modelReset, this, &GameListProjection::EndSourceChange);
    connect(&source, &QAbstractItemModel::dataChanged, this,
            [this](const QModelIndex& first, const QModelIndex& last, const QList<int>& roles) {
                if (populating || source_change_depth != 0) {
                    return;
                }
                // Edits to a search field can change membership in the filtered projection.
                if (roles.empty() || roles.contains(GameListItem::TypeRole) ||
                    (!filter.isEmpty() && (roles.contains(GameListItemPath::TitleRole) ||
                                           roles.contains(GameListItemPath::ProgramIdRole) ||
                                           roles.contains(GameListItemPath::FullPathRole)))) {
                    Rebuild();
                    return;
                }
                for (int row = first.row(); row <= last.row(); ++row) {
                    const auto left = mapFromSource(first.sibling(row, first.column()));
                    if (left.isValid()) {
                        emit dataChanged(left, left.siblingAtColumn(last.column()), roles);
                    }
                }
            });
    connect(&source, &QAbstractItemModel::headerDataChanged, this,
            &QAbstractItemModel::headerDataChanged);
    Rebuild();
}

QModelIndex GameListProjection::index(int row, int column, const QModelIndex& parent) const {
    return hasIndex(row, column, parent) ? createIndex(row, column) : QModelIndex{};
}

QModelIndex GameListProjection::parent(const QModelIndex&) const {
    return {};
}

int GameListProjection::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows.size());
}

int GameListProjection::columnCount(const QModelIndex& parent) const {
    return parent.isValid() || !sourceModel() ? 0 : sourceModel()->columnCount();
}

bool GameListProjection::hasChildren(const QModelIndex& parent) const {
    return !parent.isValid() && !rows.empty();
}

QModelIndex GameListProjection::mapToSource(const QModelIndex& proxy_index) const {
    if (proxy_index.model() != this || !hasIndex(proxy_index.row(), proxy_index.column())) {
        return {};
    }
    const auto& source = rows.at(proxy_index.row());
    return source.sibling(source.row(), proxy_index.column());
}

QModelIndex GameListProjection::mapFromSource(const QModelIndex& source_index) const {
    if (source_index.model() != sourceModel()) {
        return {};
    }
    const int row = row_by_source.value(source_index.siblingAtColumn(0), -1);
    return index(row, source_index.column());
}

Qt::ItemFlags GameListProjection::flags(const QModelIndex& index) const {
    const auto source = mapToSource(index);
    return source.isValid() ? source.flags() & (Qt::ItemIsEnabled | Qt::ItemIsSelectable)
                            : Qt::NoItemFlags;
}

void GameListProjection::SetFilter(const QString& text) {
    if (filter != text) {
        filter = text;
        if (!populating) {
            Rebuild();
        }
    }
}

void GameListProjection::SetPlatform(LibraryPlatform wanted) {
    if (platform != wanted) {
        platform = wanted;
        if (!populating) {
            Rebuild();
        }
    }
}

void GameListProjection::SetSort(LibrarySort wanted, std::function<u64(u64)> seconds) {
    sort = wanted;
    play_time = std::move(seconds);
    if (!populating) {
        Rebuild();
    }
}

void GameListProjection::SortRows() {
    if (sort == LibrarySort::Source || rows.size() < 2) {
        return;
    }
    const auto title = [](const QPersistentModelIndex& entry) {
        return entry.data(GameListItemPath::TitleRole).toString();
    };
    if (sort == LibrarySort::Title) {
        std::ranges::stable_sort(rows, [&](const auto& a, const auto& b) {
            return QString::localeAwareCompare(title(a), title(b)) < 0;
        });
    } else {
        // Most played first; ties (and unplayed games) by title.
        const auto seconds = [this](const QPersistentModelIndex& entry) -> u64 {
            return play_time ? play_time(entry.data(GameListItemPath::ProgramIdRole).toULongLong()) : 0;
        };
        std::ranges::stable_sort(rows, [&](const auto& a, const auto& b) {
            const u64 sa = seconds(a);
            const u64 sb = seconds(b);
            if (sa != sb) {
                return sa > sb;
            }
            return QString::localeAwareCompare(title(a), title(b)) < 0;
        });
    }
    row_by_source.clear();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        row_by_source.insert(rows[i], i);
    }
}

void GameListProjection::SetPopulating(bool active) {
    if (populating != active) {
        populating = active;
        Rebuild();
    }
}

int GameListProjection::TotalGames() const {
    return total_games;
}

void GameListProjection::BeginSourceChange() {
    if (!populating && source_change_depth++ == 0) {
        beginResetModel();
        rows.clear();
        row_by_source.clear();
    }
}

void GameListProjection::EndSourceChange() {
    if (!populating && --source_change_depth == 0) {
        total_games = 0;
        CollectGames({});
        SortRows();
        endResetModel();
    }
}

void GameListProjection::CollectGames(const QModelIndex& parent) {
    const int count = sourceModel()->rowCount(parent);
    for (int row = 0; row < count; ++row) {
        const auto entry = sourceModel()->index(row, 0, parent);
        switch (entry.data(GameListItem::TypeRole).value<GameListItemType>()) {
        case GameListItemType::Game:
            ++total_games;
            if ((platform == LibraryPlatform::All ||
                 PlatformOfProgram(entry.data(GameListItemPath::ProgramIdRole).toULongLong()) ==
                     platform) &&
                Yuzu::FilterMatches(filter, entry)) {
                row_by_source.insert(entry, static_cast<int>(rows.size()));
                rows.append(entry);
            }
            break;
        case GameListItemType::CustomDir:
        case GameListItemType::SdmcDir:
        case GameListItemType::UserNandDir:
        case GameListItemType::SysNandDir:
            CollectGames(entry);
            break;
        default:
            break;
        }
    }
}

void GameListProjection::Rebuild() {
    beginResetModel();
    rows.clear();
    row_by_source.clear();
    total_games = 0;
    if (!populating) {
        CollectGames({});
        SortRows();
    }
    endResetModel();
}
