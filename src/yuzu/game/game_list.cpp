// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <utility>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QListView>
#include <QMenu>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QScroller>
#include <QScrollerProperties>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <qlayoutitem.h>

#include "common/common_types.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/registered_cache.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/library_metadata.h"
#include "qt_common/game_list/model.h"
#include "qt_common/qt_common.h"
#include "qt_common/util/game.h"
#include "yuzu/game/carousel.h"
#include "yuzu/game/game_grid.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/game_row.h"
#include "yuzu/game/game_tree.h"
#include "yuzu/game/search_field.h"
#include "yuzu/main_window.h"
#include "yuzu/theme/media_provider.h"
#include "yuzu/util/controller_navigation.h"

GameList::GameList(FileSys::VirtualFilesystem vfs_, FileSys::ManualContentProvider* provider_,
                   PlayTime::PlayTimeManager& play_time_manager_, Core::System& system_,
                   MainWindow* parent)
    : QWidget{parent}, vfs{std::move(vfs_)}, provider{provider_},
      play_time_manager{play_time_manager_}, system{system_} {

    this->main_window = parent;
    // The media root is set by the window (SetMediaDirectory); until then only entry icons are served.
    media_provider = std::make_unique<DesktopTheme::MediaProvider>(std::filesystem::path{}, this);
    layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    setLayout(layout);

    item_model = new GameListModel(vfs, provider, play_time_manager, system, this);

    collection_host = new QWidget(this);
    collection_host->setObjectName(QStringLiteral("collection"));
    collection_layout = new QVBoxLayout(collection_host);
    collection_layout->setContentsMargins(0, 0, 0, 0);
    collection_layout->setSpacing(0);
    layout->addWidget(collection_host, 1);

    SetupViews();

    search_field = new GameListSearchField(this);
    layout->addWidget(search_field);

    controller_navigation = new ControllerNavigation(system.HIDCore(), this);

    play_action = new QAction(tr("Play"), this);
    properties_action = new QAction(tr("Properties"), this);
    add_directory_action = new QAction(tr("Add New Game Directory"), this);
    connect(play_action, &QAction::triggered, this, [this] {
        if (const auto selected = CurrentGameSource("play"); selected.isValid()) {
            const auto key = KeyFor(selected);
            LaunchEntry(CaptureCursor(selected), key.path, key.program_id, StartGameType::Normal);
        }
    });
    connect(properties_action, &QAction::triggered, this, [this] {
        if (const auto selected = CurrentGameSource("properties"); selected.isValid()) {
            const auto key = KeyFor(selected);
            emit OpenPerGameGeneralRequested(key.path.toStdString(), key.program_id);
        }
    });
    connect(add_directory_action, &QAction::triggered, this, &GameList::AddDirectory);

    // The theme's library commands: the selected game's menu, the flat order, the platform filter
    // and the card size. Each group is exclusive and checked on its current choice.
    game_menu_action = new QAction(tr("Game actions"), this);
    connect(game_menu_action, &QAction::triggered, this, [this] {
        const auto selected = CurrentGameSource("game-menu");
        if (!selected.isValid()) {
            return;
        }
        // Under the button that ran it, as a drop-down; else at the pointer.
        QPoint at = QCursor::pos();
        if (auto* button = qobject_cast<QAbstractButton*>(QApplication::widgetAt(at))) {
            at = button->mapToGlobal(QPoint(0, button->height() + 4));
        }
        ShowEntryMenu(selected, at);
    });
    const auto group_of = [this](auto& actions, const std::array<QString, 3>& texts, auto on_pick,
                                 int checked) {
        auto* group = new QActionGroup(this);
        group->setExclusive(true);
        for (std::size_t i = 0; i < actions.size(); ++i) {
            actions[i] = new QAction(texts[i], group);
            actions[i]->setCheckable(true);
            actions[i]->setChecked(static_cast<int>(i) == checked);
            connect(actions[i], &QAction::triggered, this, [on_pick, i] { on_pick(static_cast<int>(i)); });
        }
    };
    group_of(sort_actions, {tr("Library order"), tr("Title"), tr("Play time")},
             [this](int i) { SetLibrarySort(static_cast<LibrarySort>(i)); }, 0);
    group_of(platform_actions, {tr("All"), tr("Switch 2"), tr("Switch 1")},
             [this](int i) { SetLibraryPlatform(static_cast<LibraryPlatform>(i)); }, 0);
    group_of(card_size_actions, {tr("Small"), tr("Medium"), tr("Large")},
             [this](int i) { SetCardScale(i == 0 ? 0.75 : i == 1 ? 1.0 : 1.25); }, 1);

    SetupScrollAnimation();

    connect(tree_view, &QTreeView::activated, this, &GameList::ValidateEntry);
    connect(tree_view, &QTreeView::customContextMenuRequested, this, &GameList::PopupContextMenu);

    connect(grid_view, &QListView::activated, this, &GameList::ValidateEntry);
    connect(grid_view, &QListView::customContextMenuRequested, this, &GameList::PopupContextMenu);

    connect(carousel_view, &QListView::activated, this, &GameList::ValidateEntry);
    connect(carousel_view, &QListView::customContextMenuRequested, this, &GameList::PopupContextMenu);

    connect(list_view, &QListView::activated, this, &GameList::ValidateEntry);
    connect(list_view, &QListView::customContextMenuRequested, this, &GameList::PopupContextMenu);

    // Controller buttons reach the widget that has the focus through the theme's ControllerRouter
    // (ControllerNavigation::PadButtonChanged), not always the current view.

    connect(item_model, &GameListModel::PopulatingCompleted, this,
            &GameList::OnPopulatingCompleted);

    connect(item_model, &GameListModel::SaveConfig, this, &GameList::SaveConfig);
    connect(item_model, &GameListModel::PopulatingStarted, this, &GameList::OnPopulate);

    connect(tree_view, &GameTree::FilterResultReady, this, [this](int visible, int total) {
        if (m_isTreeMode) {
            search_field->setFilterResult(visible, total);
        }
    });
    connect(projection, &QAbstractItemModel::modelAboutToBeReset, this, [this] {
        if (!populating && !m_isTreeMode) {
            projection_cursor = CaptureCursor();
            projection_was_empty = IsEmpty();
        }
    });
    connect(projection, &QAbstractItemModel::modelReset, this, [this] {
        if (!populating && !m_isTreeMode) {
            search_field->setFilterResult(projection->rowCount(), projection->TotalGames());
            if (projection_was_empty != IsEmpty()) {
                emit ShowList(!IsEmpty());
            }
            RestoreCursor(projection_cursor);
        }
    });

    qRegisterMetaType<QList<QStandardItem*>>("QList<QStandardItem*>");

    ResetViewMode();
}

GameList::~GameList() {
    UnloadController();
}

