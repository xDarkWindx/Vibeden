// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Theme host cases. The game list, the models and the theme code are production code; the emulator
// core, the scanner and the controller are the stubs of library.cpp.

#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryFile>
#include <QTest>
#include <QToolButton>

#include "core/core.h"
#include "frontend_common/play_time_manager.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "yuzu/game/game_grid.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/game_tree.h"
#include "yuzu/theme/commands.h"
#include "yuzu/theme/manifest.h"

void Check(bool passed, const char* expression, const char* file, int line);
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

using u64 = std::uint64_t;
constexpr u64 kProgram = 0x0100000000000000ULL;

QList<QStandardItem*> GameRow(const QString& title, const QString& path, u64 program_id) {
    QList<QStandardItem*> row;
    for (int column = 0; column < GameListModel::COLUMN_COUNT; ++column) {
        row.push_back(new QStandardItem(title));
    }
    auto* name = row.front();
    name->setData(static_cast<int>(GameListItemType::Game), GameListItem::TypeRole);
    name->setData(title, GameListItemPath::TitleRole);
    name->setData(path, GameListItemPath::FullPathRole);
    name->setData(QVariant::fromValue<qulonglong>(program_id), GameListItemPath::ProgramIdRole);
    name->setData(title, GameListItem::SortRole);
    return row;
}

struct Fixture {
    Core::System system;
    PlayTime::PlayTimeManager time;
    QTemporaryFile file;
    std::unique_ptr<GameList> list;
    GameListModel* source = nullptr;
    GameListDir* folder = nullptr;
    std::vector<std::pair<QString, u64>> boots;
    int add_directory_requests = 0;
    std::vector<std::pair<std::string, u64>> property_requests;

    Fixture() {
        CHECK(file.open());
        UISettings::values.game_list_mode.SetValue(Settings::GameListMode::GridView);
        UISettings::values.game_dirs = {{.path = "/games", .expanded = true}};
        UISettings::values.favorited_ids.clear();
        list = std::make_unique<GameList>(nullptr, nullptr, time, system);
        list->resize(900, 400);
        list->show();
        source = qobject_cast<GameListModel*>(list->GetModel());
        folder = new GameListDir(UISettings::values.game_dirs[0]);
        source->AddDirEntry(folder);
        source->AddEntry(GameRow(QStringLiteral("Sample"), file.fileName(), kProgram), folder);
        source->DonePopulating({});
        QApplication::processEvents();
        QObject::connect(list.get(), &GameList::BootGame, list.get(),
                         [this](const QString& path, u64 id, StartGameType) {
                             boots.emplace_back(path, id);
                         });
        QObject::connect(list.get(), &GameList::AddDirectory, list.get(),
                         [this] { ++add_directory_requests; });
        QObject::connect(list.get(), &GameList::OpenPerGameGeneralRequested, list.get(),
                         [this](const std::string& path, u64 id) {
                             property_requests.emplace_back(path, id);
                         });
        SelectFirst();
    }

    void SelectFirst() {
        auto* grid = list->findChild<GameGrid*>();
        grid->setCurrentIndex(grid->model()->index(0, 0));
    }
};

// 3a item 2: the registry binds each ID once, the layout sees one QAction instance, and a command
// without an operation becomes a disabled placeholder.
void ExerciseCommandRegistry() {
    Fixture fixture;
    DesktopTheme::CommandRegistry registry;
    CHECK(registry.Bind("play", fixture.list->PlayAction()));
    CHECK(registry.Bind("properties", fixture.list->PropertiesAction()));
    CHECK(registry.Bind("add-directory", fixture.list->AddDirectoryAction()));
    CHECK(!registry.Bind("play", fixture.list->PlayAction()));
    CHECK(!registry.Bind("not-a-command", fixture.list->PlayAction()));
    CHECK(registry.Resolve("play") == fixture.list->PlayAction());
    CHECK(registry.Resolve("play") == registry.Resolve("play"));
    CHECK(registry.Resolve("not-a-command") == nullptr);

    auto* placeholder = registry.Resolve("sort-title");
    CHECK(placeholder && !placeholder->isEnabled() && !registry.IsBound("sort-title"));
    CHECK(registry.Resolve("sort-title") == placeholder);

    // A button and a menu item over the same action run the operation once each, with the same target.
    QToolButton button;
    button.setDefaultAction(registry.Resolve("play"));
    QMenu menu;
    menu.addAction(registry.Resolve("play"));
    QTest::mouseClick(&button, Qt::LeftButton);
    CHECK(fixture.boots.size() == 1);
    menu.actions().front()->trigger();
    CHECK(fixture.boots.size() == 2);
    CHECK(fixture.boots[0] == fixture.boots[1] && fixture.boots[1].second == kProgram);

    registry.Resolve("properties")->trigger();
    CHECK(fixture.property_requests.size() == 1 && fixture.property_requests[0].second == kProgram);
    registry.Resolve("add-directory")->trigger();
    CHECK(fixture.add_directory_requests == 1);

    // Nothing selected: the command is refused, not run against a stale index.
    auto* grid = fixture.list->findChild<GameGrid*>();
    grid->setCurrentIndex({});
    registry.Resolve("play")->trigger();
    registry.Resolve("properties")->trigger();
    CHECK(fixture.boots.size() == 2 && fixture.property_requests.size() == 1);

    // A selected folder is not a game: the command is refused instead of using its path or ID.
    UISettings::values.game_list_mode.SetValue(Settings::GameListMode::TreeView);
    fixture.list->ResetViewMode();
    QApplication::processEvents();
    auto* tree = fixture.list->findChild<GameTree*>();
    tree->setCurrentIndex(fixture.folder->index());
    registry.Resolve("properties")->trigger();
    registry.Resolve("play")->trigger();
    CHECK(fixture.boots.size() == 2 && fixture.property_requests.size() == 1);

    // The reader accepts exactly the registry IDs: a new reader command needs a registry entry.
    for (const auto id : DesktopTheme::CommandIds) {
        const auto json = nlohmann::json{
            {"formatVersion", 1}, {"id", "ids"}, {"name", "Ids"},
            {"ui", {{"layout", {{"type", "row"}, {"children", nlohmann::json::array({
                {{"type", "actions"}, {"items", nlohmann::json::array({std::string(id)})}},
                {{"type", "libraryHost"}}})}}}}}};
        CHECK(std::holds_alternative<DesktopTheme::Manifest>(DesktopTheme::ParseManifest(json.dump())));
    }
}

} // namespace

void ExerciseTheme() {
    ExerciseCommandRegistry();
}
