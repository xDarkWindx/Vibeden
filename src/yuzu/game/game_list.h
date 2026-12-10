// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QPushButton>
#include <QSet>
#include <QStandardItemModel>
#include <QString>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

#include "common/common_types.h"
#include "core/core.h"
#include "frontend_common/play_time_manager.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/library_metadata.h"
#include "qt_common/game_list/model.h"
#include "qt_common/util/game.h"
#include "yuzu/game/carousel.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/row_fields.h"
#include "yuzu/theme/entry_snapshot.h"

class QVariantAnimation;

class GameCard;
class GameListModel;
class GameListProjection;
class GameTree;
class GameGrid;
class GameListSearchField;
class ControllerNavigation;
class GameListWorker;
class GameListDir;
class MainWindow;
enum class AmLaunchType;
enum class StartGameType;

class GameCarousel;
class GameRowDelegate;
class GameRowList;

class QAbstractItemView;
class QAction;
namespace Core {
class System;
}

namespace FileSys {
class ManualContentProvider;
class VfsFilesystem;
} // namespace FileSys

namespace DesktopTheme {
class MediaProvider;
} // namespace DesktopTheme

enum class GameListOpenTarget {
    SaveData,
    ModData,
};

enum class DumpRomFSTarget {
    Normal,
    SDMC,
};

class GameList : public QWidget {
    Q_OBJECT

public:
    explicit GameList(std::shared_ptr<FileSys::VfsFilesystem> vfs_,
                      FileSys::ManualContentProvider* provider_,
                      PlayTime::PlayTimeManager& play_time_manager_, Core::System& system_,
                      MainWindow* parent = nullptr);
    ~GameList() override;

    void ActivateSingleFilterResult();
    void RestoreAfterLaunch();
    void ClearFilter();
    void SetFilterFocus();
    void SetFilterVisible(bool visibility);
    bool ShowTransientSearch();
    void HideTransientSearch();
    bool IsEmpty() const;

    void PopulateAsync(QVector<UISettings::GameDir>& game_dirs);

    void SaveInterfaceLayout();
    void LoadInterfaceLayout();

    QStandardItemModel* GetModel() const;

    /// Disables events from the emulated controller
    void UnloadController();

    void ResetViewMode();

    // Persistent actions for the theme command registry. They resolve the source index of the current
    // game when triggered, so a layout can place them anywhere without holding an index.
    QAction* PlayAction() const {
        return play_action;
    }
    QAction* PropertiesAction() const {
        return properties_action;
    }
    QAction* AddDirectoryAction() const {
        return add_directory_action;
    }
    QAction* GameMenuAction() const {
        return game_menu_action;
    }
    QAction* SortAction(LibrarySort sort) const {
        return sort_actions[static_cast<std::size_t>(sort)];
    }
    QAction* PlatformAction(LibraryPlatform platform) const {
        return platform_actions[static_cast<std::size_t>(platform)];
    }
    // 0 small, 1 medium, 2 large.
    QAction* CardSizeAction(std::size_t index) const {
        return card_size_actions[index];
    }
    // The flat views' order, the platform they show, and a factor on the card size (session state).
    void SetLibrarySort(LibrarySort sort);
    void SetLibraryPlatform(LibraryPlatform platform);
    void SetCardScale(double scale);
    // A theme's search node look; reset puts the program's field back.
    void SetSearchLook(const QString& placeholder, const QIcon& icon, bool shortcut_hint);
    void ResetSearchLook();

    // The library's visible state (selection, scroll, filter) for a theme preview to put back.
    class ViewState {
    public:
        ViewState();
        ~ViewState();
        ViewState(const ViewState&);
        ViewState& operator=(const ViewState&);

    private:
        friend class GameList;
        struct Impl;
        std::shared_ptr<Impl> impl;
    };
    ViewState SaveViewState() const;
    void RestoreViewState(const ViewState& state);

    // For the controller router: the collection's current view, the menu of the current entry (the
    // same one the right click opens), and the controller object that feeds it.
    QWidget* CurrentView() const;
    void OpenCurrentContextMenu();
    ControllerNavigation* Controller() const {
        return controller_navigation;
    }

    // Parts a theme layout places. The collection holds whichever view is current; the search field is
    // the same widget in every layout. Until SetComposition runs, both sit directly in this widget.
    QWidget* CollectionPart() const {
        return collection_host;
    }
    QWidget* SearchPart() const;
    // Makes `root` the only composition child and returns the previous one for the caller to dispose of.
    // The caller has already moved the parts into slots of `root`.
    QWidget* SetComposition(QWidget* root);
    // Selects the collection view without touching the saved list mode; nullopt follows the setting.
    void SetCollectionView(std::optional<Settings::GameListMode> mode, bool show_legacy_icons = true);
    // What a theme's collection node asks for: the view, the flat text list, and the row fields,
    // cards and colors the delegates paint with (an empty style paints the Classic views).
    struct CollectionSpec {
        std::optional<Settings::GameListMode> mode;
        bool text_list = false;
        CardStyle style;
        GameCarousel::Depth carousel; // the strip's depth and perspective (flat by default)
    };
    void SetCollection(CollectionSpec spec);
    // Reduced motion: the carousel jumps to the selection instead of animating towards it.
    void SetReduceMotion(bool reduce);