void GameList::SetupViews() {
    tree_view = new GameTree(this);
    grid_view = new GameGrid(this);
    carousel_view = new GameCarousel(this);
    list_view = new GameRowList(this);
    tree_rows = new GameRowDelegate(this);
    // Both delegates read the tree's visible order for `ordinal`; flat views use the projection row.
    tree_rows->SetOrdinal([this](const QModelIndex& index) { return TreeOrdinal(index); });

    tree_view->SetModel(item_model);
    projection = new GameListProjection(*item_model, this);
    grid_view->SetModel(projection);
    carousel_view->SetModel(projection);
    list_view->setModel(projection);

    for (auto* view :
         std::array<QAbstractItemView*, 4>{tree_view, grid_view, carousel_view, list_view}) {
        connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this, view] {
            if (view == m_currentView) {
                PublishSelection();
            }
        });
    }

    for (auto* view :
         std::array<QAbstractItemView*, 4>{tree_view, grid_view, carousel_view, list_view}) {
        connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this,
                &GameList::ScheduleLegacyIcons);
        connect(view->horizontalScrollBar(), &QScrollBar::valueChanged, this,
                &GameList::ScheduleLegacyIcons);
    }
    connect(tree_view, &QTreeView::expanded, this, &GameList::ScheduleLegacyIcons);
    connect(tree_view, &QTreeView::collapsed, this, &GameList::ScheduleLegacyIcons);
    connect(projection, &QAbstractItemModel::modelReset, this, &GameList::ScheduleLegacyIcons);

    // The tree's visible order changes with expansion, filtering and any change of the rows.
    const auto stale = [this] { tree_ordinals_stale = true; };
    // Expanding, collapsing and reordering keep the selection but move it in the visible order:
    // publish again, or the `ordinal` leaf keeps the old position until the next selection
    // (4b-D6). Insertions and removals stay lazy: a scan inserts row by row.
    const auto reordered = [this] {
        tree_ordinals_stale = true;
        PublishSelection();
    };
    connect(tree_view, &QTreeView::expanded, this, reordered);
    connect(tree_view, &QTreeView::collapsed, this, reordered);
    connect(item_model, &QAbstractItemModel::rowsInserted, this, stale);
    connect(item_model, &QAbstractItemModel::rowsRemoved, this, stale);
    connect(item_model, &QAbstractItemModel::rowsMoved, this, reordered);
    connect(item_model, &QAbstractItemModel::layoutChanged, this, reordered);
    connect(item_model, &QAbstractItemModel::modelReset, this, stale);
}

int GameList::TreeOrdinal(const QModelIndex& index) const {
    if (tree_ordinals_stale) {
        tree_ordinals.clear();
        const auto games = VisibleGames();
        for (int i = 0; i < games.size(); ++i) {
            tree_ordinals.insert(QPersistentModelIndex(games[i]), i + 1);
        }
        tree_ordinals_stale = false;
    }
    return tree_ordinals.value(QPersistentModelIndex(index.siblingAtColumn(0)), 0);
}

void GameList::SetReduceMotion(bool reduce) {
    carousel_view->SetReduceMotion(reduce);
}

GameList::GameActivity GameList::RawActivity() const {
    return {.paints = library_paints,
            .media_requests = media_provider->RequestCount(),
            .media_discarded = media_provider->DiscardedCount()};
}

GameList::GameActivity GameList::ActivityDuringGame() const {
    const auto now = RawActivity();
    return {.paints = now.paints - activity_at_suspend.paints,
            .media_requests = now.media_requests - activity_at_suspend.media_requests,
            .media_discarded = now.media_discarded - activity_at_suspend.media_discarded};
}

void GameList::SuspendForGame() {
    if (suspended_for_game) {
        return;
    }
    suspended_for_game = true;
    vertical_scroll->stop();
    horizontal_scroll->stop();
    carousel_view->SetSuspended(true);
    // The list's slots would stay marked in flight after the provider drops their work.
    CancelLegacyIcons();
    media_provider->Suspend();
    activity_at_suspend = RawActivity();
}

void GameList::ResumeAfterGame() {
    if (!suspended_for_game) {
        return;
    }
    const auto during = ActivityDuringGame();
    LOG_INFO(Frontend,
             "Library during game: paints={} media_requests={} media_discarded={} (requests "
             "refused while suspended count in both)",
             during.paints, during.media_requests, during.media_discarded);
    suspended_for_game = false;
    carousel_view->SetSuspended(false);
    media_provider->Resume();
    // What was refused during the game is asked again: the list's icons and the leaves' art.
    ScheduleLegacyIcons();
    PublishSelection(true);
}

void GameList::SetCollection(CollectionSpec spec) {
    text_list = spec.text_list;
    collection_style = std::move(spec.style);
    collection_style.card_scale = card_scale;
    tree_rows->SetStyle(collection_style);
    list_view->Delegate()->SetStyle(collection_style);
    // Row fields or cards replace the Classic name column; without them the default delegate stays.
    tree_view->setItemDelegateForColumn(
        0, collection_style.Themed() || collection_style.card_rows ? tree_rows : nullptr);
    grid_view->SetCardStyle(collection_style);
    carousel_view->SetCardStyle(collection_style);
    carousel_view->SetDepth(spec.carousel);
    SetCollectionView(spec.mode, true);
    tree_view->viewport()->update();
}


void GameList::ActivateSingleFilterResult() {
    if (populating) {
        return;
    }
    ValidateEntry(m_isTreeMode ? tree_view->GetLastFilterResultItem() : projection->index(0, 0));
}

void GameList::RestoreAfterLaunch() {
    if (!launch_cursor) {
        SetFilterFocus();
        return;
    }
    const auto cursor = std::exchange(launch_cursor, std::nullopt);
    search_field->SetFilterText(std::exchange(launch_filter, QString{}));
    if (populating) {
        population_cursor = *cursor;
    } else {
        RestoreCursor(*cursor);
    }
    if (!cursor->collection_focused) {
        SetFilterFocus();
    }
}

void GameList::ClearFilter() {
    search_field->clear();
}

void GameList::SetFilterFocus() {
    if (item_model->rowCount() > 0) {
        search_field->setFocus();
    }
}

void GameList::SetFilterVisible(bool visibility) {
    filter_bar_visible = visibility;
    search_field->setVisible(filter_bar_visible && search_placed);
}

bool GameList::ShowTransientSearch() {
    if (search_field->isVisible()) {
        return false;
    }
    if (!search_placed && search_field->parentWidget() == this &&
        layout->indexOf(search_field) == -1) {
        layout->insertWidget(0, search_field);
    }
    search_field->setVisible(true);
    return true;
}

void GameList::HideTransientSearch() {
    search_field->setVisible(filter_bar_visible && search_placed);
    if (!search_placed && layout->indexOf(search_field) != -1) {
        layout->removeWidget(search_field);
    }
}

QWidget* GameList::SearchPart() const {
    return search_field;
}

void GameList::SetSearchLook(const QString& placeholder, const QIcon& icon, bool shortcut_hint) {
    search_field->ApplyThemeLook(placeholder, icon, shortcut_hint);
}

void GameList::ResetSearchLook() {
    search_field->ResetThemeLook();
}

void GameList::SetLibrarySort(LibrarySort sort) {
    sort_actions[static_cast<std::size_t>(sort)]->setChecked(true);
    projection->SetSort(sort, [this](u64 program_id) { return play_time_manager.GetPlayTime(program_id); });
    LOG_INFO(Frontend, "Library order: {}", static_cast<int>(sort));
    PublishSelection();
}

void GameList::SetLibraryPlatform(LibraryPlatform platform) {
    platform_actions[static_cast<std::size_t>(platform)]->setChecked(true);
    projection->SetPlatform(platform);
    LOG_INFO(Frontend, "Library platform filter: {}", static_cast<int>(platform));
    PublishSelection();
}

void GameList::SetCardScale(double scale) {
    card_scale = scale;
    collection_style.card_scale = scale;
    grid_view->SetCardStyle(collection_style);
    carousel_view->SetCardStyle(collection_style);
}

QWidget* GameList::SetComposition(QWidget* root) {
    QWidget* previous = std::exchange(composition_root, root);
    if (previous != nullptr) {
        layout->removeWidget(previous);
    }
    layout->addWidget(root, 1);
    PublishSelection(true);
    return previous;
}

void GameList::SetSearchShortcutAction(QAction* action) {
    search_field->SetShortcutAction(action);
}

void GameList::SetMediaDirectory(std::filesystem::path media_dir) {
    media_provider->SetMediaDirectory(std::move(media_dir));
    // Art decoded from the previous root no longer belongs to the entries.
    CancelLegacyIcons();
    ScheduleLegacyIcons();
}

void GameList::SetImageSourceOrder(QtCommon::GameList::MetadataSourceOrder order) {
    media_provider->SetImageSourceOrder(std::move(order));
    // The provider dropped its queue: free the slots it held. Icons already drawn stay until the
    // rescan that follows a change of order (Configure > UI) makes the entries anew.
    CancelLegacyIcons();
    ScheduleLegacyIcons();
}

