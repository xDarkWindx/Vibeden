// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Theme host cases. The game list, the models and the theme code are production code; the emulator
// core, the scanner and the controller are the stubs of library.cpp.

#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <QAction>
#include <QBoxLayout>
#include <QStackedLayout>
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
#include "yuzu/theme/host.h"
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

using Json = nlohmann::json;

DesktopTheme::Manifest ParseOrDie(const Json& json) {
    auto parsed = DesktopTheme::ParseManifest(json.dump());
    if (auto* error = std::get_if<DesktopTheme::Error>(&parsed)) {
        std::fprintf(stderr, "%s: %s\n", error->path.c_str(), error->message.c_str());
    }
    CHECK(std::holds_alternative<DesktopTheme::Manifest>(parsed));
    return std::get<DesktopTheme::Manifest>(std::move(parsed));
}

Json UiLayer(const Json& layout) {
    return {{"formatVersion", 1}, {"id", "t"}, {"name", "T"}, {"ui", {{"layout", layout}}}};
}

DesktopTheme::BuiltLayer BuildOrDie(const DesktopTheme::Node& node, const char* path,
                                    DesktopTheme::CommandRegistry& registry) {
    auto built = DesktopTheme::BuildHost(node, path, registry);
    CHECK(std::holds_alternative<DesktopTheme::BuiltLayer>(built));
    return std::get<DesktopTheme::BuiltLayer>(std::move(built));
}

// 3a item 3: containers, the three actions presentations, slots and unbuilt components.
void ExerciseBuildHost() {
    Fixture fixture;
    DesktopTheme::CommandRegistry registry;
    CHECK(registry.Bind("play", fixture.list->PlayAction()));
    CHECK(registry.Bind("properties", fixture.list->PropertiesAction()));

    const Json items = Json::array({"play", "properties", "sort-title"});
    const auto manifest = ParseOrDie(UiLayer({
        {"type", "column"}, {"gap", 7}, {"padding", 3}, {"children", Json::array({
            {{"id", "bar"}, {"type", "actions"}, {"items", items}, {"presentation", "buttons"}},
            {{"id", "menu"}, {"type", "actions"}, {"items", items}, {"presentation", "menu"}},
            {{"id", "icons"}, {"type", "actions"}, {"items", items}, {"presentation", "iconButtons"}},
            {{"id", "layers"}, {"type", "stack"}, {"grow", 2}, {"children", Json::array({
                {{"id", "back"}, {"type", "actions"}, {"items", Json::array({"play"})}},
                {{"id", "host"}, {"type", "libraryHost"}, {"grow", 4}}})}}})}}));
    auto layer = BuildOrDie(*DesktopTheme::ResolveLayout(*manifest.ui, "", 800), "$.ui.layout", registry);
    std::unique_ptr<QWidget> root(layer.root);
    CHECK(layer.library_slot && layer.library_slot->objectName() == QStringLiteral("host"));
    CHECK(!layer.collection_slot && !layer.search_slot && layer.notes.empty());

    auto* column = qobject_cast<QBoxLayout*>(root->layout());
    CHECK(column && column->direction() == QBoxLayout::TopToBottom && column->spacing() == 7);
    CHECK(column->contentsMargins().left() == 3 && column->count() == 4);
    CHECK(column->stretch(3) == 2 && column->stretch(0) == 0);

    const auto buttons_of = [&](const char* name) {
        auto* holder = root->findChild<QWidget*>(QLatin1String(name));
        CHECK(holder);
        return holder->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly);
    };
    const auto bar = buttons_of("bar");
    CHECK(bar.size() == 3 && bar[0]->defaultAction() == registry.Resolve("play") &&
          bar[1]->defaultAction() == registry.Resolve("properties") &&
          bar[2]->defaultAction() == registry.Resolve("sort-title") && !bar[2]->isEnabled());
    // Buttons keep the layout order of `items`.
    CHECK(qobject_cast<QBoxLayout*>(bar[0]->parentWidget()->layout())->direction() ==
          QBoxLayout::TopToBottom);  // the parent is a column

    const auto menu_buttons = buttons_of("menu");
    CHECK(menu_buttons.size() == 1 && menu_buttons[0]->menu());
    const auto menu_actions = menu_buttons[0]->menu()->actions();
    CHECK(menu_actions.size() == 3 && menu_actions[0] == registry.Resolve("play") &&
          menu_actions[2] == registry.Resolve("sort-title"));
    CHECK(!menu_buttons[0]->accessibleName().isEmpty());

    const auto icons = buttons_of("icons");
    CHECK(icons.size() == 3 && !icons[0]->toolTip().isEmpty() && !icons[0]->accessibleName().isEmpty());
    // Without an icon the icon-only button keeps its text, so it never renders blank.
    CHECK(icons[0]->toolButtonStyle() == Qt::ToolButtonTextOnly);

    auto* stack = qobject_cast<QStackedLayout*>(root->findChild<QWidget*>(QStringLiteral("layers"))->layout());
    CHECK(stack && stack->stackingMode() == QStackedLayout::StackAll && stack->count() == 2);
    CHECK(stack->widget(0)->objectName() == QStringLiteral("back") &&
          stack->widget(1)->objectName() == QStringLiteral("host"));
}