    // Library while a game runs (design 6): media suspended (requests refused, queue dropped),
    // scroll and carousel moves jump instead of animating, no icon prefetch. What keeps running:
    // the views still repaint on Qt's demand (a visible separate-window library, an expose) and
    // keep their actions; the decode pool only finishes tasks already started, whose results are
    // discarded. Both calls are idempotent: a repeated suspend or resume does nothing.
    void SuspendForGame();
    // Restores the library once and writes the activity seen during the game in one log line.
    void ResumeAfterGame();
    [[nodiscard]] bool IsSuspendedForGame() const {
        return suspended_for_game;
    }
    // Counted since the last SuspendForGame: plain integers on the UI thread.
    struct GameActivity {
        u64 paints = 0;          // paint events of the shown collection viewport
        u64 media_requests = 0;  // Request() calls on the provider
        u64 media_discarded = 0; // requests and results the provider discarded
    };
    [[nodiscard]] GameActivity ActivityDuringGame() const;
    // A layout that omits the search node keeps the field hidden; the filter bar toggle still applies.
    void SetSearchPlaced(bool placed);
    // The search field shows the shortcut of `action` (the window's filter command) while it has one.
    void SetSearchShortcutAction(QAction* action);

    // The selected game as the presentation leaves see it; invalid without a selected game.
    DesktopTheme::EntrySnapshot CurrentEntry() const;
    // The media provider of the library (art of cards, icons and image leaves) and its root folder,
    // `<user dir>/media/` in the window; an empty root serves only the icons of the entries.
    // What the current view last asked the media provider for (role, logical size, scale, sources).
    [[nodiscard]] const std::string& ArtDemand() const {
        return art_demand;
    }
    DesktopTheme::MediaProvider* Media() const {
        return media_provider.get();
    }
    void SetMediaDirectory(std::filesystem::path media_dir);
    // The image source order of the icons and the themes' art (8.16); icons in flight are redone.
    void SetImageSourceOrder(QtCommon::GameList::MetadataSourceOrder order);

public slots:
    void RefreshGameDirectory();
    void RefreshExternalContent();
    void UpdateIconSizes();
    void OnPopulate();

signals:
    void BootGame(const QString& game_path, u64 program_id, StartGameType type);
    void OpenFolderRequested(u64 program_id, GameListOpenTarget target,
                             const std::string& game_path);
    void OpenTransferableShaderCacheRequested(u64 program_id);
    void RemoveInstalledEntryRequested(u64 program_id, QtCommon::Game::InstalledEntryType type);
    void RemoveFileRequested(u64 program_id, QtCommon::Game::GameListRemoveTarget target,
                             const std::string& game_path);
    void RemovePlayTimeRequested(u64 program_id);
    void SetPlayTimeRequested(u64 program_id);
    void DumpRomFSRequested(u64 program_id, const std::string& game_path, DumpRomFSTarget target);
    void VerifyIntegrityRequested(const std::string& game_path);
    void CopyTIDRequested(u64 program_id);
    void CreateShortcut(u64 program_id, const std::string& game_path,
                        const QtCommon::Game::ShortcutTarget target);
    void OpenPerGameGeneralRequested(const std::string& file, u64 program_id);
    void EditMetadataRequested(const std::string& file, u64 program_id);
    void LinkToRyujinxRequested(const u64& program_id);
    void OpenDirectory(const QString& directory);
    void AddDirectory();
    void ShowList(bool show);
    void PopulatingCompleted();
    void SaveConfig();
    // Every real change of CurrentEntry(): the current item, a restored cursor, a new composition or
    // view, and a filter that moves or removes the selection.
    void SelectedEntryChanged(const DesktopTheme::EntrySnapshot& entry);

private slots:
    void OnTextChanged(const QString& new_text);
    void OnFilterCloseClicked();
    void OnPopulatingCompleted(const QStringList& watch_list);

private:
    void SetupViews();
    void SetupScrollAnimation();
    bool eventFilter(QObject* obj, QEvent* event) override;
    void changeEvent(QEvent*) override;

    struct GameKey {
        u64 program_id;
        QString path;
        bool operator==(const GameKey&) const = default;
    };

    struct LibraryCursor {
        std::optional<GameKey> game;
        QPersistentModelIndex source;
        QString directory;
        int branch_type = 0;
        int occurrence = 0;
        int ordinal = 0;
        int scroll_offset = 0;
        bool collection_focused = false;
    };