DesktopTheme::EntrySnapshot GameList::CurrentEntry() const {
    DesktopTheme::EntrySnapshot entry;
    entry.shown_games = projection != nullptr ? projection->rowCount() : 0;
    entry.total_games = projection != nullptr ? projection->TotalGames() : 0;
    if (m_currentView == nullptr) {
        return entry;
    }
    const auto visual = m_currentView->currentIndex();
    const auto source = ToSource(visual);
    if (!source.isValid() ||
        source.data(GameListItem::TypeRole).value<GameListItemType>() != GameListItemType::Game) {
        return entry;
    }
    entry.valid = true;
    entry.program_id = source.data(GameListItemPath::ProgramIdRole).toULongLong();
    entry.full_path = source.data(GameListItemPath::FullPathRole).toString();
    entry.title = source.data(GameListItemPath::TitleRole).toString();
    if (entry.title.isEmpty()) {
        entry.title = QFileInfo(entry.full_path).completeBaseName();
    }
    entry.description = source.data(GameListItemPath::DescriptionRole).toString();
    entry.developer = source.data(GameListItemPath::DeveloperRole).toString();
    entry.publisher = source.data(GameListItemPath::PublisherRole).toString();
    entry.genre = source.data(GameListItemPath::GenreRole).toString();
    entry.release_date = source.data(GameListItemPath::ReleaseDateRole).toString();
    entry.players = source.data(GameListItemPath::PlayersRole).toString();
    if (const auto rating = source.data(GameListItemPath::RatingRole); rating.isValid()) {
        entry.rating_value = rating.toDouble();
        entry.rating = QtCommon::GameList::FormatLibraryRating(*entry.rating_value);
    }
    // Size and play time live in their own columns under one shared role; read each column's text.
    entry.file_type = source.data(GameListItemPath::FileTypeRole).toString();
    if (entry.file_type.isEmpty()) {
        entry.file_type =
            source.siblingAtColumn(GameListModel::COLUMN_FILE_TYPE).data(Qt::DisplayRole).toString();
    }
    entry.size_text =
        source.siblingAtColumn(GameListModel::COLUMN_SIZE).data(Qt::DisplayRole).toString();
    entry.play_time_text =
        source.siblingAtColumn(GameListModel::COLUMN_PLAY_TIME).data(Qt::DisplayRole).toString();
    entry.play_seconds = entry.program_id != 0 ? play_time_manager.GetPlayTime(entry.program_id) : 0;
    if (m_isTreeMode) {
        // The position among the games the tree shows: folders and filtered rows do not count.
        entry.ordinal = TreeOrdinal(source);
    } else {
        entry.ordinal = visual.row() + 1;
    }
    const auto icon = source.data(GameListItemPath::IconSourceRole).value<GameListIconSource>();
    entry.icon_path = icon.manual_path;
    entry.icon_bytes = icon.encoded_bytes;
    entry.scraped_icon_path = icon.scraped_path;
    return entry;
}

void GameList::PublishSelection(bool force) {
    auto entry = CurrentEntry();
    if (!force && entry == published_entry) {
        return;
    }
    published_entry = std::move(entry);
    emit SelectedEntryChanged(published_entry);
}

void GameList::SetCollectionView(std::optional<Settings::GameListMode> mode,
                                 bool show_legacy_icons) {
    mode_override = mode;
    if (legacy_icons_enabled && !show_legacy_icons) {
        CancelLegacyIcons();
    }
    legacy_icons_enabled = show_legacy_icons;
    ResetViewMode();
}

void GameList::SetSearchPlaced(bool placed) {
    search_placed = placed;
    search_field->setVisible(filter_bar_visible && search_placed);
}

bool GameList::IsEmpty() const {
    // An empty folder remains actionable in the tree. Flat views only display games.
    return m_isTreeMode ? item_model->IsEmpty() : projection->TotalGames() == 0;
}

void GameList::OnPopulate() {
    CancelLegacyIcons();
    if (!populating) {
        population_cursor = CaptureCursor();
        populating = true;
        projection->SetPopulating(true);
    }
    m_currentView->setEnabled(false);
    search_field->setFilterResult(0, 0);

    switch (game_list_mode) {
    case Settings::GameListMode::TreeView:
        tree_view->UpdateColumnVisibility(item_model);
        break;
    case Settings::GameListMode::GridView:
        grid_view->UpdateIconSize();
        break;
    case Settings::GameListMode::CarouselView:
        carousel_view->UpdateIconSize();
        break;
    }
}

void GameList::PopulateAsync(QVector<UISettings::GameDir>& game_dirs) {
    item_model->PopulateAsync(game_dirs);
}

void GameList::SaveInterfaceLayout() {
    tree_view->SaveInterfaceLayout();
}

void GameList::LoadInterfaceLayout() {
    tree_view->LoadInterfaceLayout();
}

QStandardItemModel* GameList::GetModel() const {
    return item_model;
}

void GameList::UnloadController() {
    controller_navigation->UnloadController();
}

void GameList::ResetViewMode() {
    const auto mode = mode_override.value_or(UISettings::values.game_list_mode.GetValue());
    QAbstractItemView* target = tree_view;
    switch (mode) {
    case Settings::GameListMode::TreeView:
        break;
    case Settings::GameListMode::GridView:
        // `view: list` is a flat text view over the same projection as the grid.
        target = text_list ? static_cast<QAbstractItemView*>(list_view) : grid_view;
        break;
    case Settings::GameListMode::CarouselView:
        target = carousel_view;
        break;
    }
    if (m_currentView && game_list_mode == mode && m_currentView == target) {
        ScheduleLegacyIcons();
        return;
    }
    auto cursor = populating ? population_cursor : CaptureCursor();
    if (m_isTreeMode && m_currentView && !populating) {
        tree_cursor = cursor;
    }
    game_list_mode = mode;

    if (m_currentView) {
        collection_layout->removeWidget(m_currentView);
    }

    bool newTreeMode = false;

    switch (mode) {
    case Settings::GameListMode::TreeView:
        m_currentView = tree_view;
        newTreeMode = true;

        break;
    case Settings::GameListMode::GridView:
        m_currentView = target;
        newTreeMode = false;

        break;
    case Settings::GameListMode::CarouselView:
        m_currentView = carousel_view;
        newTreeMode = false;

        break;
    default:
        UNREACHABLE();
    }

    tree_view->setVisible(false);
    grid_view->setVisible(false);
    carousel_view->setVisible(false);
    list_view->setVisible(false);

    tree_view->setEnabled(false);
    grid_view->setEnabled(false);
    carousel_view->setEnabled(false);
    list_view->setEnabled(false);

    m_currentView->setVisible(true);
    m_currentView->setEnabled(!populating);
    collection_layout->addWidget(m_currentView);

    auto view = m_currentView->viewport();
    view->installEventFilter(this);

    view->grabGesture(Qt::SwipeGesture);
    view->grabGesture(Qt::PanGesture);

    QScroller::grabGesture(view, QScroller::LeftMouseButtonGesture);

    auto scroller = QScroller::scroller(view);
    QScrollerProperties props;
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
                          QScrollerProperties::OvershootAlwaysOff);
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
                          QScrollerProperties::OvershootAlwaysOff);
    scroller->setScrollerProperties(props);

    m_isTreeMode = newTreeMode;
    if (m_isTreeMode && tree_cursor_projection.isValid() && cursor.source == tree_cursor_projection) {
        // The flat view omits favorite copies. Remember the tree branch for the same game.
        cursor.source = tree_cursor.source;
        cursor.directory = tree_cursor.directory;
        cursor.occurrence = tree_cursor.occurrence;
        cursor.branch_type = tree_cursor.branch_type;
    }
    if (populating) {
        population_cursor = cursor;
    } else {
        OnTextChanged(search_field->filterText());
        emit ShowList(!IsEmpty());
        RestoreCursor(cursor);
        if (!m_isTreeMode && cursor.source == tree_cursor.source) {
            tree_cursor_projection = CaptureCursor().source;
        }
    }
    PublishSelection();
}