// Library layer: slots for the collection and search, the view mapping, and notes for components the
// first delivery does not build.
void ExerciseBuildLibrary() {
    DesktopTheme::CommandRegistry registry;
    const auto build = [&](const char* view, const Json& extra) {
        Json children = Json::array({
            {{"id", "games"}, {"type", "collection"}, {"view", view}, {"grow", 1}},
            {{"id", "find"}, {"type", "search"}}});
        for (const auto& node : extra) {
            children.push_back(node);
        }
        const auto manifest = ParseOrDie({{"formatVersion", 1}, {"id", "t"}, {"name", "T"},
            {"library", {{"layout", {{"type", "column"}, {"children", children}}}}}});
        auto layer = BuildOrDie(*DesktopTheme::ResolveLayout(*manifest.library, "", 800),
                                "$.library.layout", registry);
        std::unique_ptr<QWidget> root(layer.root);
        CHECK(layer.collection_slot && layer.search_slot && !layer.library_slot);
        return std::make_pair(layer.collection_view, layer.notes);
    };
    CHECK(build("tree", Json::array()).first == DesktopTheme::View::Tree);
    CHECK(build("grid", Json::array()).first == DesktopTheme::View::Grid);
    CHECK(build("carousel", Json::array()).first == DesktopTheme::View::Carousel);
    const auto list = build("list", Json::array());
    CHECK(list.first == DesktopTheme::View::List && list.second.size() == 1);
    const auto unbuilt = build("grid", Json::array({
        {{"type", "details"}}, {{"type", "text"}, {"field", "title"}}, {{"type", "hints"}},
        {{"type", "image"}, {"sources", Json::array({"cover"})}}}));
    CHECK(unbuilt.second.size() == 4);

    // A second search field is not built; a duplicate library host is a problem, not a crash.
    const auto doubled = build("grid", Json::array({{{"type", "search"}}}));
    CHECK(doubled.second.size() == 1);
    DesktopTheme::Node row;
    row.kind = DesktopTheme::Kind::Row;
    row.children.resize(2);
    row.children[0].kind = row.children[1].kind = DesktopTheme::Kind::LibraryHost;
    const auto problem = DesktopTheme::BuildHost(row, "$.ui.layout", registry);
    CHECK(std::holds_alternative<DesktopTheme::BuildProblem>(problem) &&
          std::get<DesktopTheme::BuildProblem>(problem).json_path == "$.ui.layout.children[1]");
}

} // namespace

void ExerciseTheme() {
    ExerciseCommandRegistry();
    ExerciseBuildHost();
    ExerciseBuildLibrary();
}