    static GameKey KeyFor(const QModelIndex& source);
    QModelIndex ToSource(const QModelIndex& item) const;
    int TreeOrdinal(const QModelIndex& index) const;
    QList<QModelIndex> VisibleGames(bool include_collapsed = false) const;
    LibraryCursor CaptureCursor(const QModelIndex& source) const;
    LibraryCursor CaptureCursor() const;
    void RestoreCursor(const LibraryCursor& cursor);
    void LaunchEntry(const LibraryCursor& cursor, const QString& path, u64 program_id,
                     StartGameType type);
    void ValidateEntry(const QModelIndex& item);
    // Returns the source index of the current game, or an invalid index (with a log line) if none.
    QModelIndex CurrentGameSource(const char* command) const;

    void ToggleFavorite(u64 program_id);

    void PopupContextMenu(const QPoint& menu_location);
    // The menu of one source entry (game, folder or favorites row) at a global position.
    void ShowEntryMenu(const QModelIndex& selected, const QPoint& global);
    void AddGamePopup(QMenu& context_menu, const QModelIndex& selected);
    void AddCustomDirPopup(QMenu& context_menu, QModelIndex selected);
    void AddPermDirPopup(QMenu& context_menu, QModelIndex selected);
    void AddFavoritesPopup(QMenu& context_menu);

    void RetranslateUI();
    // Emits SelectedEntryChanged when the entry differs from the last one published, or always with
    // `force` (a new composition has new receivers).
    void PublishSelection(bool force = false);
    GameActivity RawActivity() const;
    void ScheduleLegacyIcons();
    void RequestVisibleLegacyIcons();
    void CancelLegacyIcons();

    friend class GameListSearchField;

    std::shared_ptr<FileSys::VfsFilesystem> vfs;
    FileSys::ManualContentProvider* provider;
    std::unique_ptr<DesktopTheme::MediaProvider> media_provider;
    bool suspended_for_game = false;
    u64 library_paints = 0; // every paint of the shown collection viewport
    GameActivity activity_at_suspend;
    u32 last_legacy_icon_size = 0;
    qreal last_legacy_icon_dpr = 1.0;
    bool legacy_icons_enabled = true;
    bool legacy_icon_update_queued = false;
    std::array<std::optional<QPersistentModelIndex>, 2> legacy_icon_requests;
    QSet<QPersistentModelIndex> legacy_icon_results;
    GameListSearchField* search_field = nullptr;
    DesktopTheme::EntrySnapshot published_entry;
    QAction* play_action = nullptr;
    QAction* properties_action = nullptr;
    QAction* add_directory_action = nullptr;
    QAction* game_menu_action = nullptr;
    std::array<QAction*, 3> sort_actions{};
    std::array<QAction*, 3> platform_actions{};
    std::array<QAction*, 3> card_size_actions{};
    double card_scale = 1.0;
    MainWindow* main_window = nullptr;
    QVBoxLayout* layout = nullptr;
    QWidget* collection_host = nullptr;
    QVBoxLayout* collection_layout = nullptr;
    QWidget* composition_root = nullptr;
    std::optional<Settings::GameListMode> mode_override;
    bool filter_bar_visible = true;
    bool search_placed = true;

    GameTree* tree_view = nullptr;
    GameGrid* grid_view = nullptr;
    GameCarousel* carousel_view = nullptr;
    GameRowList* list_view = nullptr;
    GameRowDelegate* tree_rows = nullptr; // the tree's name column with row fields or cards
    bool text_list = false;
    CardStyle collection_style;
    // 1-based positions of the games the tree shows, rebuilt when the visible order changes.
    mutable QHash<QPersistentModelIndex, int> tree_ordinals;
    mutable bool tree_ordinals_stale = true;
    std::string art_demand; // the art the current view asks for; a change drops what was asked
    GameListModel* item_model = nullptr;
    GameListProjection* projection = nullptr;
    LibraryCursor population_cursor;
    LibraryCursor projection_cursor;
    bool projection_was_empty = true;
    LibraryCursor tree_cursor;
    QPersistentModelIndex tree_cursor_projection;
    std::optional<LibraryCursor> launch_cursor;
    QString launch_filter;
    bool populating = false;
    Settings::GameListMode game_list_mode;

    ControllerNavigation* controller_navigation = nullptr;

    QVariantAnimation* vertical_scroll = nullptr;
    QVariantAnimation* horizontal_scroll = nullptr;
    int vertical_scroll_target = 0;
    int horizontal_scroll_target = 0;

    const PlayTime::PlayTimeManager& play_time_manager;
    Core::System& system;

    bool m_isTreeMode = true;
    QAbstractItemView* m_currentView = nullptr;
};

class GameListPlaceholder : public QWidget {
    Q_OBJECT
public:
    explicit GameListPlaceholder(MainWindow* parent = nullptr);
    ~GameListPlaceholder();

signals:
    void AddDirectory();

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void changeEvent(QEvent* event) override;
    void RetranslateUI();

    QVBoxLayout* layout = nullptr;
    QLabel* image = nullptr;
    QLabel* text = nullptr;
};