void GameList::OnTextChanged(const QString& text) {
    tree_ordinals_stale = true;
    const QString filter = text.toLower();
    if (populating) {
        projection->SetFilter(filter);
    } else if (m_isTreeMode) {
        tree_view->ApplyFilter(filter, item_model);
    } else {
        projection->SetFilter(filter);
        search_field->setFilterResult(projection->rowCount(), projection->TotalGames());
    }
    ScheduleLegacyIcons();
    // A filter can hide the selected game or move it in the visible order.
    PublishSelection();
}

void GameList::OnFilterCloseClicked() {
    main_window->filterBarSetChecked(false);
}

void GameList::OnPopulatingCompleted(const QStringList& watch_list) {
    const auto* root = item_model->invisibleRootItem();
    for (int row = 0; row < root->rowCount(); ++row) {
        const auto* item = root->child(row);
        const auto index = item->index();
        const auto type = index.data(GameListItem::TypeRole).value<GameListItemType>();
        if (type == GameListItemType::Favorites) {
            tree_view->setExpanded(index, UISettings::values.favorites_expanded.GetValue());
        } else if (type == GameListItemType::CustomDir || type == GameListItemType::SdmcDir ||
                   type == GameListItemType::UserNandDir || type == GameListItemType::SysNandDir) {
            const int dir = index.data(GameListDir::GameDirRole).toInt();
            if (dir >= 0 && dir < UISettings::values.game_dirs.size()) {
                tree_view->setExpanded(index, UISettings::values.game_dirs[dir].expanded);
            }
        }
    }

    // Watcher updates
    auto* watcher = item_model->GetWatcher();
    auto current_watch_list = watcher->directories();

    constexpr qsizetype LIMIT_WATCH_DIRECTORIES = 5000;
    constexpr int SLICE_SIZE = 25;

    QStringList to_remove, to_add;

    const auto slice = [&](const QStringList& list, std::function<void(const QStringList&)> callback) {
        const int len = (std::min)(list.size(), LIMIT_WATCH_DIRECTORIES);
        for (int i = 0; i < len; i += SLICE_SIZE) {
            auto chunk = list.mid(i, SLICE_SIZE);
            if (!chunk.isEmpty()) {
                callback(chunk);
            }
            QCoreApplication::processEvents();
        }
    };

    // remove any paths not in the new watch list
    for (const auto& path : std::as_const(current_watch_list)) {
        if (!watch_list.contains(path)) {
            to_remove.emplaceBack(path);
        }
    }

    slice(to_remove, [watcher](const QStringList& chunk) { watcher->removePaths(chunk); });

    // add any paths not in the old watch list
    for (const auto& path : std::as_const(watch_list)) {
        if (!current_watch_list.contains(path)) {
            to_add.emplaceBack(path);
        }
    }

    slice(to_add, [watcher](const QStringList& chunk) { watcher->addPaths(chunk); });

    item_model->sort(tree_view->header()->sortIndicatorSection(),
                     tree_view->header()->sortIndicatorOrder());
    projection->SetFilter(search_field->filterText().toLower());
    projection->SetPopulating(false);
    populating = false;
    m_currentView->setEnabled(true);
    OnTextChanged(search_field->filterText());
    ScheduleLegacyIcons();
    const auto cursor = std::exchange(population_cursor, LibraryCursor{});
    emit ShowList(!IsEmpty());
    RestoreCursor(cursor);
    if (!cursor.game && !cursor.source.isValid() && projection->TotalGames() > 0) {
        SetFilterFocus();
    }

    emit PopulatingCompleted();
}

void GameList::RefreshGameDirectory() {
    item_model->RefreshGameDirectory();
}

void GameList::RefreshExternalContent() {
    item_model->RefreshExternalContent();
}

void GameList::UpdateIconSizes() {
    switch (game_list_mode) {
    case Settings::GameListMode::GridView:
        grid_view->UpdateIconSize();
        break;
    case Settings::GameListMode::CarouselView:
        carousel_view->UpdateIconSize();
        break;
    case Settings::GameListMode::TreeView:
        break;
    }
}

GameList::GameKey GameList::KeyFor(const QModelIndex& source) {
    return {source.data(GameListItemPath::ProgramIdRole).toULongLong(),
            source.data(GameListItemPath::FullPathRole).toString()};
}

QModelIndex GameList::ToSource(const QModelIndex& item) const {
    const auto name = item.siblingAtColumn(GameListModel::COLUMN_NAME);
    return name.model() == projection ? projection->mapToSource(name) : name;
}

QList<QModelIndex> GameList::VisibleGames(bool include_collapsed) const {
    QList<QModelIndex> games;
    if (!m_isTreeMode) {
        games.reserve(projection->rowCount());
        for (int row = 0; row < projection->rowCount(); ++row) {
            games.append(projection->index(row, 0));
        }
        return games;
    }
    const auto collect = [&](const auto& self, const QModelIndex& parent) -> void {
        for (int row = 0; row < item_model->rowCount(parent); ++row) {
            if (tree_view->isRowHidden(row, parent)) {
                continue;
            }
            const auto item = item_model->index(row, 0, parent);
            if (item.data(GameListItem::TypeRole).value<GameListItemType>() == GameListItemType::Game) {
                games.append(item);
            } else if (include_collapsed || tree_view->isExpanded(item)) {
                self(self, item);
            }
        }
    };
    collect(collect, {});
    return games;
}

GameList::LibraryCursor GameList::CaptureCursor(const QModelIndex& source) const {
    LibraryCursor cursor;
    cursor.collection_focused = m_currentView->hasFocus();
    if (source.data(GameListItem::TypeRole).value<GameListItemType>() != GameListItemType::Game) {
        cursor.source = source;
        return cursor;
    }
    cursor.game = KeyFor(source);
    cursor.source = source;
    const auto parent = source.parent();
    cursor.branch_type = parent.data(GameListItem::TypeRole).toInt();
    if (cursor.branch_type == static_cast<int>(GameListItemType::CustomDir)) {
        cursor.directory = parent.data(Qt::DisplayRole).toString();
    }
    for (int row = 0; row < source.row(); ++row) {
        if (KeyFor(source.sibling(row, 0)) == cursor.game) {
            ++cursor.occurrence;
        }
    }
    const auto visual = m_isTreeMode ? source : projection->mapFromSource(source);
    const auto games = VisibleGames();
    cursor.ordinal = static_cast<int>(std::max<qsizetype>(0, games.indexOf(visual)));
    const auto rect = m_currentView->visualRect(visual);
    cursor.scroll_offset =
        game_list_mode == Settings::GameListMode::CarouselView ? rect.left() : rect.top();
    return cursor;
}

GameList::LibraryCursor GameList::CaptureCursor() const {
    return m_currentView ? CaptureCursor(ToSource(m_currentView->currentIndex())) : LibraryCursor{};
}

void GameList::RestoreCursor(const LibraryCursor& cursor) {
    QModelIndex target;
    if (cursor.game) {
        const auto candidates = VisibleGames(true);
        const auto exact = m_isTreeMode ? QModelIndex(cursor.source)
                                        : projection->mapFromSource(cursor.source);
        if (candidates.contains(exact) && KeyFor(cursor.source) == cursor.game) {
            target = exact;
        } else {
            int occurrence = 0;
            for (const auto& item : candidates) {
                const auto source = ToSource(item);
                if (KeyFor(source) != cursor.game) {
                    continue;
                }
                if (!target.isValid()) {
                    target = item;
                }
                const auto parent = source.parent();
                if (parent.data(GameListItem::TypeRole).toInt() == cursor.branch_type &&
                    (cursor.directory.isEmpty() ||
                     parent.data(Qt::DisplayRole).toString() == cursor.directory) &&
                    occurrence++ == cursor.occurrence) {
                    target = item;
                    break;
                }
            }
        }
        if (!target.isValid()) {
            const auto visible = VisibleGames();
            if (!visible.empty()) {
                target = visible.at(std::min<qsizetype>(cursor.ordinal, visible.size() - 1));
            }
        }
    } else if (m_isTreeMode && cursor.source.isValid() &&
               !tree_view->isRowHidden(cursor.source.row(), cursor.source.parent())) {
        target = cursor.source;
    }
    auto* selection = m_currentView->selectionModel();
    const QSignalBlocker block(selection);
    if (target.isValid()) {
        if (m_isTreeMode) {
            for (auto parent = target.parent(); parent.isValid(); parent = parent.parent()) {
                tree_view->setExpanded(parent, true);
            }
        }
        const auto flags = m_isTreeMode ? QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows
                                        : QItemSelectionModel::ClearAndSelect;
        selection->setCurrentIndex(target, flags);
        m_currentView->scrollTo(target);
        if (m_currentView == carousel_view) {
            // A restored cursor is a jump: the strip settles on it without animating.
            carousel_view->SettleOn(target);
        }
        const auto rect = m_currentView->visualRect(target);
        const bool horizontal = game_list_mode == Settings::GameListMode::CarouselView;
        auto* scroll_bar = horizontal ? m_currentView->horizontalScrollBar()
                                      : m_currentView->verticalScrollBar();
        if (rect.isValid()) {
            scroll_bar->setValue(scroll_bar->value() + (horizontal ? rect.left() : rect.top()) -
                                 cursor.scroll_offset);
        }
    } else {
        selection->clear();
    }
    m_currentView->viewport()->update();
    if (cursor.collection_focused) {
        m_currentView->setFocus();
    }
    // The selection signals were blocked above: publish the restored entry here.
    PublishSelection();
}

void GameList::LaunchEntry(const LibraryCursor& cursor, const QString& path, u64 program_id,
                           StartGameType type) {
    const QFileInfo file_info(path);
    if (path.isEmpty() || !file_info.exists()) {
        LOG_WARNING(Frontend, "Game list launch path is missing: {}", path.toStdString());
        return;
    }
    QString boot_path = path;
    if (file_info.isDir()) {
        const QDir dir{path};
        const auto matching_main = dir.entryList({QStringLiteral("main")}, QDir::Files);
        if (matching_main.size() != 1) {
            LOG_WARNING(Frontend, "Game list launch directory has no main: {}", path.toStdString());
            return;
        }
        boot_path = dir.filePath(matching_main.front());
    }

    launch_cursor = cursor;
    launch_filter = search_field->filterText();
    search_field->clear();
    emit BootGame(boot_path, program_id, type);
}

struct GameList::ViewState::Impl {
    LibraryCursor cursor;
    QString filter;
};

GameList::ViewState::ViewState() = default;
GameList::ViewState::~ViewState() = default;
GameList::ViewState::ViewState(const ViewState&) = default;
GameList::ViewState& GameList::ViewState::operator=(const ViewState&) = default;

GameList::ViewState GameList::SaveViewState() const {
    ViewState state;
    state.impl = std::make_shared<ViewState::Impl>(
        ViewState::Impl{populating ? population_cursor : CaptureCursor(), search_field->filterText()});
    return state;
}

void GameList::RestoreViewState(const ViewState& state) {
    if (!state.impl) {
        return;
    }
    search_field->SetFilterText(state.impl->filter);
    if (populating) {
        population_cursor = state.impl->cursor;
    } else {
        RestoreCursor(state.impl->cursor);
    }
}

QWidget* GameList::CurrentView() const {
    return m_currentView;
}

void GameList::OpenCurrentContextMenu() {
    const auto current = m_currentView->currentIndex();
    if (!current.isValid()) {
        LOG_INFO(Frontend, "Game list context menu ignored: no entry is selected");
        return;
    }
    // On the carousel the menu opens on the projected centre of the card, which is the point the
    // hit-test maps back to this entry even when its bounding rectangle overlaps a neighbour. A long
    // animated jump can still have the card outside the band, with no centre: settle first (4b-D5).
    if (m_currentView == carousel_view) {
        carousel_view->SettleOn(current);
    }
    PopupContextMenu(m_currentView == carousel_view ? carousel_view->ProjectedCenter(current)
                                                    : m_currentView->visualRect(current).center());
}

QModelIndex GameList::CurrentGameSource(const char* command) const {
    const auto selected = ToSource(m_currentView->currentIndex());
    if (!selected.isValid() ||
        selected.data(GameListItem::TypeRole).value<GameListItemType>() != GameListItemType::Game) {
        LOG_INFO(Frontend, "Game list command '{}' ignored: no game is selected", command);
        return {};
    }
    return selected;
}

void GameList::ValidateEntry(const QModelIndex& item) {
    const auto selected = ToSource(item);
    switch (selected.data(GameListItem::TypeRole).value<GameListItemType>()) {
    case GameListItemType::Game: {
        const auto game = KeyFor(selected);
        LaunchEntry(CaptureCursor(selected), game.path, game.program_id, StartGameType::Normal);
        break;
    }
    case GameListItemType::AddDir:
        emit AddDirectory();
        break;
    default:
        break;
    }
}

void GameList::ToggleFavorite(u64 program_id) {
    if (populating) {
        return;
    }
    item_model->ToggleFavorite(program_id);

    if (UISettings::values.favorited_ids.contains(program_id)) {
        item_model->sort(tree_view->header()->sortIndicatorSection(),
                         tree_view->header()->sortIndicatorOrder());
    }
    OnTextChanged(search_field->filterText());
    ScheduleLegacyIcons();
}

void GameList::CancelLegacyIcons() {
    // Only the list's own slots: the provider also serves the image leaves of the composition,
    // whose requests must survive a change of what the view asks for.
    for (std::size_t slot = 0; slot < legacy_icon_requests.size(); ++slot) {
        media_provider->CancelSlot(this, QStringLiteral("legacy:%1").arg(slot));
    }
    legacy_icon_requests = {};
    legacy_icon_results.clear();
}

void GameList::ScheduleLegacyIcons() {
    // No prefetch while a game runs; ResumeAfterGame schedules once.
    if (suspended_for_game || legacy_icon_update_queued) {
        return;
    }
    legacy_icon_update_queued = true;
    QTimer::singleShot(0, this, [this] {
        legacy_icon_update_queued = false;
        RequestVisibleLegacyIcons();
    });
}

void GameList::RequestVisibleLegacyIcons() {
    // A timer queued before SuspendForGame can still fire: the provider would drop the requests
    // without a callback and leave the slots marked in flight. ResumeAfterGame schedules again.
    // Untested in the harness: its library entries carry no icons, so no request would go out.
    if (suspended_for_game) {
        return;
    }
    // What the current view paints, and therefore asks the media provider for:
    //  - Classic (no row fields, no text list): the entry icon at the global icon size, as the
    //    legacy DecorationRole every Classic delegate and accessibility read;
    //  - themed cards (grid, carousel): cover then icon at the card's art size (only the icon, square,
    //    when the fields name `icon`);
    //  - themed rows (tree, list) with an `icon` field: the icon at the field's size;
    //  - themed rows without an `icon` field and the plain text list: nothing at all.
    const qreal dpr = devicePixelRatioF();
    const u32 icon_size = UISettings::values.game_icon_size.GetValue();
    const bool flat_cards = !m_isTreeMode && !text_list;
    int role = Qt::DecorationRole;
    QSize logical(static_cast<int>(icon_size), static_cast<int>(icon_size));
    std::vector<std::string> sources{"icon"};
    bool wanted = legacy_icons_enabled && icon_size != 0 && !text_list;
    if (collection_style.Themed() || text_list) {
        role = GameListItemPath::ArtRole;
        if (flat_cards) {
            logical = (m_currentView == carousel_view ? carousel_view->Card() : grid_view->Card())
                          ->ArtSize();
            // A card with an `icon` field shows the icon even where a cover exists (8.8).
            sources = collection_style.HasIconField() ? std::vector<std::string>{"icon"}
                                                      : std::vector<std::string>{"cover", "icon"};
            wanted = true;
        } else {
            const int field = collection_style.IconFieldSize();
            logical = QSize(field, field);
            wanted = field > 0;
        }
    }
    std::string demand = std::to_string(role) + "|" + std::to_string(logical.width()) + "x" +
                         std::to_string(logical.height()) + "@" + std::to_string(dpr);
    for (const auto& source : sources) {
        demand += "|" + source;
    }
    if (demand != art_demand || dpr != last_legacy_icon_dpr || icon_size != last_legacy_icon_size) {
        CancelLegacyIcons();
        if (demand != art_demand) {
            // Art of the previous demand is another size or another source (a cover where the new
            // view wants the icon): drop it so no view paints what it did not ask for.
            const auto clear = [this](const auto& self, const QModelIndex& parent) -> void {
                for (int row = 0; row < item_model->rowCount(parent); ++row) {
                    const auto index = item_model->index(row, 0, parent);
                    if (index.data(GameListItemPath::ArtRole).isValid()) {
                        item_model->setData(index, QVariant(), GameListItemPath::ArtRole);
                    }
                    self(self, index);
                }
            };
            clear(clear, {});
        }
        art_demand = demand;
        last_legacy_icon_size = icon_size;
        last_legacy_icon_dpr = dpr;
    }
    if (!wanted || populating || !m_currentView || !m_currentView->viewport()->isVisible()) {
        return;
    }

    const QRect viewport = m_currentView->viewport()->rect();
    const auto physical = [&](int value) {
        return std::clamp(qRound(static_cast<qreal>(value) * dpr), 1,
                          DesktopTheme::MediaProvider::MaxOutputDimension);
    };
    const int pixels = physical(std::max(logical.width(), logical.height()));
    const bool icon_only = sources.size() == 1;

    // Keep one request per worker. A completion releases its slot and checks the current
    // viewport again, so work started before a scroll cannot crowd out newly visible rows.
    const auto request_icon = [&](const QModelIndex& index) {
        const auto slot = std::ranges::find_if(legacy_icon_requests, [](const auto& slot) { return !slot; });
        if (slot == legacy_icon_requests.end()) {
            return false;
        }
        const auto source = ToSource(index);
        const auto* item = item_model->itemFromIndex(source);
        if (!item || item->type() != static_cast<int>(GameListItemType::Game)) {
            return true;
        }

        const QPersistentModelIndex key(source);
        if (legacy_icon_results.contains(key) || std::ranges::find(legacy_icon_requests, std::optional{key}) !=
                                                     legacy_icon_requests.end()) {
            return true;
        }
        if (role == Qt::DecorationRole) {
            const auto existing = item->QStandardItem::data(Qt::DecorationRole).value<QPixmap>();
            if (!existing.isNull() && std::max(existing.width(), existing.height()) == pixels &&
                existing.devicePixelRatio() == dpr) {
                return true;
            }
        }
        const auto src = item->data(GameListItemPath::IconSourceRole).value<GameListIconSource>();
        // A cover may exist without an icon; only an icon-only demand has nothing to ask for.
        if (icon_only && src.manual_path.isEmpty() && src.scraped_path.isEmpty() &&
            src.encoded_bytes.isEmpty()) {
            return true;
        }
        if (src.encoded_bytes.size() > DesktopTheme::MediaProvider::MaxInputBytes) {
            legacy_icon_results.insert(key);
            LOG_WARNING(Frontend, "Legacy game icon for '{}' exceeds the input size limit",
                        source.data(GameListItemPath::FullPathRole).toString().toStdString());
            return true;
        }

        const auto slot_id = static_cast<std::size_t>(slot - legacy_icon_requests.begin());
        *slot = key;
        DesktopTheme::MediaRequest req;
        req.receiver = this;
        req.slot_id = QStringLiteral("legacy:%1").arg(slot_id);
        req.program_id = source.data(GameListItemPath::ProgramIdRole).toULongLong();
        req.custom_icon_path = src.manual_path;
        req.scraped_icon_path = src.scraped_path;
        req.encoded_icon_bytes = src.encoded_bytes;
        req.sources = sources;
        req.logical_width = logical.width();
        req.logical_height = logical.height();
        req.dpr = dpr;
        req.fit = DesktopTheme::Fit::Contain;
        req.callback = [this, key, slot_id, role](const DesktopTheme::MediaResult& result) {
            legacy_icon_requests[slot_id].reset();
            if (key.isValid()) {
                legacy_icon_results.insert(key);
                if (!result.pixmap.isNull()) {
                    item_model->setData(key, result.pixmap, role);
                }
            }
            ScheduleLegacyIcons();
        };
        media_provider->Request(std::move(req));
        return true;
    };

    if (m_isTreeMode) {
        for (auto index = tree_view->indexAt(viewport.topLeft()); index.isValid();
             index = tree_view->indexBelow(index)) {
            if (tree_view->visualRect(index).top() > viewport.bottom() || !request_icon(index)) {
                break;
            }
        }
        return;
    }
    for (int row = 0; row < projection->rowCount(); ++row) {
        const auto index = projection->index(row, 0);
        if (m_currentView->visualRect(index).intersects(viewport) && !request_icon(index)) {
            break;
        }
    }
}

void GameList::PopupContextMenu(const QPoint& menu_location) {
    QModelIndex item = m_currentView->indexAt(menu_location);
    if (!item.isValid()) {
        if (m_isTreeMode)
            return;

        QMenu blank_menu;
        QAction* addGameDirAction = blank_menu.addAction(tr("&Add New Game Directory"));

        connect(addGameDirAction, &QAction::triggered, this, &GameList::AddDirectory);
        blank_menu.exec(m_currentView->viewport()->mapToGlobal(menu_location));
        return;
    }

    ShowEntryMenu(ToSource(item), m_currentView->viewport()->mapToGlobal(menu_location));
}

void GameList::ShowEntryMenu(const QModelIndex& selected, const QPoint& global) {
    QMenu context_menu;
    switch (selected.data(GameListItem::TypeRole).value<GameListItemType>()) {
    case GameListItemType::Game:
        AddGamePopup(context_menu, selected);
        break;
    case GameListItemType::CustomDir:
        AddPermDirPopup(context_menu, selected);
        AddCustomDirPopup(context_menu, selected);
        break;
    case GameListItemType::SdmcDir:
    case GameListItemType::UserNandDir:
    case GameListItemType::SysNandDir:
        AddPermDirPopup(context_menu, selected);
        break;
    case GameListItemType::Favorites:
        AddFavoritesPopup(context_menu);
        break;
    default:
        break;
    }
    context_menu.exec(global);
}

void GameList::AddGamePopup(QMenu& context_menu, const QModelIndex& selected) {
    const auto game = KeyFor(selected);
    const auto program_id = game.program_id;
    const auto path = game.path.toStdString();
    const auto cursor = CaptureCursor(selected);
    // TODO(crueter): Refactor this and make it less bad
    QAction* favorite = context_menu.addAction(tr("Favorite"));
    context_menu.addSeparator();
    QAction* start_game = context_menu.addAction(tr("Start Game"));
    QAction* start_game_global =
        context_menu.addAction(tr("Start Game without Custom Configuration"));
    context_menu.addSeparator();
    QAction* open_save_location = context_menu.addAction(tr("Open Save Data Location"));
    QAction* open_mod_location = context_menu.addAction(tr("Open Mod Data Location"));
    QAction* open_transferable_shader_cache =
        context_menu.addAction(tr("Open Transferable Pipeline Cache"));
    QAction* ryujinx = context_menu.addAction(tr("Link to Ryujinx"));
    context_menu.addSeparator();
    QMenu* remove_menu = context_menu.addMenu(tr("Remove"));
    QAction* remove_update = remove_menu->addAction(tr("Remove Installed Update"));
    QAction* remove_dlc = remove_menu->addAction(tr("Remove All Installed DLC"));
    QAction* remove_custom_config = remove_menu->addAction(tr("Remove Custom Configuration"));
    QAction* remove_cache_storage = remove_menu->addAction(tr("Remove Cache Storage"));
    QAction* remove_gl_shader_cache = remove_menu->addAction(tr("Remove OpenGL Pipeline Cache"));
    QAction* remove_vk_shader_cache = remove_menu->addAction(tr("Remove Vulkan Pipeline Cache"));
    remove_menu->addSeparator();
    QAction* remove_shader_cache = remove_menu->addAction(tr("Remove All Pipeline Caches"));
    QAction* remove_all_content = remove_menu->addAction(tr("Remove All Installed Contents"));
    QMenu* play_time_menu = context_menu.addMenu(tr("Manage Play Time"));
    QAction* set_play_time = play_time_menu->addAction(tr("Edit Play Time Data"));
    QAction* remove_play_time_data = play_time_menu->addAction(tr("Remove Play Time Data"));
    QMenu* dump_romfs_menu = context_menu.addMenu(tr("Dump RomFS"));
    QAction* dump_romfs = dump_romfs_menu->addAction(tr("Dump RomFS"));
    QAction* dump_romfs_sdmc = dump_romfs_menu->addAction(tr("Dump RomFS to SDMC"));
    QAction* verify_integrity = context_menu.addAction(tr("Verify Integrity"));
    QAction* copy_tid = context_menu.addAction(tr("Copy Title ID to Clipboard"));
#if !defined(__APPLE__)
    QMenu* shortcut_menu = context_menu.addMenu(tr("Create Shortcut"));
    QAction* create_desktop_shortcut = shortcut_menu->addAction(tr("Add to Desktop"));
    QAction* create_applications_menu_shortcut =
        shortcut_menu->addAction(tr("Add to Applications Menu"));
#endif
    context_menu.addSeparator();
    QAction* edit_metadata = context_menu.addAction(tr("Edit Metadata..."));
    QAction* properties = context_menu.addAction(tr("Configure Game"));

    favorite->setVisible(program_id != 0);
    favorite->setCheckable(true);
    favorite->setChecked(UISettings::values.favorited_ids.contains(program_id));
    open_save_location->setVisible(program_id != 0);
    open_mod_location->setVisible(program_id != 0);
    open_transferable_shader_cache->setVisible(program_id != 0);
    remove_update->setVisible(program_id != 0);
    remove_dlc->setVisible(program_id != 0);
    remove_gl_shader_cache->setVisible(program_id != 0);
    remove_vk_shader_cache->setVisible(program_id != 0);
    remove_shader_cache->setVisible(program_id != 0);
    remove_all_content->setVisible(program_id != 0);

    connect(favorite, &QAction::triggered, this,
            [this, program_id]() { ToggleFavorite(program_id); });
    connect(open_save_location, &QAction::triggered, this, [this, program_id, path]() {
        emit OpenFolderRequested(program_id, GameListOpenTarget::SaveData, path);
    });
    connect(start_game, &QAction::triggered, this, [this, cursor, game] {
        LaunchEntry(cursor, game.path, game.program_id, StartGameType::Normal);
    });
    connect(start_game_global, &QAction::triggered, this, [this, cursor, game] {
        LaunchEntry(cursor, game.path, game.program_id, StartGameType::Global);
    });
    connect(open_mod_location, &QAction::triggered, this, [this, program_id, path]() {
        emit OpenFolderRequested(program_id, GameListOpenTarget::ModData, path);
    });
    connect(open_transferable_shader_cache, &QAction::triggered, this,
            [this, program_id]() { emit OpenTransferableShaderCacheRequested(program_id); });
    connect(remove_all_content, &QAction::triggered, this, [this, program_id]() {
        emit RemoveInstalledEntryRequested(program_id, QtCommon::Game::InstalledEntryType::Game);
    });
    connect(remove_update, &QAction::triggered, this, [this, program_id]() {
        emit RemoveInstalledEntryRequested(program_id, QtCommon::Game::InstalledEntryType::Update);
    });
    connect(remove_dlc, &QAction::triggered, this, [this, program_id]() {
        emit RemoveInstalledEntryRequested(program_id,
                                           QtCommon::Game::InstalledEntryType::AddOnContent);
    });
    connect(remove_gl_shader_cache, &QAction::triggered, this, [this, program_id, path]() {
        emit RemoveFileRequested(program_id, QtCommon::Game::GameListRemoveTarget::GlShaderCache,
                                 path);
    });
    connect(remove_vk_shader_cache, &QAction::triggered, this, [this, program_id, path]() {
        emit RemoveFileRequested(program_id, QtCommon::Game::GameListRemoveTarget::VkShaderCache,
                                 path);
    });
    connect(remove_shader_cache, &QAction::triggered, this, [this, program_id, path]() {
        emit RemoveFileRequested(program_id, QtCommon::Game::GameListRemoveTarget::AllShaderCache,
                                 path);
    });
    connect(remove_custom_config, &QAction::triggered, this, [this, program_id, path]() {
        emit RemoveFileRequested(program_id,
                                 QtCommon::Game::GameListRemoveTarget::CustomConfiguration, path);
    });
    connect(set_play_time, &QAction::triggered, this,
            [this, program_id]() { emit SetPlayTimeRequested(program_id); });
    connect(remove_play_time_data, &QAction::triggered, this,
            [this, program_id]() { emit RemovePlayTimeRequested(program_id); });
    connect(remove_cache_storage, &QAction::triggered, this, [this, program_id, path] {
        emit RemoveFileRequested(program_id, QtCommon::Game::GameListRemoveTarget::CacheStorage,
                                 path);
    });
    connect(dump_romfs, &QAction::triggered, this, [this, program_id, path]() {
        emit DumpRomFSRequested(program_id, path, DumpRomFSTarget::Normal);
    });
    connect(dump_romfs_sdmc, &QAction::triggered, this, [this, program_id, path]() {
        emit DumpRomFSRequested(program_id, path, DumpRomFSTarget::SDMC);
    });
    connect(verify_integrity, &QAction::triggered, this,
            [this, path]() { emit VerifyIntegrityRequested(path); });
    connect(copy_tid, &QAction::triggered, this,
            [this, program_id]() { emit CopyTIDRequested(program_id); });
#if !defined(__APPLE__)
    connect(create_desktop_shortcut, &QAction::triggered, this, [this, program_id, path]() {
        emit CreateShortcut(program_id, path, QtCommon::Game::ShortcutTarget::Desktop);
    });
    connect(create_applications_menu_shortcut, &QAction::triggered, this,
            [this, program_id, path]() {
                emit CreateShortcut(program_id, path, QtCommon::Game::ShortcutTarget::Applications);
            });
#endif
    connect(properties, &QAction::triggered, this,
            [this, path, program_id]() { emit OpenPerGameGeneralRequested(path, program_id); });
    connect(edit_metadata, &QAction::triggered, this,
            [this, path, program_id]() { emit EditMetadataRequested(path, program_id); });

    connect(ryujinx, &QAction::triggered, this,
            [this, program_id]() { emit LinkToRyujinxRequested(program_id); });
};

void GameList::AddCustomDirPopup(QMenu& context_menu, QModelIndex selected) {
    UISettings::GameDir& game_dir =
        UISettings::values.game_dirs[selected.data(GameListDir::GameDirRole).toInt()];

    QAction* deep_scan = context_menu.addAction(tr("Scan Subfolders"));
    QAction* delete_dir = context_menu.addAction(tr("Remove Game Directory"));

    deep_scan->setCheckable(true);
    deep_scan->setChecked(game_dir.deep_scan);

    connect(deep_scan, &QAction::triggered, this, [this, &game_dir] {
        game_dir.deep_scan = !game_dir.deep_scan;
        PopulateAsync(UISettings::values.game_dirs);
    });
    connect(delete_dir, &QAction::triggered, this, [this, &game_dir, selected] {
        UISettings::values.game_dirs.removeOne(game_dir);
        item_model->invisibleRootItem()->removeRow(selected.row());
        OnTextChanged(search_field->filterText());
    });
}

void GameList::AddPermDirPopup(QMenu& context_menu, QModelIndex selected) {
    const int game_dir_index = selected.data(GameListDir::GameDirRole).toInt();

    QAction* move_up = context_menu.addAction(tr("\u25B2 Move Up"));
    QAction* move_down = context_menu.addAction(tr("\u25bc Move Down"));
    QAction* open_directory_location = context_menu.addAction(tr("Open Directory Location"));

    const int row = selected.row();

    move_up->setEnabled(row > 1);
    move_down->setEnabled(row < item_model->rowCount() - 2);

    connect(move_up, &QAction::triggered, this, [this, selected, row, game_dir_index] {
        const int other_index = selected.sibling(row - 1, 0).data(GameListDir::GameDirRole).toInt();
        std::swap(UISettings::values.game_dirs[game_dir_index],
                  UISettings::values.game_dirs[other_index]);
        item_model->setData(selected, QVariant(other_index), GameListDir::GameDirRole);
        item_model->setData(selected.sibling(row - 1, 0), QVariant(game_dir_index),
                            GameListDir::GameDirRole);
        QList<QStandardItem*> items = item_model->takeRow(row);
        item_model->invisibleRootItem()->insertRow(row - 1, items);
        tree_view->setExpanded(selected.sibling(row - 1, 0),
                               UISettings::values.game_dirs[other_index].expanded);
    });

    connect(move_down, &QAction::triggered, this, [this, selected, row, game_dir_index] {
        const int other_index = selected.sibling(row + 1, 0).data(GameListDir::GameDirRole).toInt();
        std::swap(UISettings::values.game_dirs[game_dir_index],
                  UISettings::values.game_dirs[other_index]);
        item_model->setData(selected, QVariant(other_index), GameListDir::GameDirRole);
        item_model->setData(selected.sibling(row + 1, 0), QVariant(game_dir_index),
                            GameListDir::GameDirRole);
        const QList<QStandardItem*> items = item_model->takeRow(row);
        item_model->invisibleRootItem()->insertRow(row + 1, items);
        tree_view->setExpanded(selected.sibling(row + 1, 0),
                               UISettings::values.game_dirs[other_index].expanded);
    });

    connect(open_directory_location, &QAction::triggered, this, [this, game_dir_index] {
        emit OpenDirectory(
            QString::fromStdString(UISettings::values.game_dirs[game_dir_index].path));
    });
}

void GameList::AddFavoritesPopup(QMenu& context_menu) {
    QAction* clear = context_menu.addAction(tr("Clear"));

    connect(clear, &QAction::triggered, this, [this] {
        UISettings::values.favorited_ids.clear();
        item_model->invisibleRootItem()->child(0)->removeRows(
            0, item_model->invisibleRootItem()->child(0)->rowCount());
        tree_view->setRowHidden(0, item_model->invisibleRootItem()->index(), true);
    });
}

void GameList::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QWidget::changeEvent(event);
}

void GameList::RetranslateUI() {
    item_model->RetranslateUI();
    play_action->setText(tr("Play"));
    properties_action->setText(tr("Properties"));
    add_directory_action->setText(tr("Add New Game Directory"));
}

void GameList::SetupScrollAnimation() {
    auto setup = [this](QVariantAnimation* anim, QScrollBar* bar) {
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->setDuration(200);
        connect(anim, &QVariantAnimation::valueChanged, this,
                [bar](const QVariant& value) { bar->setValue(value.toInt()); });
    };

    vertical_scroll = new QVariantAnimation(this);
    horizontal_scroll = new QVariantAnimation(this);

    setup(vertical_scroll, tree_view->verticalScrollBar());
    setup(horizontal_scroll, tree_view->horizontalScrollBar());

    setup(vertical_scroll, grid_view->verticalScrollBar());
    setup(horizontal_scroll, grid_view->horizontalScrollBar());

    setup(vertical_scroll, list_view->verticalScrollBar());
}

bool GameList::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::Paint && m_currentView && obj == m_currentView->viewport()) {
        ++library_paints;
    }
    if (m_currentView && obj == m_currentView->viewport() &&
        (event->type() == QEvent::Show || event->type() == QEvent::Resize)) {
        ScheduleLegacyIcons();
    }
    if (obj == m_currentView->viewport() && event->type() == QEvent::Wheel) {
        QWheelEvent* wheelEvent = static_cast<QWheelEvent*>(event);

        bool horizontal = wheelEvent->modifiers() & Qt::ShiftModifier;

        int deltaX = wheelEvent->angleDelta().x();
        int deltaY = wheelEvent->angleDelta().y();

        if (horizontal && deltaY != 0 && deltaX == 0) {
            deltaX = deltaY;
            deltaY = 0;
        }

        if (deltaY != 0) {
            if (vertical_scroll->state() == QAbstractAnimation::Stopped)
                vertical_scroll_target = m_currentView->verticalScrollBar()->value();

            vertical_scroll_target -= deltaY;
            vertical_scroll_target =
                qBound(0, vertical_scroll_target, m_currentView->verticalScrollBar()->maximum());

            vertical_scroll->stop();
            vertical_scroll->setStartValue(m_currentView->verticalScrollBar()->value());
            vertical_scroll->setEndValue(vertical_scroll_target);
            if (suspended_for_game) {
                // No animation while a game runs: the final position at once.
                m_currentView->verticalScrollBar()->setValue(vertical_scroll_target);
            } else {
                vertical_scroll->start();
            }
        }

        if (deltaX != 0) {
            if (horizontal_scroll->state() == QAbstractAnimation::Stopped)
                horizontal_scroll_target = m_currentView->horizontalScrollBar()->value();

            horizontal_scroll_target -= deltaX;
            horizontal_scroll_target = qBound(0, horizontal_scroll_target,
                                              m_currentView->horizontalScrollBar()->maximum());

            horizontal_scroll->stop();
            horizontal_scroll->setStartValue(m_currentView->horizontalScrollBar()->value());
            horizontal_scroll->setEndValue(horizontal_scroll_target);
            if (suspended_for_game) {
                // No animation while a game runs: the final position at once.
                m_currentView->horizontalScrollBar()->setValue(horizontal_scroll_target);
            } else {
                horizontal_scroll->start();
            }
        }

        return true;
    }

    if (obj == m_currentView->viewport() && event->type() == QEvent::MouseButtonPress) {
        QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);

        QModelIndex index = m_currentView->indexAt(mouseEvent->pos());
        if (!index.isValid()) {
            m_currentView->selectionModel()->clearSelection();
            m_currentView->setCurrentIndex(QModelIndex());
        }
    }

    if (obj == grid_view->viewport() && event->type() == QEvent::Resize) {
        grid_view->UpdateIconSize();
        return true;
    }

    if (obj == carousel_view->viewport() && event->type() == QEvent::Resize) {
        carousel_view->UpdateIconSize();
        return true;
    }

    return QWidget::eventFilter(obj, event);
}

GameListPlaceholder::GameListPlaceholder(MainWindow* parent) : QWidget{parent} {
    layout = new QVBoxLayout;
    image = new QLabel;
    text = new QLabel;
    layout->setAlignment(Qt::AlignCenter);
    image->setPixmap(QIcon::fromTheme(QStringLiteral("plus_folder")).pixmap(200));

    RetranslateUI();
    QFont font = text->font();
    font.setPointSize(20);
    text->setFont(font);
    text->setAlignment(Qt::AlignHCenter);
    image->setAlignment(Qt::AlignHCenter);

    layout->addWidget(image);
    layout->addWidget(text);
    setLayout(layout);
}

GameListPlaceholder::~GameListPlaceholder() = default;

void GameListPlaceholder::mouseDoubleClickEvent(QMouseEvent* event) {
    emit GameListPlaceholder::AddDirectory();
}

void GameListPlaceholder::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QWidget::changeEvent(event);
}

void GameListPlaceholder::RetranslateUI() {
    text->setText(tr("Double-click to add a new folder to the game list"));
}
