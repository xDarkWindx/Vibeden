// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Theme host cases. The game list, the models and the theme code are production code; the emulator
// core, the scanner and the controller are the stubs of library.cpp.

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <QAction>
#include <QBoxLayout>
#include <QHBoxLayout>
#include <QStackedLayout>
#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QFontDatabase>
#include <QIcon>
#include <QFormLayout>
#include <QComboBox>
#include <QLabel>
#include <QDialog>
#include <QTranslator>
#include <QKeyEvent>
#include <QPushButton>
#include <QStyle>
#include <QTreeView>
#include <QPainter>
#include <QPointer>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QUrl>
#include <QLineEdit>
#include <QShortcut>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QCheckBox>
#include <QListWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QTemporaryFile>
#include <QTest>
#include <QToolButton>
#include <QSlider>
#include <QWidgetAction>

#include "common/logging.h"
#include "core/core.h"
#include "frontend_common/play_time_manager.h"
#include "qt_common/config/shared_translation.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/util/vk.h"
#include "yuzu/game/carousel.h"
#include "yuzu/game/game_card.h"
#include "yuzu/game/game_grid.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/game_row.h"
#include "yuzu/game/game_tree.h"
#include "hid_core/frontend/return_to_frontend_filter.h"
#include "yuzu/render/overlay_view.h"
#include "yuzu/theme/catalog.h"
#include "yuzu/theme/commands.h"
#include "yuzu/theme/controller_router.h"
#include "yuzu/theme/frontend_return.h"
#include "yuzu/theme/game_surface.h"
#include "yuzu/theme/host.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/leaves.h"
#include "yuzu/theme/media_provider.h"
#include "yuzu/theme/search_keyboard.h"
#include "yuzu/theme/path_util.h"
#include "yuzu/theme/appearance_picker.h"
#include "yuzu/theme/catalog.h"
#include "yuzu/theme/package.h"
#include "yuzu/theme/panel.h"
#include "yuzu/theme/setting_registry.h"
#include "yuzu/theme/status_leaf.h"
#include "yuzu/theme/status_chips.h"
#include "yuzu/theme/status_bar_gate.h"
#include "yuzu/theme/style_apply.h"
#include "yuzu/theme/theme_host.h"
#include "yuzu/theme/manifest.h"

void Check(bool passed, const char* expression, const char* file, int line);
bool WarnedAbout(const std::string& needle);
bool ErroredAbout(const std::string& needle);
void logged_errors_cleared();
void logged_warnings_cleared();
extern std::vector<std::string> logged_infos;
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

using u64 = std::uint64_t;
constexpr u64 kProgram = 0x0100000000000000ULL;

// The other columns stay empty, as the worker leaves a game with no play time (8.9 item 3: copying the
// title into them made the preview's playTime column repeat the title).
QList<QStandardItem*> GameRow(const QString& title, const QString& path, u64 program_id) {
    QList<QStandardItem*> row{new QStandardItem(title)};
    for (int column = 1; column < GameListModel::COLUMN_COUNT; ++column) {
        row.push_back(new QStandardItem);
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
    QWidget window;
    QHBoxLayout* hbox = nullptr;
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
        hbox = new QHBoxLayout(&window);
        list = std::make_unique<GameList>(nullptr, nullptr, time, system);
        hbox->addWidget(list.get());
        window.resize(900, 400);
        window.show();
        CHECK(QTest::qWaitForWindowExposed(&window));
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
        CHECK(std::holds_alternative<DesktopTheme::ParsedManifest>(
            DesktopTheme::ParseManifest(json.dump())));
    }
}

using Json = nlohmann::json;

DesktopTheme::Manifest ParseOrDie(const Json& json) {
    auto parsed = DesktopTheme::ParseManifest(json.dump());
    if (auto* error = std::get_if<DesktopTheme::Error>(&parsed)) {
        std::fprintf(stderr, "%s: %s\n", error->path.c_str(), error->message.c_str());
    }
    CHECK(std::holds_alternative<DesktopTheme::ParsedManifest>(parsed));
    return std::get<DesktopTheme::ParsedManifest>(std::move(parsed)).manifest;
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
    auto layer = BuildOrDie(*DesktopTheme::ResolveLayout(*manifest.ui, "", {}, 800, 800).node,
                            "$.ui.layout", registry);
    std::unique_ptr<QWidget> root(layer.root);
    CHECK(layer.library_slot && layer.library_slot->objectName() == QStringLiteral("host"));
    CHECK(!layer.collection_slot && !layer.search_slot);
    // `sort-title` has no operation: one note for the layer, however many nodes use it.
    CHECK(layer.notes.size() == 1 && layer.notes[0].find("sort-title") != std::string::npos &&
          layer.notes[0].find("play") == std::string::npos);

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

    // 4b-B10: a hidden first or last child of a three-child stack stays hidden once the tree is on
    // screen, the visible ones paint in declared order, and the current one is the topmost visible.
    // With none hidden, three children tell the declared order from the one QStackedLayout leaves.
    for (const int hidden : {-1, 0, 2}) {
        Json children = Json::array();
        for (int i = 0; i < 3; ++i) {
            Json child = {{"id", "c" + std::to_string(i)}, {"type", "actions"},
                          {"items", Json::array({"play"})}};
            if (i == hidden) {
                child["visible"] = false;
            }
            children.push_back(child);
        }
        const auto layers = ParseOrDie(UiLayer({{"type", "column"}, {"children", Json::array({
            {{"id", "three"}, {"type", "stack"}, {"children", children}},
            {{"type", "libraryHost"}}})}}));
        auto built = BuildOrDie(*DesktopTheme::ResolveLayout(*layers.ui, "", {}, 800, 800).node,
                                "$.ui.layout", registry);
        std::unique_ptr<QWidget> layered(built.root);
        layered->resize(300, 200);
        layered->show();
        QApplication::processEvents();
        auto* holder = layered->findChild<QWidget*>(QStringLiteral("three"));
        auto* three = qobject_cast<QStackedLayout*>(holder->layout());
        CHECK(three && three->count() == 3);
        std::vector<int> z; // the visible children, bottom to top
        for (auto* object : holder->children()) {
            auto* child = qobject_cast<QWidget*>(object);
            if (child != nullptr && child->isVisible()) {
                z.push_back(three->indexOf(child));
            }
        }
        const std::vector<int> expected = hidden == -1 ? std::vector<int>{0, 1, 2}
                                          : hidden == 0 ? std::vector<int>{1, 2}
                                                        : std::vector<int>{0, 1};
        CHECK((hidden == -1 || !three->widget(hidden)->isVisible()) && z == expected);
        CHECK(three->currentIndex() == expected.back());
    }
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
        auto layer = BuildOrDie(*DesktopTheme::ResolveLayout(*manifest.library, "", {}, 800, 800).node,
                                "$.library.layout", registry);
        std::unique_ptr<QWidget> root(layer.root);
        CHECK(layer.collection_slot && layer.search_slot && !layer.library_slot);
        return std::make_pair(layer.collection_view, layer.notes);
    };
    CHECK(build("tree", Json::array()).first == DesktopTheme::View::Tree);
    CHECK(build("grid", Json::array()).first == DesktopTheme::View::Grid);
    CHECK(build("carousel", Json::array()).first == DesktopTheme::View::Carousel);
    const auto list = build("list", Json::array());
    CHECK(list.first == DesktopTheme::View::List && list.second.empty());
    // 4b.3: details, text, image and hints are all built now. The v1 details panel holds a play
    // button, unbound in this registry: that is the only note.
    const auto unbuilt = build("grid", Json::array({
        {{"type", "details"}}, {{"type", "text"}, {"field", "title"}}, {{"type", "hints"}},
        {{"type", "image"}, {"sources", Json::array({"cover"})}}}));
    CHECK(unbuilt.second.size() == 1 && unbuilt.second[0].find("play") != std::string::npos);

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

// The shipped Classic package, read from the source tree (run.sh runs from the repository root).
std::string ShippedClassic() {
    std::ifstream file("src/yuzu/theme/packages/classic/theme.json");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Section 1 of the design: actions on top as buttons, search above a grid.
const char* kTop = R"json({"formatVersion": 1, "id": "top", "name": "Top",
  "ui": {"layout": {"type": "column", "children": [
      {"id": "quick", "type": "actions", "items": ["open-file", "add-directory", "settings"],
       "presentation": "buttons"},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"layout": {"type": "column", "children": [
      {"id": "find", "type": "search"},
      {"id": "games", "type": "collection", "view": "grid", "grow": 1}]}}})json";

// The same commands moved to a left column and folded into a menu, search below, grid -> carousel.
// No search node: the field stays hidden but alive, with its text, for the next layout.
const char* kNoSearch = R"json({"formatVersion": 1, "id": "nosearch", "name": "No search",
  "ui": {"layout": {"type": "libraryHost"}},
  "library": {"layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "grid", "grow": 1}]}}})json";

const char* kLateral = R"json({"formatVersion": 1, "id": "lateral", "name": "Lateral",
  "ui": {"layout": {"type": "row", "children": [
      {"type": "column", "children": [
        {"id": "quick", "type": "actions", "items": ["open-file", "add-directory", "settings"],
         "presentation": "menu"}]},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "carousel", "grow": 1},
      {"id": "find", "type": "search"}]}}})json";

// The registry the harness injects (8.20 item 6): the public settings, kept here and counting
// every write. A write announces the change as the window's own operation does, so a test sees what
// the program would show after it.
struct SimulatedSettings {
    DesktopTheme::SettingRegistry registry;
    int antialiasing = 1;
    int volume = 100;
    int vsync = 2;
    bool per_game = false;
    int writes = 0;
    std::vector<std::pair<std::string, int>> written;

    SimulatedSettings() {
        DesktopTheme::SettingEntry aa{.id = "video.antialiasing", .label = QStringLiteral("Anti-aliasing"),
                                      .options = {{0, QStringLiteral("None")}, {1, QStringLiteral("FXAA")},
                                                  {2, QStringLiteral("SMAA")}}};
        aa.read = [this] { return antialiasing; };
        aa.write = [this](int value) { Write("video.antialiasing", antialiasing, value); };
        aa.per_game = [this] { return per_game; };
        CHECK(registry.Register(std::move(aa)));
        DesktopTheme::SettingEntry volume_entry{.id = "audio.volume", .label = QStringLiteral("Volume"),
                                                .minimum = 0, .maximum = 200, .step = 1, .page_step = 5};
        volume_entry.read = [this] { return volume; };
        volume_entry.write = [this](int value) { Write("audio.volume", volume, value); };
        volume_entry.per_game = [this] { return per_game; };
        CHECK(registry.Register(std::move(volume_entry)));
        DesktopTheme::SettingEntry vsync_entry{.id = "video.vsync", .label = QStringLiteral("VSync"),
                                               .options = {{0, QStringLiteral("Immediate")},
                                                           {1, QStringLiteral("Mailbox")},
                                                           {2, QStringLiteral("FIFO")}}};
        vsync_entry.read = [this] { return vsync; };
        vsync_entry.write = [this](int value) { Write("video.vsync", vsync, value); };
        vsync_entry.per_game = [this] { return per_game; };
        CHECK(registry.Register(std::move(vsync_entry)));
    }

    void Write(const char* id, int& slot, int value) {
        ++writes;
        written.emplace_back(id, value);
        slot = value;
        registry.NotifyChanged(id);
    }
};

struct ThemeFixture {
    Fixture base;
    SimulatedSettings simulated;
    DesktopTheme::CommandRegistry registry;
    QAction open_file{QStringLiteral("Open File")};
    QAction settings{QStringLiteral("Settings")};
    int open_file_runs = 0;
    int settings_runs = 0;
    int scans = 0;
    std::optional<bool> title_dark;
    int title_calls = 0;
    DesktopTheme::StyleApplier applier{[this](std::optional<bool> dark) {
        title_dark = dark;
        ++title_calls;
    }};
    std::unique_ptr<DesktopTheme::ThemeHost> host;
    QLabel before{QStringLiteral("before")};
    QLabel after{QStringLiteral("after")};

    ThemeFixture() {
        // Neighbours of the list in the window layout: the composition must keep its place between them.
        base.hbox->insertWidget(0, &before);
        base.hbox->addWidget(&after);
        QObject::connect(&open_file, &QAction::triggered, [this] { ++open_file_runs; });
        QObject::connect(&settings, &QAction::triggered, [this] { ++settings_runs; });
        CHECK(registry.Bind("open-file", &open_file));
        CHECK(registry.Bind("settings", &settings));
        CHECK(registry.Bind("play", base.list->PlayAction()));
        CHECK(registry.Bind("properties", base.list->PropertiesAction()));
        CHECK(registry.Bind("add-directory", base.list->AddDirectoryAction()));
        QObject::connect(base.source, &GameListModel::PopulatingStarted, base.list.get(),
                         [this] { ++scans; });
        host = std::make_unique<DesktopTheme::ThemeHost>(*base.list, *base.hbox, registry, &applier,
                                                         &simulated.registry);
        std::vector<DesktopTheme::Manifest> packages;
        packages.push_back(ParseOrDie(Json::parse(ShippedClassic())));
        for (const char* json : {kTop, kLateral, kNoSearch}) {
            packages.push_back(ParseOrDie(Json::parse(json)));
        }
        host->SetPackages(std::move(packages));
    }

    bool Apply(const char* id, const char* variant = "") {
        DesktopTheme::ThemeChoice choice{id, "", id, variant};
        const auto problem = host->Apply(choice, QSize(900, 900), QSize(900, 900));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents();
        if (!problem) {
            const int at = base.hbox->indexOf(host->HostWidget());
            CHECK(at == 1 && base.hbox->indexOf(&before) == 0 && base.hbox->indexOf(&after) == 2);
        }
        return !problem;
    }

    // Every widget that is alive under the window or as a top-level.
    std::pair<int, int> WidgetCounts() {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return {base.window.findChildren<QWidget*>().size(), QApplication::topLevelWidgets().size()};
    }

    QList<QToolButton*> Buttons() {
        // The game list owns buttons of its own (the filter bar's close button); only the theme's count.
        QList<QToolButton*> result;
        for (auto* button : host->HostWidget()->findChildren<QToolButton*>()) {
            if (!base.list->isAncestorOf(button)) {
                result.push_back(button);
            }
        }
        return result;
    }
};

// 3a item 4: the design demonstration (section 1) driven by JSON.
void ExerciseThemeSwap() {
    ThemeFixture f;
    auto* list = f.base.list.get();
    CHECK(f.Apply("classic"));
    // Classic reproduces the current window: the list sits directly in a host slot.
    CHECK(list->parentWidget() == f.host->HostWidget() && f.Buttons().isEmpty());

    QPointer<QWidget> search = list->SearchPart();
    QPointer<QLineEdit> edit = list->findChild<QLineEdit*>();
    edit->setText(QStringLiteral("sam"));
    const auto selected_id = [&] {
        auto* grid = list->findChild<GameGrid*>();
        return grid->currentIndex().data(GameListItemPath::ProgramIdRole).toULongLong();
    };
    const int scans_before = f.scans;
    const auto y_of = [&](QWidget* w) { return w->mapTo(&f.base.window, QPoint(0, 0)).y(); };

    // Buttons on top, search above the grid.
    CHECK(f.Apply("top"));
    CHECK(f.Buttons().size() == 3 && selected_id() == kProgram);
    CHECK(list->SearchPart() == search && edit->text() == QStringLiteral("sam"));
    CHECK(y_of(search) < y_of(list->CollectionPart()));
    CHECK(list->parentWidget() == f.host->HostWidget()->findChild<QWidget*>(QStringLiteral("libraryHost")));

    // Same commands in a left column menu, search below the carousel.
    CHECK(f.Apply("lateral"));
    CHECK(f.Buttons().size() == 1 && f.Buttons()[0]->menu());
    CHECK(y_of(search) > y_of(list->CollectionPart()));
    CHECK(list->findChild<GameCarousel*>()->isVisible() && !list->findChild<GameGrid*>()->isVisible());
    CHECK(list->findChild<GameCarousel*>()->currentIndex().data(GameListItemPath::ProgramIdRole)
              .toULongLong() == kProgram);
    CHECK(edit->text() == QStringLiteral("sam"));
    // The left column sits left of the list.
    CHECK(f.Buttons()[0]->mapTo(&f.base.window, QPoint(0, 0)).x() < list->mapTo(&f.base.window, QPoint(0, 0)).x());

    // A layout without a search node hides the field; it survives, with its text, into the next layout.
    CHECK(f.Apply("nosearch"));
    CHECK(search && edit); // a dangling field would be a crash, so assert it is alive first
    CHECK(!search->isVisible() && edit->text() == QStringLiteral("sam"));
    CHECK(f.Apply("lateral"));
    CHECK(search && edit && search->isVisible() && edit->text() == QStringLiteral("sam"));

    // One run per trigger, whatever the control: button, menu item, and the action itself.
    f.Buttons()[0]->menu()->actions()[0]->trigger();
    CHECK(f.open_file_runs == 1);
    f.settings.trigger();
    CHECK(f.settings_runs == 1);
    CHECK(f.Apply("top"));
    QTest::mouseClick(f.Buttons()[0], Qt::LeftButton);
    CHECK(f.open_file_runs == 2);
    QTest::mouseClick(f.Buttons()[2], Qt::LeftButton);
    CHECK(f.settings_runs == 2);

    // Switching themes never rescans, and the same selection boots the same entry once per key.
    CHECK(f.scans == scans_before);
    auto* grid = list->findChild<GameGrid*>();
    f.base.boots.clear();
    QTest::keyClick(grid, Qt::Key_Return);
    CHECK(f.base.boots.size() == 1 && f.base.boots[0].second == kProgram);

    // Repeated swaps leave no widget behind and no connection doubled.
    CHECK(f.Apply("lateral"));
    const auto counts = f.WidgetCounts();
    for (int i = 0; i < 2; ++i) {
        CHECK(f.Apply("top"));
        CHECK(f.Apply("lateral"));
    }
    CHECK(f.WidgetCounts() == counts);
    f.base.boots.clear();
    list->PlayAction()->trigger();
    CHECK(f.base.boots.size() == 1);
    f.Buttons()[0]->menu()->actions()[0]->trigger();
    CHECK(f.open_file_runs == 3);
}

// An invalid package keeps the window as it was and names the JSON path.
void ExerciseThemeFailure() {
    ThemeFixture f;
    CHECK(f.Apply("top"));
    const auto before = f.WidgetCounts();
    auto* host_widget = f.host->HostWidget();
    const auto apply = [&](const DesktopTheme::ThemeChoice& choice) {
        auto problem = f.host->Apply(choice, QSize(900, 900), QSize(900, 900));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return problem;
    };
    const auto unchanged = [&] {
        CHECK(f.WidgetCounts() == before && f.host->HostWidget() == host_widget);
        CHECK(f.host->Current().ui_id == "top" && f.Buttons().size() == 3);
        CHECK(f.base.list->parentWidget() ==
              host_widget->findChild<QWidget*>(QStringLiteral("libraryHost")));
    };

    auto problem = apply({"missing", "", "missing", ""});
    CHECK(problem && problem->package == "missing" && problem->json_path == "$");
    unchanged();
    problem = apply({"top", "", "top", "nope"});
    CHECK(problem && problem->json_path == "$.library.variants.nope");
    unchanged();
    problem = apply({"top", "nope", "top", ""});
    CHECK(problem && problem->json_path == "$.ui.variants.nope");
    unchanged();

    // A library layer that fails after the UI layer built: both trees are discarded.
    auto broken = ParseOrDie(Json::parse(kTop));
    broken.id = "broken";
    broken.library->layout->base.children[1].kind = DesktopTheme::Kind::Search;
    broken.library->layout->base.children[0].kind = DesktopTheme::Kind::Collection;
    broken.library->layout->base.children.push_back(broken.library->layout->base.children[0]);
    auto packages = std::vector<DesktopTheme::Manifest>{ParseOrDie(Json::parse(kTop)), std::move(broken)};
    f.host->SetPackages(std::move(packages));
    problem = apply({"top", "", "broken", ""});
    CHECK(problem && problem->package == "broken" && problem->json_path == "$.library.layout.children[2]");
    unchanged();
}

// 3a item 6: images read with the decoder fixed by the extension, and icons only from the resource map.
void WriteImage(const QString& path, QColor color, const char* format) {
    QImage image(8, 8, QImage::Format_ARGB32);
    image.fill(color);
    CHECK(image.save(path, format));
}

QString PixelName(const QIcon& icon) {
    return icon.pixmap(QSize(8, 8)).toImage().pixelColor(0, 0).name();
}

void ExerciseThemeImages() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    const auto path = [&](const char* name) { return dir.filePath(QLatin1String(name)); };
    const auto std_path = [&](const char* name) { return std::filesystem::path(path(name).toStdString()); };
    WriteImage(path("red.png"), Qt::red, "PNG");
    WriteImage(path("blue.png"), Qt::blue, "PNG");
    WriteImage(path("jpeg-in.png"), Qt::green, "JPEG"); // JPEG bytes under a .png name
    WriteImage(path("real.jpg"), Qt::green, "JPEG");

    std::string error;
    CHECK(!DesktopTheme::ReadPackageImage(std_path("red.png"), error).isNull() && error.empty());
    CHECK(!DesktopTheme::ReadPackageImage(std_path("real.jpg"), error).isNull());
    // The extension fixes the decoder: other content under the name is refused, not re-detected.
    CHECK(DesktopTheme::ReadPackageImage(std_path("jpeg-in.png"), error).isNull() && !error.empty());
    error.clear();
    CHECK(DesktopTheme::ReadPackageImage(std_path("missing.png"), error).isNull() && !error.empty());
    error.clear();
    WriteImage(path("x.bmp"), Qt::red, "BMP");
    CHECK(DesktopTheme::ReadPackageImage(std_path("x.bmp"), error).isNull() && !error.empty());

    ThemeFixture f;
    const auto theme = [&] {
        return ParseOrDie({{"formatVersion", 1}, {"id", "iconic"}, {"name", "Iconic"},
            {"ui", {{"style", {{"icons", {{"play", "icons/play.png"}, {"properties", "icons/props.png"}}}}},
                    {"layout", {{"type", "column"}, {"children", Json::array({
                        {{"id", "bar"}, {"type", "actions"}, {"items", Json::array({"play", "properties", "open-file"})},
                         {"presentation", "iconButtons"}},
                        {{"type", "libraryHost"}}})}}}}}});
    };
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic())), theme()};
    // `play` maps to blue.png although its relative path names another file; `properties` has no entry
    // in the map, so it is not loaded even if a file with that name existed.
    std::map<std::string, DesktopTheme::ResourceMap> resources;
    resources["iconic"]["$.ui.style.icons.play"] = std_path("blue.png");
    f.host->SetPackages(packages, resources);
    DesktopTheme::ThemeChoice choice{"iconic", "", "classic", ""};
    CHECK(!f.host->Apply(choice, QSize(900, 900), QSize(900, 900)));
    auto buttons = f.Buttons();
    CHECK(buttons.size() == 3);
    CHECK(PixelName(buttons[0]->icon()) == QStringLiteral("#0000ff"));
    CHECK(buttons[0]->toolButtonStyle() == Qt::ToolButtonIconOnly);
    CHECK(buttons[1]->icon().isNull() && buttons[1]->toolButtonStyle() == Qt::ToolButtonTextOnly);
    CHECK(buttons[2]->icon().isNull());

    // 3a-D3: the theme's icon survives the action emitting changed() (a retranslation, a new state).
    auto* play = f.registry.Resolve("play");
    play->setText(QStringLiteral("Renamed"));
    CHECK(PixelName(buttons[0]->icon()) == QStringLiteral("#0000ff"));
    play->setEnabled(false);
    play->setEnabled(true);
    play->setToolTip(QStringLiteral("Other tip"));
    emit play->changed();
    CHECK(PixelName(buttons[0]->icon()) == QStringLiteral("#0000ff"));
    // The button follows the action's other data meanwhile.
    CHECK(buttons[0]->text() == QStringLiteral("Renamed"));
    // The theme's icon wins over an icon the action gets later, on this button only.
    QImage own(8, 8, QImage::Format_ARGB32);
    own.fill(Qt::green);
    play->setIcon(QIcon(QPixmap::fromImage(own)));
    CHECK(PixelName(buttons[0]->icon()) == QStringLiteral("#0000ff"));
    play->setIcon(QIcon());

    // A mapped file that fails to decode is left out with a log line, and the button keeps its text.
    resources["iconic"]["$.ui.style.icons.properties"] = std_path("jpeg-in.png");
    f.host->SetPackages(packages, resources);
    logged_warnings_cleared();
    CHECK(!f.host->Apply({"iconic", "", "classic", ""}, QSize(900, 900), QSize(900, 900)));
    buttons = f.Buttons();
    CHECK(buttons[1]->icon().isNull() && WarnedAbout("icon $.ui.style.icons.properties could not be read"));
    CHECK(WarnedAbout("icon $.ui.style.icons.properties could not be read"));
    // No resource map at all for the package: nothing is loaded, and it says so.
    f.host->SetPackages(packages, {});
    logged_warnings_cleared();
    CHECK(!f.host->Apply({"iconic", "", "classic", ""}, QSize(900, 900), QSize(900, 900)));
    CHECK(f.Buttons()[0]->icon().isNull() && WarnedAbout("has no validated file"));
}

// 3a-D2: a swap keeps the visibility the library surface had, so a reload while the game owns the window
// (or the placeholder is shown) does not bring the library back.
void ExerciseThemeVisibility() {
    ThemeFixture f;
    f.base.list->hide(); // as OnGameListShowList(false) does before any theme is applied
    CHECK(f.Apply("top"));
    CHECK(f.host->HostWidget()->isHidden());
    f.host->HostWidget()->show();
    CHECK(f.base.list->isVisible()); // the list itself was not left explicitly hidden

    f.host->HostWidget()->hide();
    CHECK(f.Apply("lateral"));
    CHECK(f.host->HostWidget()->isHidden());
    CHECK(f.Apply("top"));
    CHECK(f.host->HostWidget()->isHidden() && !f.base.list->isVisible());

    f.host->HostWidget()->show();
    CHECK(f.Apply("lateral"));
    CHECK(f.host->HostWidget()->isVisible() && f.base.list->isVisible());
}

Json StyledPackage(const char* id, const Json& ui_style, const Json& library_style) {
    Json ui = {{"layout", {{"type", "libraryHost"}}}};
    Json library = {{"layout", {{"type", "column"}, {"children", Json::array({
        {{"id", "games"}, {"type", "collection"}, {"view", "grid"}, {"grow", 1}},
        {{"type", "search"}}})}}}};
    if (!ui_style.is_null()) {
        ui["style"] = ui_style;
    }
    if (!library_style.is_null()) {
        library["style"] = library_style;
    }
    return {{"formatVersion", 1}, {"id", id}, {"name", id}, {"ui", ui}, {"library", library}};
}

// What UpdateUITheme leaves behind when it writes the application's QSS file: the new sheet is set
// and the applier takes it as the base.
template <class Fixture>
void SetBase(Fixture& f, const QString& sheet) {
    qApp->setStyleSheet(sheet);
    f.applier.Rebase();
}

// 3b item 1: resolved style applied once to the palette and a generated QSS, locally for the library,
// luminance picking light or dark, and nothing of the previous theme left behind.
void ExerciseThemeStyle() {
    ThemeFixture f;
    // The application's own sheet is on, as UpdateUITheme leaves it before the first theme (3.14-B1).
    // Include item-view rules so the child view check proves the library sheet overrides them (3.14-D2).
    const QString app_sheet = QStringLiteral(
        "/*base*/ QTextEdit { background-color: #303030; }"
        " QTreeView, QListView { background-color: #112233; }");
    SetBase(f, app_sheet);
    const QPalette original = QApplication::palette();
    const QFont original_font = QApplication::font();
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("x-night-7",
        {{"surface", "#101820"}, {"text", "#E0E0E0"}, {"accent", "#3080FF"}},
        {{"surface", "#202020"}, {"text", "#FFFFFF"}, {"accent", "#FF8000"}})));
    packages.push_back(ParseOrDie(StyledPackage("paper-3",
        {{"surface", "#F4F0E8"}, {"text", "#202020"}, {"accent", "#C04000"}, {"radius", 0},
         {"density", "large"}, {"font", "Test Family"}},
        nullptr)));
    packages.push_back(ParseOrDie(StyledPackage("lib-only", nullptr, {{"surface", "#334455"}, {"text", "#EEEEEE"}})));
    f.host->SetPackages(packages);
    const auto apply = [&](const char* id) { CHECK(f.Apply(id)); };
    const auto window_color = [&] { return QApplication::palette().color(QPalette::Window).name(); };
    const auto library_root = [&] { return f.base.list->CollectionPart()->parentWidget()->parentWidget(); }; // slot, then composition root

    apply("x-night-7");
    CHECK(window_color() == QStringLiteral("#101820"));
    CHECK(QApplication::palette().color(QPalette::Highlight).name() == QStringLiteral("#3080ff"));
    CHECK(qApp->styleSheet().startsWith(QStringLiteral("/*base*/")) &&
          qApp->styleSheet().contains(QStringLiteral("border-radius: 6px")));
    CHECK(f.title_dark.has_value() && *f.title_dark);
    // The library root carries its own look; the app palette stays the UI layer's.
    auto* root = library_root();
    CHECK(root->palette().color(QPalette::Window).name() == QStringLiteral("#202020"));
    CHECK(root->styleSheet().contains(QStringLiteral("rgba(32, 32, 32, 255)")));
    CHECK(f.before.palette().color(QPalette::Window).name() == QStringLiteral("#101820"));
    auto* child_view = f.base.list->CollectionPart()->findChild<QAbstractItemView*>();
    CHECK(child_view && child_view->viewport());
    QApplication::processEvents();
    CHECK(child_view->viewport()->grab().toImage().pixelColor(4, 4).name() == QStringLiteral("#202020"));

    apply("paper-3");
    CHECK(window_color() == QStringLiteral("#f4f0e8"));
    CHECK(f.title_dark.has_value() && !*f.title_dark);
    CHECK(qApp->styleSheet().contains(QStringLiteral("border-radius: 0px")) &&
          !qApp->styleSheet().contains(QStringLiteral("border-radius: 6px")) &&
          !qApp->styleSheet().contains(QStringLiteral("rgba(16, 24, 32")));
    CHECK(qApp->styleSheet().contains(QStringLiteral("padding: 8px")));
    CHECK(QApplication::font().family() == QStringLiteral("Test Family"));
    // No library style: the library root keeps nothing of the previous theme.
    root = library_root();
    CHECK(root->styleSheet().isEmpty() && root->palette().color(QPalette::Window) == QApplication::palette().color(QPalette::Window));

    // A layer that declares nothing restores exactly what the application had.
    apply("classic");
    CHECK(QApplication::palette() == original && qApp->styleSheet() == app_sheet);
    CHECK(QApplication::font() == original_font && !f.title_dark.has_value());
    CHECK(library_root()->styleSheet().isEmpty());

    // Back and forth twice: still no residue.
    for (int i = 0; i < 2; ++i) {
        apply("x-night-7");
        apply("paper-3");
    }
    apply("classic");
    CHECK(QApplication::palette() == original && qApp->styleSheet() == app_sheet &&
          QApplication::font() == original_font);

    // A library-only style is local: the application palette is untouched.
    DesktopTheme::ThemeChoice mixed{"classic", "", "lib-only", ""};
    CHECK(!f.host->Apply(mixed, QSize(900, 900), QSize(900, 900)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(QApplication::palette() == original);
    CHECK(library_root()->palette().color(QPalette::Window).name() == QStringLiteral("#334455"));
    apply("classic");

    // A local font file, only through the resource map: registered, and removed when the layer goes.
    for (const char* candidate : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                  "/usr/share/fonts/truetype/crosextra/Caladea-Regular.ttf",
                                  "/usr/share/fonts/truetype/freefont/FreeSans.ttf"}) {
        if (!QFile::exists(QLatin1String(candidate))) {
            continue;
        }
        std::map<std::string, DesktopTheme::ResourceMap> resources;
        resources["paper-3"]["$.ui.style.font"] = std::filesystem::path(candidate);
        f.host->SetPackages(packages, resources);
        apply("paper-3");
        const int id = QFontDatabase::addApplicationFont(QLatin1String(candidate));
        const auto family = QFontDatabase::applicationFontFamilies(id).value(0);
        CHECK(!family.isEmpty() && QApplication::font().family() == family);
        apply("classic");
        CHECK(QApplication::font() == original_font);
        break;
    }
}

// 3b item 2: the widget style, text antialiasing and the bevel tones, with the palette set after the
// style and everything restored on the way back.
void ExerciseThemeWidgetStyle() {
    ThemeFixture f;
    const QString original_style = f.applier.CurrentWidgetStyle();
    const QPalette original = QApplication::palette();
    const QFont original_font = QApplication::font();
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("chicago-like",
        {{"widgetStyle", "windows"}, {"fontAntialias", false}, {"surface", "#C0C0C0"},
         {"text", "#000000"}, {"accent", "#000080"}, {"radius", 0}},
        nullptr)));
    packages.push_back(ParseOrDie(StyledPackage("fusion-dark",
        {{"widgetStyle", "fusion"}, {"surface", "#202020"}, {"text", "#F0F0F0"}}, nullptr)));
    f.host->SetPackages(packages);

    CHECK(f.applier.HasWidgetStyle(DesktopTheme::WidgetStyle::Native));
    CHECK(f.applier.HasWidgetStyle(DesktopTheme::WidgetStyle::Windows));

    int windows_extent = 0;
    const int original_extent = QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    for (int round = 0; round < 2; ++round) {
        CHECK(f.Apply("chicago-like"));
        CHECK(f.applier.CurrentWidgetStyle() == QStringLiteral("windows"));
        // The application style is a stylesheet proxy; its metrics still come from the Windows base.
        windows_extent = QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent);
        // Straight back to Classic (no other style in between) restores the platform style's metrics.
        if (round == 0) {
            CHECK(f.Apply("classic"));
            CHECK(QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent) == original_extent);
            CHECK(f.Apply("chicago-like"));
        }
        QMenu menu;
        QTreeView tree;
        CHECK(menu.style() == QApplication::style() && tree.style() == QApplication::style());
        // The palette is the package's even though the style swap recomposed it.
        const auto palette = QApplication::palette();
        CHECK(palette.color(QPalette::Window).name() == QStringLiteral("#c0c0c0") &&
              palette.color(QPalette::Highlight).name() == QStringLiteral("#000080"));
        // Bevel tones derive from the surface: light above it, dark and shadow below it.
        CHECK(palette.color(QPalette::Light).lightness() > palette.color(QPalette::Window).lightness() &&
              palette.color(QPalette::Midlight).lightness() > palette.color(QPalette::Window).lightness() &&
              palette.color(QPalette::Dark).lightness() < palette.color(QPalette::Window).lightness() &&
              palette.color(QPalette::Shadow).lightness() < palette.color(QPalette::Dark).lightness());
        CHECK(QApplication::font().styleStrategy() == QFont::NoAntialias);

        CHECK(f.Apply("fusion-dark"));
        CHECK(f.applier.CurrentWidgetStyle() == QStringLiteral("fusion"));
        CHECK(QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent) != windows_extent);
        CHECK(QApplication::font().styleStrategy() == original_font.styleStrategy());
        CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#202020"));

        // Back to Classic: the platform style, palette, font and QSS are the original ones.
        CHECK(f.Apply("classic"));
        CHECK(f.applier.CurrentWidgetStyle() == original_style);
        CHECK(QApplication::palette() == original && QApplication::font() == original_font);
    }

    // A style the Qt build lacks is a package error with its JSON path; the window stays as it was.
    CHECK(f.Apply("fusion-dark"));
    const QString style_before = f.applier.CurrentWidgetStyle();
    const QString sheet_before = qApp->styleSheet();
    DesktopTheme::StyleApplier limited{{}, [] { return QStringList{QStringLiteral("Fusion")}; }};
    CHECK(limited.HasWidgetStyle(DesktopTheme::WidgetStyle::Fusion) &&
          !limited.HasWidgetStyle(DesktopTheme::WidgetStyle::Windows) &&
          limited.HasWidgetStyle(DesktopTheme::WidgetStyle::Native));
    {
        ThemeFixture g; // a host whose build has only Fusion
        DesktopTheme::StyleApplier fusion_only{{}, [] { return QStringList{QStringLiteral("Fusion")}; }};
        DesktopTheme::ThemeHost host(*g.base.list, *g.base.hbox, g.registry, &fusion_only);
        host.SetPackages(packages);
        const auto g_before = g.WidgetCounts();
        const auto problem = host.Apply({"chicago-like", "", "classic", ""}, QSize(900, 900), QSize(900, 900));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(problem && problem->package == "chicago-like" && problem->json_path == "$.ui.style.widgetStyle");
        CHECK(host.Current() == DesktopTheme::ThemeChoice{} && g.WidgetCounts() == g_before);
    }
    CHECK(f.applier.CurrentWidgetStyle() == style_before && qApp->styleSheet() == sheet_before);
    CHECK(f.Apply("classic"));
}

// 3b item 3: translucent colors, a background painted once per size, and nine-slice frames by QSS.
void ExerciseThemeGlass() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    QImage background(40, 20, QImage::Format_ARGB32);
    background.fill(Qt::blue);
    CHECK(background.save(dir.filePath(QStringLiteral("bg.png")), "PNG"));
    QImage frame(12, 12, QImage::Format_ARGB32);
    frame.fill(Qt::red);
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 4; ++x) {
            frame.setPixelColor(x, y, Qt::green); // the left cut: 4 logical pixels of green
        }
    }
    CHECK(frame.save(dir.filePath(QStringLiteral("frame.png")), "PNG"));

    ThemeFixture f;
    SetBase(f, QStringLiteral("/*base*/"));
    const QPalette original = QApplication::palette();
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("glass",
        {{"surface", "#10203080"}, {"text", "#FFFFFF"},
         {"background", {{"image", "package:bg.png"}, {"fit", "cover"}}},
         {"frame", {{"image", "package:frame.png"}, {"slice", Json::array({4, 4, 4, 4})}}}},
        nullptr)));
    std::map<std::string, DesktopTheme::ResourceMap> resources;
    resources["glass"]["$.ui.style.background.image"] = std::filesystem::path(dir.filePath(QStringLiteral("bg.png")).toStdString());
    resources["glass"]["$.ui.style.frame.image"] = std::filesystem::path(dir.filePath(QStringLiteral("frame.png")).toStdString());
    f.host->SetPackages(packages, resources);

    // Frame distances are logical pixels: at a 150% screen a 4 px cut covers 6 device pixels.
    const auto button_pixel = [](int logical_x) {
        QPushButton button(QStringLiteral("x"));
        button.resize(60, 30);
        const double dpr = button.devicePixelRatioF();
        const auto image = button.grab().toImage();
        CHECK(image.size() == QSize(qRound(60 * dpr), qRound(30 * dpr)));
        return image.pixelColor(qRound(logical_x * dpr), qRound(15 * dpr)).name();
    };
    const auto center_of_button = [&] { return button_pixel(10); };
    const auto before_frame = center_of_button();
    CHECK(before_frame != QStringLiteral("#ff0000"));

    CHECK(f.Apply("glass"));
    // The translucent surface keeps its alpha in the palette.
    CHECK(QApplication::palette().color(QPalette::Window).alpha() == 0x80);
    // The background: one layer over the whole window, scaled once per size, not once per paint.
    CHECK(f.applier.BackgroundLayerWidget() != nullptr);
    CHECK(f.applier.BackgroundLayerWidget()->geometry() == f.base.window.rect());
    CHECK(f.applier.BackgroundLayerWidget()->isVisible());
    const auto margin_pixel = [&] { return f.base.window.grab().toImage().pixelColor(2, 2); };
    CHECK(margin_pixel().blue() > 200 && margin_pixel().red() < 60);
    CHECK(f.applier.BackgroundRenders() == 1);
    margin_pixel();
    margin_pixel();
    CHECK(f.applier.BackgroundRenders() == 1);
    f.base.window.resize(700, 300);
    QApplication::processEvents();
    CHECK(f.applier.BackgroundLayerWidget()->geometry() == f.base.window.rect());
    margin_pixel();
    CHECK(f.applier.BackgroundRenders() == 2);
    margin_pixel();
    CHECK(f.applier.BackgroundRenders() == 2);
    // The frame reaches widgets by border-image: the stretched centre of the slice is red.
    CHECK(center_of_button() == QStringLiteral("#ff0000"));
    {
        // The left cut ends where the red centre starts: about 4 logical px in, whatever the scale.
        QPushButton button(QStringLiteral("x"));
        button.resize(60, 30);
        const double dpr = button.devicePixelRatioF();
        const auto image = button.grab().toImage();
        int first_red = -1;
        for (int x = 0; x < image.width() && first_red < 0; ++x) {
            if (image.pixelColor(x, qRound(15 * dpr)).name() == QStringLiteral("#ff0000")) {
                first_red = x;
            }
        }
        CHECK(first_red > 0 && first_red / dpr >= 3.5 && first_red / dpr <= 4.5);
    }
    // The scaled background is sized in device pixels.
    margin_pixel();
    CHECK(f.applier.BackgroundDeviceSize() ==
          QSize(qRound(f.base.window.width() * f.base.window.devicePixelRatioF()),
                qRound(f.base.window.height() * f.base.window.devicePixelRatioF())));

    // Gone with the layer: no background widget, no frame.
    CHECK(f.Apply("classic"));
    CHECK(f.applier.BackgroundLayerWidget() == nullptr);
    CHECK(center_of_button() != QStringLiteral("#ff0000"));
    CHECK(QApplication::palette() == original);
    f.base.window.resize(900, 400);
}

// 3b item 4: status bar indicators tagged with a public ID take the package's chip colors.
void ExerciseThemeStatusChips() {
    ThemeFixture f;
    SetBase(f, QStringLiteral("/*base*/"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("chips",
        {{"statusChips", {{"renderer", {{"border", "#00FF00"}, {"text", "#FF00FF"}}}}}}, nullptr)));
    f.host->SetPackages(packages);
    // The window's own indicator keeps its object name (the file QSS selects on it) and gets the tag.
    QPushButton renderer(QStringLiteral("VULKAN"));
    renderer.setObjectName(QStringLiteral("TogglableStatusBarButton"));
    renderer.setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("renderer"));
    QPushButton aa(QStringLiteral("NO AA"));
    aa.setObjectName(QStringLiteral("TogglableStatusBarButton"));
    aa.setProperty(DesktopTheme::StatusChipProperty, QStringLiteral("aa"));
    renderer.resize(80, 30);
    aa.resize(80, 30);
    const auto edge = [](QPushButton& b) { return b.grab().toImage().pixelColor(0, 15).name(); };

    CHECK(f.Apply("chips"));
    renderer.style()->unpolish(&renderer);
    renderer.style()->polish(&renderer);
    CHECK(edge(renderer) == QStringLiteral("#00ff00"));
    CHECK(edge(aa) != QStringLiteral("#00ff00")); // another ID is untouched
    CHECK(qApp->styleSheet().contains(QStringLiteral("QPushButton[statusChip=\"renderer\"]")) &&
          !qApp->styleSheet().contains(QStringLiteral("statusChip=\"aa\"")));
    CHECK(f.Apply("classic"));
    renderer.style()->unpolish(&renderer);
    renderer.style()->polish(&renderer);
    CHECK(edge(renderer) != QStringLiteral("#00ff00") && qApp->styleSheet() == QStringLiteral("/*base*/"));
}

// 3b item 5: breakpoints are resolved again when the width crosses a limit, once per crossing.
void ExerciseThemeBreakpoints() {
    {
        ThemeFixture f;
        const auto package = ParseOrDie(Json::parse(R"json({
          "formatVersion": 1, "id": "clamp-log", "name": "Clamp log",
          "ui": {"layout": {"type": "libraryHost"}},
          "library": {
            "layout": {"type": "collection", "id": "games", "view": "grid", "minSize": [120, 0]},
            "options": {
              "minimum": {"default": "off", "choices": {"off": {},
                "on": {"patches": [{"target": "games", "set": {"minSize": [200, 0]}}]}}},
              "maximum": {"default": "off", "choices": {"off": {},
                "on": {"patches": [{"target": "games", "set": {"maxSize": [150, 0]}}]}}}
            }
          }
        })json"));
        f.host->SetPackages({package});
        const DesktopTheme::ThemeChoice choice{
            .ui_id = package.id, .library_id = package.id,
            .library_options = {{"minimum", "on"}, {"maximum", "on"}}};
        logged_warnings_cleared();
        CHECK(!f.host->Apply(choice, QSize(800, 600), QSize(800, 600)));
        const char* warning = "$.library.layout.minSize[0] clamped 200 -> 150";
        CHECK(WarnedAbout(warning));
        logged_warnings_cleared();
        CHECK(!f.host->Apply(choice, QSize(600, 500), QSize(600, 500)));
        CHECK(!WarnedAbout(warning));
    }

    ThemeFixture f;
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie({{"formatVersion", 1}, {"id", "responsive"}, {"name", "Responsive"},
        {"ui", {{"layout", {{"type", "libraryHost"}}}}},
        {"library", {
            {"layout", {{"type", "column"}, {"id", "root"}, {"children", Json::array({
                {{"id", "games"}, {"type", "collection"}, {"view", "grid"}, {"grow", 1}},
                {{"id", "find"}, {"type", "search"}}})}}},
            {"breakpoints", Json::array({{{"maxWidth", 600}, {"patches", Json::array({
                {{"target", "root"}, {"set", {{"order", Json::array({"find", "games"})}}}}})}}})}}}}));
    f.host->SetPackages(packages);
    auto* list = f.base.list.get();
    auto* grid = list->findChild<GameGrid*>();
    const auto y_of = [&](QWidget* w) { return w->mapTo(&f.base.window, QPoint(0, 0)).y(); };
    const auto resize = [&](int width) {
        f.base.window.resize(width, 400);
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };

    CHECK(f.Apply("responsive"));
    const int built = f.host->AppliedCount();
    CHECK(y_of(list->SearchPart()) > y_of(list->CollectionPart())); // wide: search below the grid
    grid->setCurrentIndex(grid->model()->index(0, 0));
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    grid->setFocus();
    CHECK(grid->hasFocus());

    // Resizing inside the wide range never rebuilds.
    resize(850);
    resize(800);
    CHECK(f.host->AppliedCount() == built);

    // Crossing 600 rebuilds once, with the narrow layout; dragging further in the range does not.
    resize(500);
    CHECK(f.host->AppliedCount() == built + 1);
    CHECK(y_of(list->SearchPart()) < y_of(list->CollectionPart()));
    resize(480);
    resize(450);
    CHECK(f.host->AppliedCount() == built + 1);
    // Selection and focus survive the rebuild.
    CHECK(grid->currentIndex().isValid() &&
          grid->currentIndex().data(GameListItemPath::ProgramIdRole).toULongLong() == kProgram);
    CHECK(grid->hasFocus());

    // Back above the limit: one more rebuild, the wide layout again.
    resize(900);
    QTest::qWait(20);
    CHECK(f.host->AppliedCount() == built + 2);
    CHECK(grid->hasFocus());
    // Focus held by the search field (not the view) goes back to that field, not to the collection.
    auto* edit = list->findChild<QLineEdit*>();
    edit->setFocus();
    CHECK(edit->hasFocus());
    resize(500);
    QTest::qWait(20);
    CHECK(f.host->AppliedCount() == built + 3 && edit->hasFocus() && !grid->hasFocus());
    resize(900);
    QTest::qWait(20);
    CHECK(f.host->AppliedCount() == built + 4);
    grid->setFocus();
    CHECK(y_of(list->SearchPart()) > y_of(list->CollectionPart()));
    CHECK(grid->currentIndex().data(GameListItemPath::ProgramIdRole).toULongLong() == kProgram);

    // A swap does not steal the focus when the library did not hold it.
    f.base.window.setFocus();
    grid->clearFocus();
    CHECK(f.Apply("classic"));
    QTest::qWait(20); // let the deferred focus step run: it must find nothing to restore
    grid = list->findChild<GameGrid*>();
    CHECK(!QApplication::focusWidget() || !list->isAncestorOf(QApplication::focusWidget()));

    // A package without breakpoints is never rebuilt by a resize.
    const int classic_count = f.host->AppliedCount();
    resize(500);
    resize(900);
    CHECK(f.host->AppliedCount() == classic_count);
}

// 3b-D2: resources under a non-ASCII folder with non-ASCII names are read through UTF-8 paths.
void ExerciseThemeUnicodePaths() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QString folder = temp.path() + QStringLiteral("/Jo\u00e3o-\u00e7/molduras");
    CHECK(QDir().mkpath(folder));
    const QString frame_file = folder + QStringLiteral("/cant\u00f3.png");
    QImage red(12, 12, QImage::Format_ARGB32);
    red.fill(Qt::red);
    CHECK(red.save(frame_file, "PNG"));
    const auto path = DesktopTheme::PathFromUtf8(frame_file.toUtf8().toStdString());
    CHECK(DesktopTheme::QStringFromPath(path) == frame_file);

    std::string error;
    CHECK(!DesktopTheme::ReadPackageImage(path, error).isNull() && error.empty());

    ThemeFixture f;
    SetBase(f, QStringLiteral("/*base*/"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("framed",
        {{"frame", {{"image", "package:molduras/cant\u00f3.png"}, {"slice", Json::array({4, 4, 4, 4})}}}},
        nullptr)));
    std::map<std::string, DesktopTheme::ResourceMap> resources;
    resources["framed"]["$.ui.style.frame.image"] = path;
    f.host->SetPackages(packages, resources);
    CHECK(f.Apply("framed"));
    QPushButton button(QStringLiteral("x"));
    button.resize(60, 30);
    CHECK(button.grab().toImage().pixelColor(8, 8).name() == QStringLiteral("#ff0000"));
    CHECK(qApp->styleSheet().contains(QStringLiteral("Jo\u00e3o-\u00e7/molduras/cant\u00f3.png")));
    CHECK(f.Apply("classic"));

    // A font file under the same folder registers a family.
    for (const char* candidate : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                  "/usr/share/fonts/truetype/crosextra/Caladea-Regular.ttf",
                                  "/usr/share/fonts/truetype/freefont/FreeSans.ttf"}) {
        if (!QFile::exists(QLatin1String(candidate))) {
            continue;
        }
        const QString copy = folder + QStringLiteral("/f\u00f4rma.ttf");
        CHECK(QFile::copy(QLatin1String(candidate), copy));
        const int id = QFontDatabase::addApplicationFont(
            DesktopTheme::QStringFromPath(DesktopTheme::PathFromUtf8(copy.toUtf8().toStdString())));
        CHECK(id >= 0 && !QFontDatabase::applicationFontFamilies(id).isEmpty());
        QFontDatabase::removeApplicationFont(id);
        break;
    }
}

// 3b-D1: when the application's own look changes under an active package, the package goes on top of
// the new palette, and leaving the package restores the new one, not the one from startup.
void ExerciseThemeRebase() {
    ThemeFixture f;
    SetBase(f, QStringLiteral("/*old*/"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic()))};
    packages.push_back(ParseOrDie(StyledPackage("night",
        {{"surface", "#101820"}, {"text", "#E0E0E0"}, {"accent", "#3080FF"}}, nullptr)));
    f.host->SetPackages(packages);
    const QPalette startup = QApplication::palette();
    CHECK(f.Apply("night"));
    CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#101820"));

    // What UpdateUITheme does: restore, change the application's look, rebase.
    f.applier.Restore();
    // The palette is back; the sheet is the caller's to write, so Restore leaves the package's on (3.12-D3).
    CHECK(QApplication::palette() == startup && qApp->styleSheet() != QStringLiteral("/*old*/"));
    QPalette system = startup;
    system.setColor(QPalette::Window, QColor(QStringLiteral("#445566")));
    QApplication::setPalette(system);
    QFont bigger = QApplication::font();
    bigger.setPointSize(bigger.pointSize() + 3);
    QApplication::setFont(bigger);
    qApp->setStyleSheet(QStringLiteral("/*new*/"));
    f.applier.Rebase();
    // The package is on top of the new look...
    CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#101820"));
    CHECK(qApp->styleSheet().startsWith(QStringLiteral("/*new*/")));
    // ...and leaving it restores the new look.
    CHECK(f.Apply("classic"));
    CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#445566"));
    CHECK(QApplication::font().pointSize() == bigger.pointSize());
    CHECK(qApp->styleSheet() == QStringLiteral("/*new*/"));

    // 3.12-D1: without an active package Restore does nothing, so what the application set since stays,
    // and Rebase only records the new look.
    QPalette linked = startup;
    linked.setColor(QPalette::Link, QColor(1, 2, 3));
    QApplication::setPalette(linked);
    QApplication::setFont(bigger);
    qApp->setStyleSheet(QStringLiteral("/*kept*/"));
    f.applier.Restore();
    CHECK(QApplication::palette().color(QPalette::Link) == QColor(1, 2, 3));
    CHECK(QApplication::font().pointSize() == bigger.pointSize());
    CHECK(qApp->styleSheet() == QStringLiteral("/*kept*/"));
    f.applier.Rebase();
    CHECK(QApplication::palette().color(QPalette::Link) == QColor(1, 2, 3) &&
          qApp->styleSheet() == QStringLiteral("/*kept*/"));
    // A package chosen later restores that recorded look, not the startup one.
    CHECK(f.Apply("night"));
    CHECK(f.Apply("classic"));
    CHECK(QApplication::palette().color(QPalette::Link) == QColor(1, 2, 3) &&
          qApp->styleSheet() == QStringLiteral("/*kept*/"));
    QApplication::setPalette(startup);
    QApplication::setFont(QFont());
}

// A widget that records the keys it receives.
class KeyLog : public QPushButton {
public:
    using QPushButton::QPushButton;
    std::vector<int> keys;

protected:
    void keyPressEvent(QKeyEvent* event) override {
        keys.push_back(event->key());
        // Arrow keys are consumed here (a slider would use them); the base class would move the focus.
        if (event->key() >= Qt::Key_Left && event->key() <= Qt::Key_Down) {
            event->accept();
            return;
        }
        QPushButton::keyPressEvent(event);
    }
};

// 3c item 1: controller buttons reach the focused widget, repeat with the right timing, and stop.
void ExerciseControllerRouter() {
    using DesktopTheme::PadButton;
    ThemeFixture f;
    SetBase(f, QString());
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic())),
                                                 ParseOrDie(Json::parse(kLateral))};
    f.host->SetPackages(packages);
    CHECK(f.Apply("lateral"));
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));

    bool game = false;
    int searches = 0;
    int context_menus = 0;
    int filters = 0;
    int mains = 0;
    DesktopTheme::ControllerRouter::Env env;
    env.game_owns_input = [&] { return game; };
    env.fallback = [&] { return f.base.list->CurrentView(); };
    env.regions = [&] { return f.host->FocusRegions(); };
    env.open_search = [&] { ++searches; f.base.list->SearchPart()->setFocus(); };
    env.open_context_menu = [&] { ++context_menus; };
    env.open_filter_menu = [&] { ++filters; };
    env.open_main_menu = [&] { ++mains; };
    DesktopTheme::ControllerRouter router(&f.base.window, env);
    auto* grid = f.base.list->findChild<QAbstractItemView*>();
    (void)grid;

    // The focused widget gets the key, not the collection's view.
    KeyLog probe(QStringLiteral("probe"));
    probe.setParent(&f.base.window);
    probe.show();
    probe.setFocus();
    CHECK(probe.hasFocus() && router.Target() == &probe);
    router.Press(PadButton::Down, true);
    router.Press(PadButton::Down, false);
    CHECK(probe.keys.size() == 1 && probe.keys[0] == Qt::Key_Down);

    // With a modal dialog open the buttons go to the dialog and not to the library underneath.
    {
        QDialog dialog(&f.base.window);
        auto* inside = new KeyLog(QStringLiteral("inside"), &dialog);
        dialog.setModal(true);
        dialog.show();
        inside->setFocus();
        CHECK(QTest::qWaitForWindowActive(&dialog));
        CHECK(QApplication::activeModalWidget() == &dialog);
        CHECK(router.Target() == inside);
        const auto library_keys = probe.keys.size();
        router.Press(PadButton::Right, true);
        router.Press(PadButton::Right, false);
        CHECK(inside->keys.size() == 1 && inside->keys[0] == Qt::Key_Right && probe.keys.size() == library_keys);
        // A dialog that waits for a button to map owns the controller: nothing is routed.
        dialog.setProperty("capturesController", true);
        router.Press(PadButton::Left, true);
        router.Press(PadButton::Left, false);
        CHECK(inside->keys.size() == 1);
        dialog.setProperty("capturesController", false);
        // 3c-B1: the input page marks itself, a child of the modal dialog, not the dialog.
        auto* page = new QWidget(&dialog);
        auto* mapping = new KeyLog(QStringLiteral("mapping"), page);
        page->setProperty("capturesController", true);
        mapping->show();
        mapping->setFocus();
        CHECK(router.Target() == mapping);
        router.Press(PadButton::Right, true);
        router.Press(PadButton::Right, false);
        CHECK(mapping->keys.empty() && !router.Repeating());
        page->setProperty("capturesController", false);
        router.Press(PadButton::Right, true);
        router.Press(PadButton::Right, false);
        CHECK(mapping->keys.size() == 1);
    }
    probe.keys.clear();
    QTest::qWait(100); // let the dialog's deactivation settle before the window is activated again
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    probe.setFocus();
    QTest::qWait(50);

    // Repeat: one step at once, then the first delay, then the short interval; stops on release.
    router.Press(PadButton::Up, true);
    CHECK(probe.keys.size() == 1 && router.Repeating());
    // The design's values, written out so the constants cannot change unnoticed: 350 ms, then 90 ms.
    QTest::qWait(230);
    CHECK(probe.keys.size() == 1); // still inside the first delay (350 ms)
    QTest::qWait(200);
    CHECK(probe.keys.size() >= 2); // the repeat has begun
    const auto first_run = probe.keys.size();
    QTest::qWait(300);
    CHECK(probe.keys.size() >= first_run + 2 && probe.keys.size() <= first_run + 5); // about every 90 ms
    router.Press(PadButton::Up, false);
    CHECK(!router.Repeating());
    const auto stopped = probe.keys.size();
    QTest::qWait(300);
    CHECK(probe.keys.size() == stopped);

    // The game taking the input ends a repeat and blocks new presses.
    router.Press(PadButton::Down, true);
    game = true;
    QTest::qWait(400);
    CHECK(!router.Repeating());
    const auto at_game = probe.keys.size();
    router.Press(PadButton::Down, true);
    router.Press(PadButton::A, true);
    CHECK(probe.keys.size() == at_game);
    router.Press(PadButton::Down, false);
    game = false;

    // The focus leaving the window ends a repeat; moving inside it (arrow keys do that) does not.
    probe.setFocus();
    router.Press(PadButton::Left, true);
    CHECK(router.Repeating());
    QWidget elsewhere;
    elsewhere.show();
    elsewhere.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&elsewhere));
    elsewhere.setFocus();
    QCoreApplication::processEvents();
    CHECK(!router.Repeating());
    router.Press(PadButton::Left, false);
    elsewhere.hide();
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));

    // A confirms (a button is clicked), B gives the focus back to where A was pressed.
    int clicks = 0;
    QObject::connect(&probe, &QPushButton::clicked, [&] { ++clicks; });
    probe.setFocus();
    router.Press(PadButton::A, true);
    CHECK(clicks == 1);
    KeyLog other(QStringLiteral("other"), &f.base.window);
    other.show();
    other.setFocus();
    router.Press(PadButton::B, true);
    QTest::qWait(30);
    CHECK(probe.hasFocus());

    // X, Y, minus and plus call their hooks, but not while a menu is open.
    router.Press(PadButton::X, true);
    router.Press(PadButton::Y, true);
    router.Press(PadButton::Minus, true);
    router.Press(PadButton::Plus, true);
    CHECK(searches == 1 && context_menus == 1 && filters == 1 && mains == 1);
    QMenu menu;
    menu.addAction(QStringLiteral("item"));
    menu.popup(QPoint(50, 50));
    CHECK(QTest::qWaitForWindowExposed(&menu));
    CHECK(QApplication::activePopupWidget() == &menu && router.Target() == &menu);
    router.Press(PadButton::X, true);
    router.Press(PadButton::Plus, true);
    CHECK(searches == 1 && mains == 1);
    menu.close();

    // L and R walk the regions in layout order and wrap around.
    const auto regions = f.host->FocusRegions();
    CHECK(regions.size() >= 3); // the actions menu button, the collection's view, the search field
    CHECK(regions.front() == f.Buttons().front());
    regions.front()->setFocus();
    router.Press(PadButton::R, true);
    CHECK(regions[1]->hasFocus() || regions[1]->isAncestorOf(QApplication::focusWidget()));
    router.Press(PadButton::R, true);
    CHECK(regions[2]->hasFocus() || regions[2]->isAncestorOf(QApplication::focusWidget()));
    router.Press(PadButton::L, true);
    CHECK(regions[1]->hasFocus() || regions[1]->isAncestorOf(QApplication::focusWidget()));
    regions.front()->setFocus();
    router.Press(PadButton::L, true);
    CHECK(regions.back()->hasFocus() || regions.back()->isAncestorOf(QApplication::focusWidget()));
    router.Press(PadButton::R, true);
    CHECK(regions.front()->hasFocus());
}

// 3c item 2: a preview is the atomic swap in memory; Cancel restores choice, view state and style;
// Commit announces the choice once for both layers and a preview alone saves nothing.
void ExerciseThemePreview() {
    ThemeFixture f;
    SetBase(f, QStringLiteral("/*base*/"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic())),
                                                 ParseOrDie(Json::parse(kTop)),
                                                 ParseOrDie(Json::parse(kLateral))};
    packages.push_back(ParseOrDie(StyledPackage("night",
        {{"surface", "#101820"}, {"text", "#E0E0E0"}, {"accent", "#3080FF"}}, nullptr)));
    f.host->SetPackages(packages);
    std::vector<DesktopTheme::ThemeChoice> committed;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::Committed,
                     [&](const DesktopTheme::ThemeChoice& choice) { committed.push_back(choice); });
    auto* list = f.base.list.get();
    const QPalette original = QApplication::palette();

    CHECK(f.Apply("classic"));
    const DesktopTheme::ThemeChoice before = f.host->Current();
    auto* grid = list->findChild<GameGrid*>();
    auto* edit = list->findChild<QLineEdit*>();
    edit->setText(QStringLiteral("sam"));
    QApplication::processEvents();
    // Grid view, so the selection is a game of the flat projection.
    CHECK(f.Apply("top"));
    grid = list->findChild<GameGrid*>();
    grid->setCurrentIndex(grid->model()->index(0, 0));
    const DesktopTheme::ThemeChoice start = f.host->Current();

    // Two previews in a row: Cancel goes back to the choice before the first one.
    CHECK(!f.host->Preview({"lateral", "", "lateral", ""}, QSize(900, 900), QSize(900, 900)));
    CHECK(f.host->IsPreviewing() && f.host->Current().ui_id == "lateral");
    CHECK(!f.host->Preview({"night", "", "night", ""}, QSize(900, 900), QSize(900, 900)));
    CHECK(f.host->Current().ui_id == "night");
    CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#101820"));
    // While previewing the user changes the view; Cancel puts the saved one back.
    edit->setText(QStringLiteral("zzz"));
    QApplication::processEvents();
    CHECK(committed.empty()); // nothing was announced, so nothing was saved

    f.host->Cancel();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!f.host->IsPreviewing());
    CHECK(f.host->Current() == start);
    CHECK(QApplication::palette() == original && qApp->styleSheet() == QStringLiteral("/*base*/"));
    edit = list->findChild<QLineEdit*>();
    CHECK(edit->text() == QStringLiteral("sam"));
    grid = list->findChild<GameGrid*>();
    CHECK(grid->currentIndex().isValid() &&
          grid->currentIndex().data(GameListItemPath::ProgramIdRole).toULongLong() == kProgram);
    CHECK(committed.empty());
    f.host->Cancel(); // no preview: nothing happens
    CHECK(f.host->Current() == start);

    // A preview that fails does not start one and changes nothing.
    const auto counts = f.WidgetCounts();
    const auto problem = f.host->Preview({"missing", "", "missing", ""}, QSize(900, 900), QSize(900, 900));
    CHECK(problem && !f.host->IsPreviewing() && f.host->Current() == start);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(f.WidgetCounts() == counts);

    // Commit keeps the previewed choice and announces both layers together, once.
    CHECK(!f.host->Preview({"lateral", "", "lateral", ""}, QSize(900, 900), QSize(900, 900)));
    CHECK(f.host->Commit());
    CHECK(!f.host->IsPreviewing() && committed.size() == 1);
    CHECK(committed[0] == DesktopTheme::ThemeChoice({"lateral", "", "lateral", ""}));
    CHECK(f.host->Current().ui_id == "lateral");
    CHECK(!f.host->Commit() && committed.size() == 1);
    f.host->Cancel();
    CHECK(f.host->Current().ui_id == "lateral"); // a committed choice is not undone
    (void)before;
}

// 3c item 3: when the run asks for a scale factor, the screen really has it, so the cases above are
// the 150% cases (breakpoints, frames and the background are all in logical pixels).
void ExerciseScaleFactor() {
    const auto text = qEnvironmentVariable("QT_SCALE_FACTOR");
    if (text.isEmpty()) {
        return;
    }
    ThemeFixture f;
    bool ok = false;
    const double factor = text.toDouble(&ok);
    CHECK(ok && factor > 1.0);
    CHECK(qFuzzyCompare(f.base.window.devicePixelRatioF(), factor));
    // A logical width is the same number at any scale: the window resizes to exactly 500.
    f.base.window.resize(500, 300);
    QApplication::processEvents();
    CHECK(f.base.window.width() == 500);
}

// A translator that only knows two sentences, enough to follow a language change through the theme.
class TestTranslator : public QTranslator {
public:
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (std::string_view(context) == "GameList" && std::string_view(source) == "Play") {
            return QStringLiteral("Jogar");
        }
        if (std::string_view(context) == "DesktopTheme" && std::string_view(source) == "Actions") {
            return QStringLiteral("A\u00e7\u00f5es");
        }
        if (std::string_view(context) == "DesktopTheme" && std::string_view(source) == "Menu") {
            return QStringLiteral("Menu\u00e9");
        }
        return {};
    }
    bool isEmpty() const override {
        return false;
    }
};

// 3c item 4: a language change gives the buttons the translated names, keeps the theme's icons and the
// selection, and does not rebuild the collection.
void ExerciseThemeTranslation() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    QImage blue(8, 8, QImage::Format_ARGB32);
    blue.fill(Qt::blue);
    const QString icon_file = temp.path() + QStringLiteral("/blue.png");
    CHECK(blue.save(icon_file, "PNG"));

    ThemeFixture f;
    const auto theme = ParseOrDie({{"formatVersion", 1}, {"id", "words"}, {"name", "Words"},
        {"ui", {{"style", {{"icons", {{"play", "icons/play.png"}}}}},
                {"layout", {{"type", "column"}, {"children", Json::array({
                    {{"id", "bar"}, {"type", "actions"}, {"items", Json::array({"play", "open-file"})},
                     {"presentation", "iconButtons"}},
                    {{"id", "menu"}, {"type", "actions"}, {"items", Json::array({"play"})},
                     {"presentation", "menu"}},
                    {{"type", "libraryHost"}}})}}}}}});
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), theme},
                        {{"words", {{"$.ui.style.icons.play", std::filesystem::path(icon_file.toStdString())}}}});
    CHECK(!f.host->Apply({"words", "", "classic", ""}, QSize(900, 900), QSize(900, 900)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    auto* list = f.base.list.get();
    auto* grid = list->findChild<GameGrid*>();
    CHECK(grid != nullptr);
    grid->setCurrentIndex(grid->model()->index(0, 0));
    const auto selected = [&] {
        return list->findChild<GameGrid*>()->currentIndex().data(GameListItemPath::ProgramIdRole).toULongLong();
    };
    const auto bar_buttons = [&] {
        QList<QToolButton*> result;
        for (auto* b : f.Buttons()) {
            if (!b->menu()) {
                result.push_back(b);
            }
        }
        return result;
    };
    const auto menu_button = [&] {
        for (auto* b : f.Buttons()) {
            if (b->menu()) {
                return b;
            }
        }
        return static_cast<QToolButton*>(nullptr);
    };
    CHECK(bar_buttons().size() == 2 && bar_buttons()[0]->accessibleName() == QStringLiteral("Play"));
    CHECK(menu_button()->accessibleName() == QStringLiteral("Actions"));
    const int built = f.host->AppliedCount();
    const void* collection = list->CollectionPart();
    const void* grid_before = grid;

    TestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    QTest::qWait(50);
    CHECK(f.host->AppliedCount() == built + 1); // rebuilt once for the language change
    CHECK(bar_buttons()[0]->accessibleName() == QStringLiteral("Jogar") &&
          bar_buttons()[0]->toolTip() == QStringLiteral("Jogar"));
    CHECK(menu_button()->accessibleName() == QStringLiteral("A\u00e7\u00f5es") &&
          menu_button()->text() == QStringLiteral("Menu\u00e9"));
    // The theme's icon is still on the translated button, the selection is the same, and the collection
    // is the very same object (no rebuild of the view, so no rescan either).
    CHECK(PixelName(bar_buttons()[0]->icon()) == QStringLiteral("#0000ff"));
    CHECK(selected() == kProgram && list->CollectionPart() == collection &&
          list->findChild<GameGrid*>() == grid_before);

    // A change of the action's own text (without a rebuild) reaches the accessible name too.
    f.registry.Resolve("open-file")->setText(QStringLiteral("&Abrir arquivo"));
    CHECK(bar_buttons()[1]->accessibleName() == QStringLiteral("Abrir arquivo"));
    CHECK(bar_buttons()[1]->toolTip() == QStringLiteral("Abrir arquivo")); // the tooltip follows the action

    // Several language events in one go rebuild once.
    const int before_burst = f.host->AppliedCount();
    for (int i = 0; i < 3; ++i) {
        QEvent change(QEvent::LanguageChange);
        QCoreApplication::sendEvent(&f.base.window, &change);
    }
    QTest::qWait(50);
    CHECK(f.host->AppliedCount() == before_burst + 1);

    QCoreApplication::removeTranslator(&translator);
    QTest::qWait(50);
    CHECK(bar_buttons()[0]->accessibleName() == QStringLiteral("Play"));
    CHECK(menu_button()->accessibleName() == QStringLiteral("Actions"));
    CHECK(selected() == kProgram && PixelName(bar_buttons()[0]->icon()) == QStringLiteral("#0000ff"));
}

void ExerciseReturnToFrontendFilter() {
    using Core::HID::NpadButton;
    using Core::HID::ReturnToFrontendFilter;
    ReturnToFrontendFilter p1;
    ReturnToFrontendFilter hh;
    std::vector<u64> p1_events;
    std::vector<u64> hh_events;
    const ReturnToFrontendFilter::Sequence seq{
        .npad = NpadButton::Plus,
        .home = 1,
        .capture = 1,
    };
    p1.Configure(seq, 10, [&](u64 gen) { p1_events.push_back(gen); });
    hh.Configure(seq, 10, [&](u64 gen) { hh_events.push_back(gen); });

    // Partial chord passes through to the game (including Home/Capture) and does not trigger.
    const auto partial = p1.FilterButtons(1, NpadButton::A, 1, 0, true);
    CHECK(partial.npad.raw == NpadButton::A && partial.home.raw == 1 && partial.capture.raw == 0);
    CHECK(p1.FilterNpad(NpadButton::A, 0, 0, true, 2).raw == NpadButton::A);
    CHECK(p1_events.empty() && !p1.IsLocked());

    // Completing the chord on Player1 suppresses Npad, Home and Capture, locks Player1, leaves Handheld open.
    const auto fired = p1.FilterButtons(3, NpadButton::Plus | NpadButton::B, 1, 1, true);
    CHECK(fired.npad.raw == NpadButton::None && fired.home.raw == 0 && fired.capture.raw == 0);
    CHECK(p1.IsLocked() && p1_events.size() == 1 && p1_events[0] == 10);
    CHECK(hh.FilterNpad(NpadButton::B, 0, 0, true, 1).raw == NpadButton::B);
    CHECK(!hh.IsLocked() && hh_events.empty());

    // 3d-B1: same-session Configure keeps the lock intact.
    p1.Configure(seq, 10, [&](u64 gen) { p1_events.push_back(gen); });
    CHECK(p1.IsLocked());

    // 3d-B1: ArmReleaseGuard holds ALL buttons still pressed on exit (including B) and ignores
    // stale out-of-order samples and turbo off-cycles until physical release.
    p1.ArmReleaseGuard();
    // Stale or duplicate sample_seq (<= 3) cannot unlock or re-trigger.
    CHECK(p1.FilterNpad(NpadButton::None, 0, 0, true, 2).raw == NpadButton::None && p1.IsLocked());
    CHECK(p1.FilterNpad(NpadButton::None, 0, 0, true, 3).raw == NpadButton::None && p1.IsLocked());
    // Turbo off-cycle (mask = None) while Plus is physically down does not unlock.
    CHECK(p1.FilterNpad(NpadButton::Plus, 0, 0, true, 4, NpadButton::None).raw == NpadButton::None &&
          p1.IsLocked());
    // Chord released, but B (held on menu exit) is still down -> stays locked.
    CHECK(p1.FilterNpad(NpadButton::B, 0, 0, true, 5).raw == NpadButton::None && p1.IsLocked());
    // Releasing everything reopens delivery.
    CHECK(p1.FilterNpad(NpadButton::A, 0, 0, true, 6).raw == NpadButton::A && !p1.IsLocked());
    // Coherent snapshot under mutex: PublishSample + ReadFiltered preserves Npad, Home, Capture.
    const auto snap = p1.PublishSample(NpadButton::X, 1, 0, true);
    CHECK(snap.npad.raw == NpadButton::X && snap.home.raw == 1 && snap.capture.raw == 0);
    const auto reread = p1.ReadFiltered();
    CHECK(reread.npad.raw == NpadButton::X && reread.home.raw == 1 && reread.capture.raw == 0);

    // 3d-B1: LockForMenu (e.g. keyboard open) also retains B held on exit.
    CHECK(hh.FilterNpad(NpadButton::B, 0, 0, true, 2).raw == NpadButton::B);
    hh.LockForMenu();
    hh.ArmReleaseGuard();
    CHECK(hh.FilterNpad(NpadButton::B, 0, 0, true, 3).raw == NpadButton::None && hh.IsLocked());
    CHECK(hh.FilterNpad(NpadButton::None, 0, 0, true, 4).raw == NpadButton::None && !hh.IsLocked());

    // Disconnection clears retained lock state on that device.
    CHECK(hh.FilterNpad(NpadButton::Plus, 1, 1, true, 5).raw == NpadButton::None && hh.IsLocked());
    CHECK(hh.FilterNpad(NpadButton::None, 0, 0, false, 6).raw == NpadButton::None && !hh.IsLocked());

    // 3d-B4: Disarmed filter (Idle / ClearCallback) is inert, two-boot re-arm works, and
    // queued callbacks do not fire after alive token / QPointer invalidation.
    auto alive = std::make_shared<std::atomic<bool>>(true);
    int delivered = 0;
    {
        QPointer<QWidget> receiver = new QWidget();
        auto make_cb = [&](int& out) {
            return [receiver, alive, &out](u64) {
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [receiver, alive, &out]() {
                        if (!alive->load() || !receiver) {
                            return;
                        }
                        ++out;
                    },
                    Qt::QueuedConnection);
            };
        };
        p1.Configure(seq, 11, make_cb(delivered));
        // 3d-B4: Disarming while locked immediately makes ReadFiltered() inert without a new sample.
        CHECK(p1.FilterButtons(8, NpadButton::Plus | NpadButton::A, 1, 1, true).npad.raw ==
              NpadButton::None);
        CHECK(p1.IsLocked() && p1.ReadFiltered().npad.raw == NpadButton::None);
        p1.ClearCallback();
        const auto read_after_clear = p1.ReadFiltered();
        CHECK(read_after_clear.npad.raw == (NpadButton::Plus | NpadButton::A) &&
              read_after_clear.home.raw == 1 && read_after_clear.capture.raw == 1 &&
              !p1.IsLocked());
        p1.SetSessionGeneration(12);
        const auto read_after_gen = p1.ReadFiltered();
        CHECK(read_after_gen.npad.raw == (NpadButton::Plus | NpadButton::A) &&
              read_after_gen.home.raw == 1 && read_after_gen.capture.raw == 1);
        // Re-arming for the second boot preserves un-suppressed buttons without waiting for a new sample.
        p1.Configure(seq, 12, make_cb(delivered));
        const auto read_boot2 = p1.ReadFiltered();
        CHECK(read_boot2.npad.raw == (NpadButton::Plus | NpadButton::A) &&
              read_boot2.home.raw == 1 && read_boot2.capture.raw == 1 && !p1.IsLocked());
        QApplication::processEvents();
        delivered = 0;

        CHECK(p1.FilterNpad(NpadButton::A, 0, 0, true, 9).raw == NpadButton::A);
        // Simulate in-flight queued callback posted before receiver destruction.
        CHECK(p1.FilterNpad(NpadButton::Plus, 1, 1, true, 10).raw == NpadButton::None);
        alive->store(false);
        delete receiver.data();
        QApplication::processEvents();
        CHECK(delivered == 0);
        p1.ClearCallback();
    }

    // 3d-B1: OrderedButtonPublisher serializes source updates so delayed older snapshots cannot
    // open a lock, and system button resets / disconnects publish immediately.
    {
        Core::HID::OrderedButtonPublisher pub;
        Core::HID::ReturnToFrontendFilter ordered;
        int ordered_triggers = 0;
        const Core::HID::ReturnToFrontendFilter::Sequence plus_only{.npad = NpadButton::Plus};
        ordered.Configure(plus_only, 20, [&](u64) { ++ordered_triggers; });

        // Capture older sample (seq 1, no Plus) before pressing Plus (seq 2), then publish out of order.
        const auto snap_before = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::A, .home = 0, .capture = 0, .connected = true};
        });
        const auto snap_plus = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::Plus, .home = 0, .capture = 0, .connected = true};
        });
        CHECK(pub.Publish(ordered, snap_plus).npad.raw == NpadButton::None);
        CHECK(ordered.IsLocked() && ordered_triggers == 1);
        ordered.ArmReleaseGuard();
        // Delayed older capture arrives after ArmReleaseGuard: must NOT unlock or allow re-trigger.
        CHECK(pub.Publish(ordered, snap_before).npad.raw == NpadButton::None);
        CHECK(ordered.IsLocked());
        const auto snap_plus_again = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::Plus, .home = 0, .capture = 0, .connected = true};
        });
        CHECK(pub.Publish(ordered, snap_plus_again).npad.raw == NpadButton::None);
        CHECK(ordered_triggers == 1);

        // Release and press Home/Capture, then reset system buttons without another physical event.
        const auto snap_release = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::None, .home = 1, .capture = 1, .connected = true};
        });
        const auto sys_down = pub.Publish(ordered, snap_release);
        CHECK(!ordered.IsLocked() && sys_down.home.raw == 1 && sys_down.capture.raw == 1);
        const auto snap_sys_reset = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::None, .home = 0, .capture = 0, .connected = true};
        });
        (void)pub.Publish(ordered, snap_sys_reset);
        const auto after_reset = ordered.ReadFiltered();
        CHECK(after_reset.home.raw == 0 && after_reset.capture.raw == 0);

        // Disconnect publishes zeros and rejects stale pre-disconnect samples.
        const auto snap_pre_disc = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::A, .home = 1, .capture = 0, .connected = true};
        });
        const auto snap_disc = pub.Update([] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .npad = NpadButton::None, .home = 0, .capture = 0, .connected = false};
        });
        (void)pub.Publish(ordered, snap_disc);
        CHECK(pub.Publish(ordered, snap_pre_disc).npad.raw == NpadButton::None);
        CHECK(ordered.ReadFiltered().npad.raw == NpadButton::None &&
              ordered.ReadFiltered().home.raw == 0);

        // 3d-B1: Reconnection with A pressed cannot be wiped by an older disconnect snapshot.
        const auto snap_reconn_a = pub.Update([&] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .captured_arm_epoch = ordered.ArmEpoch(),
                .has_arm_epoch = true,
                .npad = NpadButton::A,
                .home = 0,
                .capture = 0,
                .connected = true};
        });
        CHECK(pub.Publish(ordered, snap_reconn_a).npad.raw == NpadButton::A);
        CHECK(pub.Publish(ordered, snap_disc).npad.raw == NpadButton::A);
        CHECK(ordered.ReadFiltered().npad.raw == NpadButton::A);

        // 3d-B4: In-flight chord captured before stop or in Idle, published after re-arming the
        // next session, preserves physical buttons without triggering the new session's menu.
        int gen22_triggers = 0;
        ordered.Configure(plus_only, 21, [&](u64) { ++ordered_triggers; });
        const auto snap_gen21_plus = pub.Update([&] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .captured_arm_epoch = ordered.ArmEpoch(),
                .has_arm_epoch = true,
                .npad = NpadButton::Plus,
                .home = 0,
                .capture = 0,
                .connected = true};
        });
        ordered.SetSessionGeneration(22);
        const auto snap_idle_plus = pub.Update([&] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .captured_arm_epoch = ordered.ArmEpoch(),
                .has_arm_epoch = true,
                .npad = NpadButton::Plus | NpadButton::A,
                .home = 0,
                .capture = 0,
                .connected = true};
        });
        ordered.Configure(plus_only, 22, [&](u64) { ++gen22_triggers; });
        CHECK(pub.Publish(ordered, snap_gen21_plus).npad.raw == NpadButton::Plus);
        CHECK(!ordered.IsLocked() && gen22_triggers == 0);
        CHECK(pub.Publish(ordered, snap_idle_plus).npad.raw == (NpadButton::Plus | NpadButton::A));
        CHECK(!ordered.IsLocked() && gen22_triggers == 0);
        // A fresh chord captured in session 22 triggers normally.
        const auto snap_gen22_plus = pub.Update([&] {
            return Core::HID::ReturnToFrontendFilter::ButtonSnapshot{
                .captured_arm_epoch = ordered.ArmEpoch(),
                .has_arm_epoch = true,
                .npad = NpadButton::Plus,
                .home = 0,
                .capture = 0,
                .connected = true};
        });
        CHECK(pub.Publish(ordered, snap_gen22_plus).npad.raw == NpadButton::None);
        CHECK(ordered.IsLocked() && gen22_triggers == 1);
    }

    // FrontendReturnMachine state transitions, prior pause preservation, Stopping, and session gen.
    DesktopTheme::FrontendReturnMachine machine;
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::Idle);
    CHECK(!machine.ShouldAutoPause(true) && !machine.ShouldAutoResume(false, true) &&
          !machine.AllowsPauseToggle());
    machine.BeginSession();
    const u64 gen1 = machine.SessionGen();
    CHECK(machine.ShouldAutoPause(true) && machine.ShouldAutoResume(false, true) &&
          machine.AllowsPauseToggle());
    // Already paused by user: entering menu must not mark paused_by_return.
    CHECK(machine.TryEnterMenu(gen1, false, true, true));
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::InFrontendMenu);
    CHECK(!machine.ShouldAutoPause(true) && !machine.ShouldAutoResume(false, true) &&
          !machine.AllowsPauseToggle());
    CHECK(!machine.PausedByReturn() && machine.WasFullscreen() && machine.SingleWindow());
    const auto leave1 = machine.LeaveMenu(true);
    CHECK(leave1.transitioned && leave1.restore_fullscreen && !leave1.should_resume);
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::InGame);

    // 3d-B2: Running game enters menu; cancelled stop preserves InFrontendMenu; confirmed stop
    // enters Stopping and blocks focus/sleep auto-pause, auto-resume, and manual pause toggle.
    CHECK(machine.TryEnterMenu(gen1, true, false, false));
    CHECK(machine.PausedByReturn() && !machine.WasFullscreen());
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::InFrontendMenu);
    machine.BeginStopping();
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::Stopping);
    CHECK(!machine.ShouldAutoPause(true) && !machine.ShouldAutoResume(false, true) &&
          !machine.AllowsPauseToggle());
    CHECK(!machine.TryEnterMenu(gen1, true, false, false));
    CHECK(!machine.LeaveMenu(true).transitioned);
    machine.EndSession();
    CHECK(machine.State() == DesktopTheme::FrontendReturnState::Idle);
    CHECK(machine.SessionGen() == gen1 + 1);
    machine.BeginSession();
    // Queued event from the previous session is discarded.
    CHECK(!machine.TryEnterMenu(gen1, true, false, false));
    CHECK(machine.TryEnterMenu(machine.SessionGen(), true, false, false));
}

void ExerciseSearchKeyboard() {
    ThemeFixture f;
    CHECK(f.Apply("nosearch"));
    f.base.window.show();
    f.base.window.resize(900, 900);
    QApplication::processEvents();
    CHECK(!f.base.list->SearchPart()->isVisible());

    int open_y = 0;
    int open_filter = 0;
    int open_main = 0;
    DesktopTheme::FrontendReturnMachine ret_machine;
    ret_machine.BeginSession();
    QPointer<DesktopTheme::SearchKeyboard> modal;
    DesktopTheme::ControllerRouter::Env env;
    env.game_owns_input = [&] {
        return ret_machine.State() == DesktopTheme::FrontendReturnState::InGame;
    };
    env.fallback = [&]() -> QWidget* { return f.base.list->CurrentView(); };
    env.regions = [&] { return f.host->FocusRegions(); };
    env.open_search = [&] {
        auto* search = f.base.list->SearchPart();
        QPointer<QWidget> ret = QApplication::focusWidget();
        const bool opened_transient = f.base.list->ShowTransientSearch();
        auto* edit = search->findChild<QLineEdit*>();
        CHECK(edit != nullptr);
        modal = new DesktopTheme::SearchKeyboard(
            edit, ret, [&] { return f.base.list->CurrentView(); },
            [&, opened_transient] {
                if (opened_transient) {
                    f.base.list->HideTransientSearch();
                }
            },
            &f.base.window);
        modal->setAttribute(Qt::WA_DeleteOnClose);
        modal->open();
    };
    env.open_context_menu = [&] { ++open_y; };
    env.open_filter_menu = [&] { ++open_filter; };
    env.open_main_menu = [&] { ++open_main; };

    DesktopTheme::ControllerRouter router(&f.base.window, std::move(env));
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));

    // 3d-B2: ControllerRouter is unblocked in InFrontendMenu and navigates an open QMenu.
    CHECK(ret_machine.TryEnterMenu(ret_machine.SessionGen(), true, false, true));
    {
        QMenu menu(&f.base.window);
        int clicked = 0;
        menu.addAction(QStringLiteral("Continue"), &menu, [&] { ++clicked; });
        menu.addAction(QStringLiteral("Stop"), &menu, [&] {});
        menu.popup(f.base.window.mapToGlobal(QPoint(20, 20)));
        QApplication::processEvents();
        router.Press(DesktopTheme::PadButton::Down, true);
        router.Press(DesktopTheme::PadButton::A, true);
        QApplication::processEvents();
        CHECK(clicked == 1);
    }
    (void)ret_machine.LeaveMenu(true);
    ret_machine.EndSession();

    auto* view = f.base.list->CurrentView();
    view->setFocus(Qt::OtherFocusReason);
    QApplication::processEvents();
    CHECK(QApplication::focusWidget() == view);

    // X opens the transient search field and the modal SearchKeyboard.
    const auto boots_before = f.base.boots.size();
    router.Press(DesktopTheme::PadButton::X, true);
    QApplication::processEvents();
    CHECK(f.base.list->SearchPart()->isVisible());
    CHECK(modal && QApplication::activeModalWidget() == modal);
    CHECK(QTest::qWaitForWindowActive(modal));

    // Non-modal buttons (repeated X, Y, L, R, Minus, Plus) are ignored while modal is open.
    auto* first_focus = QApplication::focusWidget();
    router.Press(DesktopTheme::PadButton::X, true);
    router.Press(DesktopTheme::PadButton::Y, true);
    router.Press(DesktopTheme::PadButton::L, true);
    router.Press(DesktopTheme::PadButton::R, true);
    router.Press(DesktopTheme::PadButton::Minus, true);
    router.Press(DesktopTheme::PadButton::Plus, true);
    CHECK(open_y == 0 && open_filter == 0 && open_main == 0);
    CHECK(QApplication::activeModalWidget() == modal);
    CHECK(QApplication::focusWidget() == first_focus);

    // All buttons fit inside the modal even at 150% scale (no clipped fixed sizes).
    for (auto* btn : modal->findChildren<QPushButton*>()) {
        CHECK(btn->isVisible() && modal->rect().contains(btn->geometry()));
    }

    // Arrows + A type into the search field and filter GameList without booting.
    router.Press(DesktopTheme::PadButton::Right, true); // 'A' -> 'B'
    router.Press(DesktopTheme::PadButton::A, true);
    QApplication::processEvents();
    auto* edit = f.base.list->SearchPart()->findChild<QLineEdit*>();
    CHECK(edit && edit->text() == QStringLiteral("B"));
    auto* item_view = f.base.list->CollectionPart()->findChild<QAbstractItemView*>();
    CHECK(item_view && item_view->model()->rowCount() == 1);
    CHECK(f.base.boots.size() == boots_before);

    // 3d-B3: B closes the modal, hides the transient search bar again, and returns focus to view.
    router.Press(DesktopTheme::PadButton::B, true);
    QApplication::processEvents();
    CHECK(!modal && QApplication::activeModalWidget() == nullptr);
    CHECK(!f.base.list->SearchPart()->isVisible());
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    CHECK(QApplication::focusWidget() == view);
    CHECK(f.base.boots.size() == boots_before);

    // 3d-B3: If the active collection view changes while the modal is open, Done focuses the new CurrentView.
    router.Press(DesktopTheme::PadButton::X, true);
    QApplication::processEvents();
    CHECK(modal && QApplication::activeModalWidget() == modal);
    CHECK(QTest::qWaitForWindowActive(modal));
    f.base.list->SetCollectionView(Settings::GameListMode::TreeView);
    QApplication::processEvents();
    auto* new_view = f.base.list->CurrentView();
    CHECK(new_view != view);
    CHECK(!view->isVisible());
    CHECK(new_view->isVisible());
    auto* clear_btn = modal->findChild<QPushButton*>(QStringLiteral("key_clear"));
    auto* done_btn = modal->findChild<QPushButton*>(QStringLiteral("key_done"));
    CHECK(clear_btn && done_btn);
    clear_btn->click();
    CHECK(edit->text().isEmpty());
    done_btn->click();
    QApplication::processEvents();
    CHECK(!modal && QApplication::activeModalWidget() == nullptr);
    CHECK(!f.base.list->SearchPart()->isVisible());
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    CHECK(QApplication::focusWidget() == new_view);
    CHECK(f.base.boots.size() == boots_before);

    // Physical typing in SearchField does not open the modal; explicit Return on a single match boots once.
    f.base.list->SetCollectionView(Settings::GameListMode::GridView);
    CHECK(f.base.list->ShowTransientSearch());
    edit->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(edit, QStringLiteral("B"));
    CHECK(QApplication::activeModalWidget() == nullptr);
    CHECK(edit->text() == QStringLiteral("B"));
    CHECK(f.base.boots.size() == boots_before);
    QTest::keyClick(edit, Qt::Key_Return);
    QApplication::processEvents();
    CHECK(f.base.boots.size() == boots_before + 1);
    f.base.list->HideTransientSearch();
}

struct ThemeChoiceReceiver {
    DesktopTheme::ThemeHost* theme_host;
    DesktopTheme::ThemeChoice ReadThemeChoice(bool allow_layer_recovery) const;
};

#include "theme_choice.inc"

void ExerciseReloadActiveVariant() {
    ThemeFixture f;
    auto original = Json::parse(R"json({
      "formatVersion": 1, "id": "reload-variant", "name": "Reload variant",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "layout": {"type": "collection", "id": "games", "view": "grid"},
        "variants": {"alternate": [{"target": "games", "set": {"view": "tree"}}]}
      }
    })json");
    const auto package = ParseOrDie(original);
    f.host->SetPackages({package});
    const auto saved = UISettings::values.appearance_choice.GetValue();
    const DesktopTheme::ThemeChoice base{.ui_id = package.id, .library_id = package.id};
    UISettings::values.appearance_choice.SetValue(DesktopTheme::FormatChoice(base));
    auto selected = base;
    selected.library_variant = "alternate";
    const QSize size(800, 600);
    CHECK(!f.host->Apply(selected, size, size));
    const auto* root = f.host->HostWidget();
    original["library"].erase("variants");
    const ThemeChoiceReceiver receiver{f.host.get()};
    const auto problem = f.host->ReloadTransactional(
        {ParseOrDie(original)}, {}, {}, receiver.ReadThemeChoice(false), size, size);
    CHECK(problem && problem->json_path == "$.library.variants.alternate");
    CHECK(f.host->Current() == selected && f.host->HostWidget() == root);
    CHECK(f.host->Packages().front().library->variants.contains("alternate"));
    UISettings::values.appearance_choice.SetValue(saved);
}

void ExerciseVariantMenuFailure() {
    ThemeFixture f;
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "variant-menu", "name": "Variant menu",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "layout": {"type": "collection", "id": "games", "view": "carousel"},
        "variants": {"tree": [{"target": "games", "set": {"view": "tree"}}]},
        "options": {"angle": {"default": "off", "choices": {
          "off": {}, "on": {"patches": [{"target": "games", "set": {"tilt": 15}}]}
        }}}
      }
    })json"));
    f.host->SetPackages({package});
    const DesktopTheme::ThemeChoice choice{
        .ui_id = package.id, .library_id = package.id, .library_options = {{"angle", "on"}}};
    CHECK(!f.host->Apply(choice, QSize(800, 600), QSize(800, 600)));
    const int previous_count = f.host->AppliedCount();
    const auto* previous_root = f.host->HostWidget();
    std::optional<DesktopTheme::ApplyProblem> reported;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::VariantApplyFailed, f.host.get(),
                     [&](const DesktopTheme::ApplyProblem& problem) { reported = problem; });
    f.host->ShowFilterMenu();
    auto* menu = f.host->HostWidget()->findChild<QMenu*>(QStringLiteral("filterMenu"));
    CHECK(menu && menu->actions().size() >= 2);
    CHECK(menu->actions().at(1)->text() == QStringLiteral("tree"));
    menu->actions().at(1)->trigger();
    CHECK(reported && reported->package == package.id && reported->json_path.ends_with(".tilt"));
    CHECK(f.host->HostWidget() == previous_root && f.host->AppliedCount() == previous_count &&
          f.host->Current() == choice);
    menu->close();
}

void ExerciseVisibleLegacyIcons() {
    const auto previous_size = UISettings::values.game_icon_size.GetValue();
    UISettings::values.game_icon_size.SetValue(64);
    ThemeFixture f;
    const auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "visible-icons", "name": "Visible icons",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "layout": {"type": "collection", "id": "games", "view": "grid"},
        "variants": {"text": [{"target": "games", "set": {"view": "list"}}]}
      }
    })json"));
    f.host->SetPackages({package});
    CHECK(f.Apply("visible-icons"));

    QImage icon(32, 32, QImage::Format_ARGB32);
    icon.fill(QColor(Qt::green));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    CHECK(buffer.open(QIODevice::WriteOnly) && icon.save(&buffer, "PNG"));
    const std::vector<u8> encoded_icon(bytes.begin(), bytes.end());
    const auto add_entry = [&](int ordinal) {
        const auto title = QStringLiteral("Icon %1").arg(ordinal);
        auto* name = new GameListItemPath(f.base.file.fileName(), encoded_icon, title,
                                          QStringLiteral("NSP"),
                                          kProgram + static_cast<u64>(ordinal), 0, {});
        QList<QStandardItem*> row{name};
        while (row.size() < GameListModel::COLUMN_COUNT) {
            row.append(new QStandardItem);
        }
        f.base.source->AddEntry(row, f.base.folder);
        return name;
    };
    const auto decoded = [](const QStandardItem* item) {
        return !item->QStandardItem::data(Qt::DecorationRole).value<QPixmap>().isNull();
    };

    auto* provider = f.base.list->findChild<DesktopTheme::MediaProvider*>();
    auto* grid = f.base.list->findChild<GameGrid*>();
    auto* first = add_entry(1);
    QStandardItem* last = nullptr;
    for (int ordinal = 2; ordinal <= 75; ++ordinal) {
        last = add_entry(ordinal);
    }
    f.base.list->ResetViewMode();
    CHECK(QTest::qWaitFor([&] { return decoded(first); }));
    QTest::qWait(50);
    CHECK(!decoded(last) && provider->DroppedQueueCount() == 0);
    const auto* projection = qobject_cast<QAbstractProxyModel*>(grid->model());
    const auto last_index = projection->mapFromSource(last->index());
    grid->scrollTo(last_index, QAbstractItemView::PositionAtBottom);
    CHECK(QTest::qWaitFor([&] { return decoded(last); }));
    CHECK(provider->DroppedQueueCount() == 0);

    CHECK(f.Apply("visible-icons", "text"));
    const auto before_text = provider->DecodeCount();
    const auto* text_only = add_entry(76);
    grid->scrollTo(projection->mapFromSource(text_only->index()), QAbstractItemView::PositionAtBottom);
    QTest::qWait(50);
    CHECK(!decoded(text_only) && provider->DecodeCount() == before_text);

    UISettings::values.game_icon_size.SetValue(0);
    CHECK(f.Apply("visible-icons"));
    const auto* implicit_text = add_entry(77);
    grid->scrollTo(projection->mapFromSource(implicit_text->index()),
                   QAbstractItemView::PositionAtBottom);
    QTest::qWait(50);
    CHECK(!decoded(implicit_text) && provider->DecodeCount() == before_text);
    UISettings::values.game_icon_size.SetValue(previous_size);
}

void ExerciseMediaProviderAndRecovery() {
    // 4a-B2: height-only resize crosses aspect breakpoint on ThemeHost; same band does not rebuild.
    {
        ThemeFixture f;
        auto bp_doc = ParseOrDie(
            {{"formatVersion", 1},
             {"id", "aspect-pkg"},
             {"name", "Aspect"},
             {"ui", {{"layout", {{"type", "libraryHost"}}}}},
             {"library",
              {{"layout",
                {{"type", "column"},
                 {"children", Json::array({{{"id", "g"}, {"type", "collection"}, {"view", "grid"}}})}}},
               {"breakpoints",
                Json::array({{{"maxWidth", 1000},
                              {"minAspect", 1.2},
                              {"maxAspect", 1.4},
                              {"patches",
                               Json::array({{{"target", "g"}, {"set", {{"view", "list"}}}}})}}})}}}});
        f.base.window.resize(900, 620);
        QTest::qWait(20);
        f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), bp_doc});
        CHECK(!f.host->Apply({"aspect-pkg", "", "aspect-pkg", ""}, f.base.window.size(),
                             f.base.list->size()));
        const int initial_count = f.host->AppliedCount();
        f.base.window.resize(900, 630);
        QTest::qWait(20);
        CHECK(f.host->AppliedCount() == initial_count); // same aspect band
        f.base.window.resize(900, 800);
        QTest::qWait(20);
        CHECK(f.host->AppliedCount() > initial_count); // height-only crossed out of [1.2, 1.4]
    }

    // 4a-B4: ApplyWithLayerRecovery falls back only the failing layer to Classic; invalid Classic fails cleanly.
    {
        ThemeFixture f;
        auto good_ui = ParseOrDie({{"formatVersion", 1},
                                   {"id", "good-ui"},
                                   {"name", "GoodUI"},
                                   {"ui", {{"layout", {{"type", "libraryHost"}}}}}});
        auto bad_lib = ParseOrDie({{"formatVersion", 1},
                                   {"id", "bad-lib"},
                                   {"name", "BadLib"},
                                   {"library", {{"layout", {{"type", "column"}, {"children", Json::array({{{"type", "collection"}, {"view", "grid"}}})}}}}}});
        f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), good_ui, bad_lib});
        CHECK(!f.host->ApplyWithLayerRecovery({"good-ui", "", "bad-lib", "missing-var"},
                                              QSize(800, 800), QSize(800, 800)));
        CHECK(f.host->Current().ui_id == "good-ui" && f.host->Current().library_id == "classic");

        // Invalid Classic: returns ApplyProblem without crashing.
        f.host->SetPackages({good_ui});
        CHECK(f.host->ApplyWithLayerRecovery({"missing", "", "missing", ""},
                                             QSize(800, 800), QSize(800, 800))
                  .has_value());
    }

    // 4a-B7: GameListItemPath stores description & encoded icon source without eager decode.
    {
        UISettings::values.game_icon_size.SetValue(0);
        // Supply invalid PNG bytes: if constructor decoded eagerly it would waste work or fail;
        // with size=0, DecorationRole returns null QVariant and zero decodes occur.
        const std::vector<u8> raw_bytes{'p', 'n', 'g', '-', 'b', 'y', 't', 'e', 's'};
        GameListItemPath item(QStringLiteral("/games/test.nsp"), raw_bytes,
                              QStringLiteral("Test"), QStringLiteral("NSP"), 0x0100000000000001ULL,
                              10, QStringLiteral(""), QString(), QStringLiteral("Synopsis"));
        CHECK(item.data(GameListItemPath::DescriptionRole).toString() == QStringLiteral("Synopsis"));
        const auto src = item.data(GameListItemPath::IconSourceRole).value<GameListIconSource>();
        CHECK(src.encoded_bytes == QByteArray("png-bytes"));
        CHECK(item.data(Qt::DecorationRole).isNull());
        UISettings::values.game_icon_size.SetValue(64);
    }

    // 4a-B5, 4a-B6, 4a-D1: MediaProvider async chain, >64px at 150% DPR, effects, accentFrom,
    // out-of-order / destroyed receiver discard, bounds, and queue cap.
    {
        QTemporaryDir temp;
        CHECK(temp.isValid());
        const QDir root(temp.path());
        const std::filesystem::path media_root = root.filePath(QStringLiteral("media")).toStdString();
        const QString title_dir = root.filePath(QStringLiteral("media/0400A3A01EE4C000"));
        CHECK(QDir().mkpath(title_dir));

        // 256x128 rectangular dark blue cover -> >64px at 150% DPR and >=4.5:1 contrast with white.
        QImage rect_cover(256, 128, QImage::Format_ARGB32);
        rect_cover.fill(QColor(10, 20, 120));
        CHECK(rect_cover.save(QDir(title_dir).filePath(QStringLiteral("cover.png")), "PNG"));

        // Corrupt logo.png so chain advances to cover.png.
        {
            QFile bad_logo(QDir(title_dir).filePath(QStringLiteral("logo.png")));
            CHECK(bad_logo.open(QIODevice::WriteOnly));
            bad_logo.write("not-a-png");
        }

        // Low-contrast yellow screenshot for accentFrom fallback test.
        QImage bright_shot(64, 64, QImage::Format_ARGB32);
        bright_shot.fill(QColor(240, 240, 200));
        CHECK(bright_shot.save(QDir(title_dir).filePath(QStringLiteral("screenshot.png")), "PNG"));

        DesktopTheme::MediaProvider provider(media_root);
        QObject receiver;
        DesktopTheme::MediaResult got_cover;
        bool done_cover = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("hero"),
            .program_id = 0x0400A3A01EE4C000ULL,
            .sources = {"logo", "cover"},
            .logical_width = 80,
            .logical_height = 80,
            .dpr = 1.5,
            .fit = DesktopTheme::Fit::Contain,
            .effects = {{.type = DesktopTheme::ImageEffect::Type::Dim, .amount = 0.5}},
            .wants_accent = true,
            .text_color = QColor(Qt::white),
            .fallback_accent = QColor(Qt::red),
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_cover = res;
                done_cover = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_cover && !got_cover.pixmap.isNull());
        CHECK(got_cover.resolved_source == "cover");
        CHECK(got_cover.pixmap.width() == 120 && got_cover.pixmap.height() == 60); // 80*1.5 keep aspect
        CHECK(got_cover.pixmap.toImage().pixelColor(0, 0).blue() < 80); // Dim 0.5 darkened 120
        CHECK(got_cover.accent.has_value() && *got_cover.accent != QColor(Qt::red));

        // Low-contrast bright image falls back to fallback_accent against white text.
        DesktopTheme::MediaResult got_shot;
        bool done_shot = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("shot"),
            .program_id = 0x0400A3A01EE4C000ULL,
            .sources = {"screenshot"},
            .logical_width = 64,
            .logical_height = 64,
            .dpr = 1.0,
            .wants_accent = true,
            .text_color = QColor(Qt::white),
            .fallback_accent = QColor(0x12, 0x34, 0x56),
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_shot = res;
                done_shot = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_shot && got_shot.accent == QColor(0x12, 0x34, 0x56));

        // ID 0 skips per-title media folder even if media/0000000000000000/ exists.
        const QString zero_dir = root.filePath(QStringLiteral("media/0000000000000000"));
        CHECK(QDir().mkpath(zero_dir));
        CHECK(rect_cover.save(QDir(zero_dir).filePath(QStringLiteral("cover.png")), "PNG"));
        QImage icon_img(48, 48, QImage::Format_ARGB32);
        icon_img.fill(Qt::green);
        QByteArray icon_bytes;
        QBuffer buf(&icon_bytes);
        CHECK(buf.open(QIODevice::WriteOnly) && icon_img.save(&buf, "PNG"));
        DesktopTheme::MediaResult got_zero;
        bool done_zero = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("zero"),
            .program_id = 0,
            .encoded_icon_bytes = icon_bytes,
            .sources = {"cover", "icon"},
            .logical_width = 48,
            .logical_height = 48,
            .dpr = 1.0,
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_zero = res;
                done_zero = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_zero && got_zero.resolved_source == "icon" && !got_zero.pixmap.isNull());

        int superseded_calls = 0;
        int oversized_calls = 0;
        const auto rejected_before = provider.DiscardedCount();
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("oversized-replacement"),
            .encoded_icon_bytes = icon_bytes,
            .sources = {"icon"},
            .logical_width = 37,
            .logical_height = 37,
            .callback = [&](const DesktopTheme::MediaResult&) { ++superseded_calls; },
        });
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("oversized-replacement"),
            .encoded_icon_bytes = QByteArray(DesktopTheme::MediaProvider::MaxInputBytes + 1, 'x'),
            .sources = {"icon"},
            .callback = [&](const DesktopTheme::MediaResult&) { ++oversized_calls; },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(superseded_calls == 0 && oversized_calls == 0);
        CHECK(provider.DiscardedCount() == rejected_before + 2);

        // Same slot superseded + destroyed receiver + Suspend/Resume discard stale deliveries.
        int first_calls = 0;
        int second_calls = 0;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("dup"),
            .program_id = 0,
            .encoded_icon_bytes = icon_bytes,
            .sources = {"icon"},
            .logical_width = 32,
            .logical_height = 32,
            .dpr = 1.0,
            .callback = [&](const DesktopTheme::MediaResult&) { ++first_calls; },
        });
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("dup"),
            .program_id = 0,
            .encoded_icon_bytes = icon_bytes,
            .sources = {"icon"},
            .logical_width = 40,
            .logical_height = 40,
            .dpr = 1.0,
            .callback = [&](const DesktopTheme::MediaResult&) { ++second_calls; },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(first_calls == 0 && second_calls == 1 && provider.DiscardedCount() >= 1);

        int dead_calls = 0;
        {
            auto temp_recv = std::make_unique<QObject>();
            provider.Request({
                .receiver = temp_recv.get(),
                .slot_id = QStringLiteral("dead"),
                .program_id = 0,
                .encoded_icon_bytes = icon_bytes,
                .sources = {"icon"},
                .logical_width = 24,
                .logical_height = 24,
                .dpr = 1.0,
                .callback = [&](const DesktopTheme::MediaResult&) { ++dead_calls; },
            });
            temp_recv.reset();
        }
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(dead_calls == 0);

        provider.Suspend();
        CHECK(provider.IsSuspended());
        int susp_calls = 0;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("susp"),
            .program_id = 0,
            .encoded_icon_bytes = icon_bytes,
            .sources = {"icon"},
            .logical_width = 24,
            .logical_height = 24,
            .dpr = 1.0,
            .callback = [&](const DesktopTheme::MediaResult&) { ++susp_calls; },
        });
        QApplication::processEvents();
        CHECK(susp_calls == 0);
        provider.Resume();
        CHECK(!provider.IsSuspended());
    }

    // 4a delta tests: B2 (per-layer sizes & option error), B4 (ReloadTransactional & image decode),
    // B5 (DPR & seq on hit), B6 (oversized bytes & extreme cover ratio), B7 (clone & lazy deco),
    // D1 (cover-only accent), D2 (width=0 no-op & #RRGGBBAA).
    {
        // 4a-B7: clone preserves GameListItemPath & lazy DecorationRole.
        UISettings::values.game_icon_size.SetValue(64);
        const std::vector<u8> raw_bytes{'n', 'o', 't', '-', 'p', 'n', 'g'};
        auto* orig = new GameListItemPath(QStringLiteral("/games/fav.nsp"), raw_bytes,
                                          QStringLiteral("Fav"), QStringLiteral("NSP"),
                                          0x0100000000000002ULL, 5, QStringLiteral(""),
                                          QString(), QStringLiteral("FavDesc"));
        std::unique_ptr<QStandardItem> cloned(orig->clone());
        CHECK(cloned->type() == static_cast<int>(GameListItemType::Game));
        CHECK(cloned->data(GameListItemPath::DescriptionRole).toString() == QStringLiteral("FavDesc"));
        CHECK(cloned->data(GameListItemPath::IconSourceRole)
                  .value<GameListIconSource>()
                  .encoded_bytes == QByteArray("not-png"));
        const QVariant default_deco = cloned->data(Qt::DecorationRole);
        CHECK(default_deco.isValid() && !default_deco.isNull());
        QPixmap custom_px(32, 32);
        custom_px.fill(Qt::green);
        cloned->setData(custom_px, Qt::DecorationRole);
        CHECK(cloned->data(Qt::DecorationRole).value<QPixmap>().size() == QSize(32, 32));
        delete orig;

        // 4a-B5, B6, D1, D2 on MediaProvider.
        QTemporaryDir temp;
        CHECK(temp.isValid());
        const QDir root(temp.path());
        const std::filesystem::path media_root = root.filePath(QStringLiteral("media")).toStdString();
        const QString title_dir = root.filePath(QStringLiteral("media/0400A3A01EE4C001"));
        CHECK(QDir().mkpath(title_dir));

        QImage wide_cover(2000, 1, QImage::Format_ARGB32);
        wide_cover.fill(QColor(10, 20, 120));
        CHECK(wide_cover.save(QDir(title_dir).filePath(QStringLiteral("cover.png")), "PNG"));

        QImage dark_shot(64, 64, QImage::Format_ARGB32);
        dark_shot.fill(QColor(10, 20, 120));
        CHECK(dark_shot.save(QDir(title_dir).filePath(QStringLiteral("screenshot.png")), "PNG"));

        DesktopTheme::MediaProvider provider(media_root);
        QObject receiver;

        // 4a-B6: extreme aspect ratio Fit::Cover does not allocate >MaxOutputDimension.
        DesktopTheme::MediaResult got_wide;
        bool done_wide = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("wide"),
            .program_id = 0x0400A3A01EE4C001ULL,
            .sources = {"cover"},
            .logical_width = 100,
            .logical_height = 100,
            .dpr = 1.5,
            .fit = DesktopTheme::Fit::Cover,
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_wide = res;
                done_wide = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_wide && !got_wide.pixmap.isNull());
        CHECK(got_wide.pixmap.width() == 150 && got_wide.pixmap.height() == 150);
        CHECK(got_wide.pixmap.devicePixelRatio() == 1.5); // 4a-B5 DPR

        // 4a-B6: >16 MiB encoded_icon_bytes rejected before queuing.
        const auto before_discard = provider.DiscardedCount();
        const auto before_decode = provider.DecodeCount();
        QByteArray huge(DesktopTheme::MediaProvider::MaxInputBytes + 1, 'x');
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("huge"),
            .encoded_icon_bytes = huge,
            .sources = {"icon"},
            .logical_width = 64,
            .logical_height = 64,
            .callback = [](const DesktopTheme::MediaResult&) {},
        });
        CHECK(provider.DiscardedCount() == before_discard + 1 &&
              provider.DecodeCount() == before_decode);

        // 4a-D1: dark screenshot does not produce extracted accent (only cover does).
        DesktopTheme::MediaResult got_shot_accent;
        bool done_shot_accent = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("shot_accent"),
            .program_id = 0x0400A3A01EE4C001ULL,
            .sources = {"screenshot"},
            .logical_width = 64,
            .logical_height = 64,
            .wants_accent = true,
            .text_color = QColor(Qt::white),
            .fallback_accent = QColor(0x11, 0x22, 0x33),
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_shot_accent = res;
                done_shot_accent = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_shot_accent && got_shot_accent.accent == QColor(0x11, 0x22, 0x33));

        // 4a-D2: width=0 Fade is a no-op; Fog #RRGGBBAA parses red with 50% alpha.
        QImage white_img(32, 32, QImage::Format_ARGB32);
        white_img.fill(Qt::white);
        const QString white_path = root.filePath(QStringLiteral("white.png"));
        CHECK(white_img.save(white_path, "PNG"));

        DesktopTheme::MediaResult got_fade0;
        bool done_fade0 = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("fade0"),
            .custom_icon_path = white_path,
            .sources = {"icon"},
            .logical_width = 32,
            .logical_height = 32,
            .effects = {{.type = DesktopTheme::ImageEffect::Type::Fade,
                         .sides = {"left"},
                         .width = 0}},
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_fade0 = res;
                done_fade0 = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_fade0 && got_fade0.pixmap.toImage().pixelColor(0, 0).alpha() == 255);

        DesktopTheme::MediaResult got_fog;
        bool done_fog = false;
        provider.Request({
            .receiver = &receiver,
            .slot_id = QStringLiteral("fog"),
            .custom_icon_path = white_path,
            .sources = {"icon"},
            .logical_width = 32,
            .logical_height = 32,
            .effects = {{.type = DesktopTheme::ImageEffect::Type::Fog,
                         .sides = {"left"},
                         .width = 16,
                         .color = "#FF000080"}},
            .callback = [&](const DesktopTheme::MediaResult& res) {
                got_fog = res;
                done_fog = true;
            },
        });
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(done_fog);
        const QColor fog_px = got_fog.pixmap.toImage().pixelColor(0, 16);
        CHECK(fog_px.red() > 240 && fog_px.green() >= 110 && fog_px.green() <= 145 &&
              fog_px.blue() >= 110 && fog_px.blue() <= 145);

        // 4a-B4: ReloadTransactional keeps previous catalog on failure.
        ThemeFixture f;
        auto m_ok = ParseOrDie({{"formatVersion", 1},
                                {"id", "okpkg"},
                                {"name", "Ok"},
                                {"ui", {{"layout", {{"type", "libraryHost"}}}}},
                                {"library",
                                 {{"layout",
                                   {{"type", "column"},
                                    {"children",
                                     Json::array({{{"type", "collection"}, {"view", "grid"}}})}}}}}});
        auto m_bad = m_ok;
        m_bad.id = "badpkg";
        f.host->SetPackages({m_ok}, {}, {{"okpkg", 3}});
        CHECK(!f.host->Apply({"okpkg", "", "okpkg", ""}, QSize(900, 700), QSize(900, 700))
                   .has_value());
        CHECK(f.host->WarningCountFor("okpkg") == 3);
        const auto reload_err = f.host->ReloadTransactional(
            {m_bad}, {}, {{"badpkg", 1}}, {"badpkg", "", "badpkg", "missing-var"},
            QSize(900, 700), QSize(900, 700));
        CHECK(reload_err.has_value());
        CHECK(f.host->Packages().size() == 1 && f.host->Packages()[0].id == "okpkg");
        CHECK(f.host->WarningCountFor("okpkg") == 3);
    }
}

// A game row with the roles the presentation leaves read: path, title, ID, synopsis and an icon.
QList<QStandardItem*> LeafRow(const QString& path, const QString& title, u64 id,
                              const QString& description, const QByteArray& icon) {
    const std::vector<u8> bytes(icon.begin(), icon.end());
    auto* name = new GameListItemPath(path, bytes, title, QStringLiteral("NSP"), id, 0, {}, {},
                                      description);
    QList<QStandardItem*> row{name};
    row.append(new QStandardItem(QStringLiteral("NSP")));
    // The size column's text (GameListItemSize needs qt_common.cpp, which the harness does not link).
    row.append(new QStandardItem(QStringLiteral("3.0 MiB")));
    row.append(new GameListItemPlayTime(7200));
    while (row.size() < GameListModel::COLUMN_COUNT) {
        row.append(new QStandardItem);
    }
    return row;
}

QByteArray PngBytes(QSize size, QColor color) {
    QImage image(size, QImage::Format_ARGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    CHECK(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"));
    return bytes;
}

template <typename Leaf>
QList<Leaf*> LeavesOf(DesktopTheme::ThemeHost& host) {
    return host.HostWidget()->findChildren<Leaf*>();
}

DesktopTheme::TextLeaf* TextFor(DesktopTheme::ThemeHost& host, const char* field) {
    for (auto* text : LeavesOf<DesktopTheme::TextLeaf>(host)) {
        if (text->Field() == field) {
            return text;
        }
    }
    return nullptr;
}

QModelIndex RowTitled(QAbstractItemView* view, const QString& title) {
    auto* model = view->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (index.data(GameListItemPath::TitleRole).toString() == title) {
            return index;
        }
    }
    return {};
}

// 4b.3 item 2 (4b-B2): the leaves follow the published entry, a late decode of a previous entry is
// dropped, art goes away with the entry, a theme swap seeds the new leaves, and Vitrine renders offline
// with only a title and an icon.
void ExerciseThemeLeaves() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    constexpr u64 kArt = kProgram + 0x10;
    constexpr u64 kPlain = kProgram + 0x20;
    const QString art_id = QStringLiteral("%1").arg(kArt, 16, 16, QLatin1Char('0')).toUpper();
    CHECK(dir.mkpath(QStringLiteral("media/") + art_id));
    const auto art_dir = dir.filePath(QStringLiteral("media/") + art_id);
    QImage cover(300, 600, QImage::Format_ARGB32);
    cover.fill(QColor(0x20, 0x80, 0xE0));
    CHECK(cover.save(art_dir + QStringLiteral("/cover.png"), "PNG"));
    QTemporaryFile file_a, file_b;
    CHECK(file_a.open() && file_b.open());

    ThemeFixture f;
    auto* provider = f.base.list->Media();
    f.base.list->SetMediaDirectory(std::filesystem::path(dir.filePath(QStringLiteral("media")).toStdString()));
    f.base.source->AddEntry(LeafRow(file_a.fileName(), QStringLiteral("Art game"), kArt,
                                    QStringLiteral("A synopsis"), {}),
                            f.base.folder);
    f.base.source->AddEntry(
        LeafRow(file_b.fileName(), QStringLiteral("Plain game"), kPlain, {}, {}), f.base.folder);
    constexpr u64 kLate = kProgram + 0x30;
    const QString late_id = QStringLiteral("%1").arg(kLate, 16, 16, QLatin1Char('0')).toUpper();
    CHECK(dir.mkpath(QStringLiteral("media/") + late_id));
    CHECK(cover.save(dir.filePath(QStringLiteral("media/") + late_id + QStringLiteral("/cover.png")), "PNG"));
    QTemporaryFile file_c;
    CHECK(file_c.open());
    f.base.source->AddEntry(
        LeafRow(file_c.fileName(), QStringLiteral("Late game"), kLate, {}, {}), f.base.folder);
    f.base.list->ResetViewMode();
    QApplication::processEvents();

    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "leaves", "name": "Leaves",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {"layout": {"type": "row", "children": [
        {"id": "games", "type": "collection", "view": "grid", "grow": 2},
        {"id": "panel", "type": "details", "grow": 1, "minSize": [240, 0], "children": [
          {"id": "cover", "type": "image", "sources": ["cover"], "minSize": [120, 160]},
          {"type": "text", "field": "title"},
          {"type": "text", "field": "description"},
          {"type": "text", "field": "programId"},
          {"type": "text", "field": "size"},
          {"type": "text", "field": "playTime"},
          {"type": "text", "field": "ordinal"},
          {"type": "actions", "items": ["play"], "emphasis": "primary"}]}]}}
    })json"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic())), package};
    f.host->SetPackages(packages);
    CHECK(f.Apply("leaves"));
    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    CHECK(view != nullptr);
    const auto images = LeavesOf<DesktopTheme::ImageLeaf>(*f.host);
    CHECK(images.size() == 1);
    auto* image = images.front();
    CHECK(image->testAttribute(Qt::WA_TransparentForMouseEvents) && image->focusPolicy() == Qt::NoFocus);
    QToolButton* play = nullptr;
    for (auto* button : f.host->HostWidget()->findChildren<QToolButton*>()) {
        if (button->defaultAction() == f.base.list->PlayAction()) {
            play = button;
        }
    }
    CHECK(play && play->property("themeEmphasis").toString() == QStringLiteral("primary"));

    // A (with art) then B (none) before the event loop runs: A's decode must not reach the leaf.
    std::vector<DesktopTheme::EntrySnapshot> published;
    QObject::connect(f.base.list.get(), &GameList::SelectedEntryChanged, f.base.list.get(),
                     [&](const DesktopTheme::EntrySnapshot& e) { published.push_back(e); });
    const auto discarded_before = provider->DiscardedCount();
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Art game")));
    CHECK(TextFor(*f.host, "title")->Text() == QStringLiteral("Art game"));
    CHECK(TextFor(*f.host, "description")->isVisibleTo(f.host->HostWidget()));
    CHECK(TextFor(*f.host, "programId")->Text() ==
          QStringLiteral("%1").arg(kArt, 16, 16, QLatin1Char('0')).toUpper());
    CHECK(!TextFor(*f.host, "size")->Text().isEmpty() && !TextFor(*f.host, "playTime")->Text().isEmpty());
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Plain game")));
    CHECK(TextFor(*f.host, "title")->Text() == QStringLiteral("Plain game"));
    // A missing synopsis collapses the node.
    CHECK(!TextFor(*f.host, "description")->isVisibleTo(f.host->HostWidget()));
    QTest::qWait(200);
    CHECK(image->Pixmap().isNull() && provider->DiscardedCount() > discarded_before);
    CHECK(published.size() == 2 && published[0].program_id == kArt && published[1].program_id == kPlain);

    // B has no cover: the leaf collapsed (8.8 item 5). Back to A: it shows again and the art ends in the
    // leaf's own size (the first decode is at the size it had before collapsing, the siblings may have
    // moved since), and the entry's ordinal is the visible one.
    CHECK(image->Collapsed() && !image->isVisibleTo(f.host->HostWidget()));
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Art game")));
    CHECK(QTest::qWaitFor([&] {
        const auto shown = image->Pixmap();
        return !shown.isNull() && shown.deviceIndependentSize().height() <= image->height() + 1 &&
               shown.deviceIndependentSize().width() <= image->width() + 1;
    }));
    CHECK(!image->Collapsed() && image->isVisibleTo(f.host->HostWidget()));
    CHECK(TextFor(*f.host, "ordinal")->Text() ==
          QString::number(RowTitled(view, QStringLiteral("Art game")).row() + 1));

    // No selection: every leaf collapses and the art goes.
    view->setCurrentIndex(QModelIndex());
    CHECK(image->Pixmap().isNull() && !TextFor(*f.host, "title")->isVisibleTo(f.host->HostWidget()));

    // A decode still running when the selection empties is dropped, not painted (CancelSlot).
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Late game")));
    view->setCurrentIndex(QModelIndex());
    QTest::qWait(200);
    CHECK(image->Pixmap().isNull());

    // A restored view state (a cancelled preview) publishes the restored entry although the
    // selection signals are blocked while it is restored.
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Plain game")));
    const auto saved = f.base.list->SaveViewState();
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Art game")));
    f.base.list->RestoreViewState(saved);
    CHECK(TextFor(*f.host, "title")->Text() == QStringLiteral("Plain game"));

    // A burst for one slot keeps only the newest request queued.
    {
        QObject burst_owner;
        for (int i = 0; i < 6; ++i) {
            DesktopTheme::MediaRequest request;
            request.receiver = &burst_owner;
            request.slot_id = QStringLiteral("burst");
            request.program_id = kArt;
            request.sources = {"cover"};
            request.logical_width = 40 + i;
            request.logical_height = 40 + i;
            request.callback = [](const DesktopTheme::MediaResult&) {};
            provider->Request(std::move(request));
        }
        CHECK(provider->PendingCount() <= 1);
        provider->CancelSlot(&burst_owner, u"burst");
        CHECK(provider->PendingCount() == 0);
        provider->WaitForDone();
        QApplication::processEvents();
    }

    // A theme swap and back: the new leaves are seeded with the current entry at once.
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Art game")));
    CHECK(f.Apply("classic"));
    CHECK(LeavesOf<DesktopTheme::TextLeaf>(*f.host).empty());
    CHECK(f.Apply("leaves"));
    CHECK(TextFor(*f.host, "title") && TextFor(*f.host, "title")->Text() == QStringLiteral("Art game"));
    auto* image2 = LeavesOf<DesktopTheme::ImageLeaf>(*f.host).front();
    CHECK(QTest::qWaitFor([&] { return !image2->Pixmap().isNull(); }));

    // The search field shows the filter command's shortcut and follows a change of it.
    QAction filter_command(QStringLiteral("Filter"));
    filter_command.setShortcut(QKeySequence(QStringLiteral("Ctrl+F")));
    f.base.list->SetSearchShortcutAction(&filter_command);
    auto* edit = f.base.list->SearchPart()->findChild<QLineEdit*>();
    CHECK(edit && edit->placeholderText().contains(QKeySequence(QStringLiteral("Ctrl+F"))
                                                       .toString(QKeySequence::NativeText)));
    filter_command.setShortcut(QKeySequence());
    CHECK(!edit->placeholderText().contains(QLatin1Char('(')));
    f.base.list->SetSearchShortcutAction(nullptr);

    // Vitrine offline: no logo and no synopsis for the entry, only its title and icon.
    std::ifstream vitrine_file("tools/theme-manifest-harness/fixtures/vitrine.json");
    const std::string vitrine_bytes{std::istreambuf_iterator<char>(vitrine_file),
                                    std::istreambuf_iterator<char>()};
    auto vitrine = ParseOrDie(Json::parse(vitrine_bytes));
    packages.push_back(vitrine);
    f.host->SetPackages(packages);
    // Vitrine is a library layer only: Classic keeps the window.
    CHECK(!f.host->Apply({"classic", "", "vitrine", ""}, QSize(900, 900), QSize(900, 900)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Plain game")));
    CHECK(TextFor(*f.host, "title")->Text() == QStringLiteral("Plain game") &&
          TextFor(*f.host, "title")->isVisibleTo(f.host->HostWidget()));
    CHECK(!TextFor(*f.host, "description")->isVisibleTo(f.host->HostWidget()));
    QWidget* logo = nullptr;
    for (auto* leaf : LeavesOf<DesktopTheme::ImageLeaf>(*f.host)) {
        if (leaf->objectName() == QStringLiteral("logo")) {
            logo = leaf;
        }
    }
    CHECK(logo && static_cast<DesktopTheme::ImageLeaf*>(logo)->Pixmap().isNull());
    // The strip is navigable by the keys the controller router sends.
    const int before_row = view->currentIndex().row();
    view->setFocus();
    QTest::keyClick(view, before_row + 1 < view->model()->rowCount() ? Qt::Key_Right : Qt::Key_Left);
    CHECK(view->currentIndex().row() != before_row);
}

// 4b.3 item 5 (4b-B5): minSize is preferred, so the window shrinks across the breakpoint that folds
// the details panel; a compression below minSize is logged once with its JSON path; the focus in the
// folded panel moves to the collection and the panel stays reachable from the main menu.
// 8.16 items 5 and 7: within each name of a theme's chain the image source order picks between the
// player's files, the scraper's and the package; the Classic icon follows the same order; the six
// metadata texts reach the text leaves; changing the order drops the provider's queue.
void ExerciseMetadataSourceArt() {
    using QtCommon::GameList::MetadataSource;
    constexpr u64 kId = kProgram + 0x816;
    const QString id_text = QStringLiteral("%1").arg(kId, 16, 16, QLatin1Char('0')).toUpper();
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    const QString title_dir = dir.filePath(QStringLiteral("media/") + id_text);
    CHECK(QDir().mkpath(title_dir + QStringLiteral("/scraped")));
    const auto save = [](const QString& path, QColor color) {
        QImage image(16, 16, QImage::Format_ARGB32);
        image.fill(color);
        CHECK(image.save(path, "PNG"));
    };
    save(title_dir + QStringLiteral("/cover.png"), Qt::red);
    save(title_dir + QStringLiteral("/scraped/cover.png"), Qt::blue);
    const QString manual_icon = dir.filePath(QStringLiteral("manual-icon.png"));
    const QString scraped_icon = dir.filePath(QStringLiteral("scraped-icon.png"));
    save(manual_icon, Qt::yellow);
    save(scraped_icon, Qt::cyan);
    const QByteArray nacp_icon = PngBytes(QSize(16, 16), Qt::green);

    {
        DesktopTheme::MediaProvider provider(dir.filePath(QStringLiteral("media")).toStdString());
        QObject receiver;
        const auto color_of = [&](std::vector<std::string> sources, const QString& manual,
                                  const QString& scraped, const QByteArray& bytes) {
            DesktopTheme::MediaResult got;
            bool done = false;
            provider.Request({
                .receiver = &receiver,
                .slot_id = QStringLiteral("order"),
                .program_id = kId,
                .custom_icon_path = manual,
                .scraped_icon_path = scraped,
                .encoded_icon_bytes = bytes,
                .sources = std::move(sources),
                .logical_width = 16,
                .logical_height = 16,
                .callback = [&](const DesktopTheme::MediaResult& result) {
                    got = result;
                    done = true;
                },
            });
            provider.WaitForDone();
            QApplication::processEvents();
            CHECK(done);
            return got.pixmap.isNull() ? QColor() : got.pixmap.toImage().pixelColor(8, 8);
        };
        // Manual and scraped cover both present: the order decides.
        CHECK(color_of({"cover"}, {}, {}, {}) == QColor(Qt::red));
        provider.SetImageSourceOrder({MetadataSource::Scraper, MetadataSource::Manual});
        CHECK(color_of({"cover"}, {}, {}, {}) == QColor(Qt::blue));
        provider.SetImageSourceOrder({MetadataSource::Manual});
        // The theme's order between names stays: logo is missing, then cover from the manual files.
        CHECK(color_of({"logo", "cover"}, {}, {}, {}) == QColor(Qt::red));
        provider.SetImageSourceOrder({MetadataSource::Package});
        CHECK(!color_of({"cover"}, {}, {}, {}).isValid()); // the package has no cover
        // The icon chain: manual, scraper, package by default; each left out is skipped.
        provider.SetImageSourceOrder(QtCommon::GameList::DefaultImageSourceOrder());
        CHECK(color_of({"icon"}, manual_icon, scraped_icon, nacp_icon) == QColor(Qt::yellow));
        CHECK(color_of({"icon"}, {}, scraped_icon, nacp_icon) == QColor(Qt::cyan));
        provider.SetImageSourceOrder({MetadataSource::Package, MetadataSource::Scraper});
        CHECK(color_of({"icon"}, manual_icon, scraped_icon, nacp_icon) == QColor(Qt::green));
        // Only the NACP: its icon comes, unless the package is off.
        provider.SetImageSourceOrder(QtCommon::GameList::DefaultImageSourceOrder());
        CHECK(color_of({"icon"}, {}, {}, nacp_icon) == QColor(Qt::green));
        provider.SetImageSourceOrder({MetadataSource::Manual, MetadataSource::Scraper});
        CHECK(!color_of({"icon"}, {}, {}, nacp_icon).isValid());

        // A new order drops the queue: two decode, the rest wait and are discarded.
        provider.SetImageSourceOrder(QtCommon::GameList::DefaultImageSourceOrder());
        int delivered = 0;
        for (int slot = 0; slot < 6; ++slot) {
            provider.Request({
                .receiver = &receiver,
                .slot_id = QStringLiteral("queue:%1").arg(slot),
                .program_id = kId,
                .sources = {"cover"},
                .logical_width = 40 + slot, // sizes no earlier request cached
                .logical_height = 16,
                .callback = [&](const DesktopTheme::MediaResult&) { ++delivered; },
            });
        }
        CHECK(provider.PendingCount() == 4);
        const auto discarded = provider.DiscardedCount();
        provider.SetImageSourceOrder({MetadataSource::Scraper});
        CHECK(provider.PendingCount() == 0 && provider.DiscardedCount() == discarded + 4);
        provider.WaitForDone();
        QApplication::processEvents();
        CHECK(delivered == 0); // the two running were built for the old order
    }

    // The Classic icon asks through the same provider: the order changes what the entry shows.
    const auto previous_size = UISettings::values.game_icon_size.GetValue();
    UISettings::values.game_icon_size.SetValue(64);
    ThemeFixture f;
    f.base.list->SetMediaDirectory(dir.filePath(QStringLiteral("media")).toStdString());
    const auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "metadata-order", "name": "Metadata order",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {"layout": {"type": "row", "children": [
        {"id": "games", "type": "collection", "view": "grid", "grow": 2},
        {"type": "details", "grow": 1, "children": [
          {"type": "text", "field": "developer"}, {"type": "text", "field": "publisher"},
          {"type": "text", "field": "genre"}, {"type": "text", "field": "releaseDate"},
          {"type": "text", "field": "players"}, {"type": "text", "field": "rating"}]}]}}
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});
    CHECK(f.Apply("metadata-order"));
    auto row = LeafRow(f.base.file.fileName(), QStringLiteral("Ordered"), kId, {}, nacp_icon);
    auto* item = row.front();
    item->setData(QVariant::fromValue(GameListIconSource{{}, nacp_icon, scraped_icon}),
                  GameListItemPath::IconSourceRole);
    item->setData(QStringLiteral("Dev"), GameListItemPath::DeveloperRole);
    item->setData(QStringLiteral("Pub"), GameListItemPath::PublisherRole);
    item->setData(QStringLiteral("Genre"), GameListItemPath::GenreRole);
    item->setData(QStringLiteral("2024-05"), GameListItemPath::ReleaseDateRole);
    item->setData(QStringLiteral("1-4"), GameListItemPath::PlayersRole);
    item->setData(0.9, GameListItemPath::RatingRole);
    f.base.source->AddEntry(row, f.base.folder);
    f.base.list->ResetViewMode();
    const auto icon_color = [](const QStandardItem* entry) {
        const auto pixmap = entry->QStandardItem::data(Qt::DecorationRole).value<QPixmap>();
        return pixmap.isNull() ? QColor() : pixmap.toImage().pixelColor(pixmap.width() / 2,
                                                                       pixmap.height() / 2);
    };
    CHECK(QTest::qWaitFor([&] { return icon_color(item) == QColor(Qt::cyan); }));
    // A new order, then an entry made anew (what the rescan after Configure > UI does).
    f.base.list->SetImageSourceOrder({MetadataSource::Package, MetadataSource::Scraper});
    QTemporaryFile again_file;
    CHECK(again_file.open());
    auto again = LeafRow(again_file.fileName(), QStringLiteral("Again"), kId + 2, {}, nacp_icon);
    again.front()->setData(QVariant::fromValue(GameListIconSource{{}, nacp_icon, scraped_icon}),
                           GameListItemPath::IconSourceRole);
    auto* again_item = again.front();
    f.base.source->AddEntry(again, f.base.folder);
    f.base.list->ResetViewMode();
    CHECK(QTest::qWaitFor([&] { return icon_color(again_item) == QColor(Qt::green); }));

    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    CHECK(view != nullptr);
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Ordered")));
    QApplication::processEvents();
    CHECK(TextFor(*f.host, "developer")->Text() == QStringLiteral("Dev") &&
          TextFor(*f.host, "publisher")->Text() == QStringLiteral("Pub") &&
          TextFor(*f.host, "genre")->Text() == QStringLiteral("Genre") &&
          TextFor(*f.host, "releaseDate")->Text() == QStringLiteral("2024-05") &&
          TextFor(*f.host, "players")->Text() == QStringLiteral("1-4") &&
          TextFor(*f.host, "rating")->Text() == QStringLiteral("4.5/5"));
    CHECK(f.base.list->CurrentEntry().scraped_icon_path == scraped_icon);
    // A field no source had collapses like description.
    QTemporaryFile plain_file;
    CHECK(plain_file.open());
    f.base.source->AddEntry(LeafRow(plain_file.fileName(), QStringLiteral("Plain"), kId + 1, {}, {}),
                            f.base.folder);
    QApplication::processEvents();
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Plain")));
    QApplication::processEvents();
    CHECK(TextFor(*f.host, "rating")->Text().isEmpty() && !TextFor(*f.host, "rating")->isVisible());
    UISettings::values.game_icon_size.SetValue(previous_size);
}

// 8.18: the stars format of the rating draws from the number (whole stars, or halves when a half glyph
// is given), and the icon and prefix of a text collapse with its field.
void ExerciseTextFormat() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString icon_file = dir.filePath(QStringLiteral("players.png"));
    {
        QImage image(QSize(32, 32), QImage::Format_ARGB32);
        image.fill(Qt::red);
        CHECK(image.save(icon_file, "PNG"));
    }
    ThemeFixture f;
    const auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "text-format", "name": "Text format",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {"layout": {"type": "row", "children": [
        {"id": "games", "type": "collection", "view": "list", "grow": 2},
        {"type": "details", "grow": 1, "children": [
          {"id": "whole", "type": "text", "field": "rating", "format": "stars"},
          {"id": "halves", "type": "text", "field": "rating", "format": "stars", "count": 4,
           "glyphs": {"full": "*", "half": "+", "empty": "-"}},
          {"id": "players", "type": "text", "field": "players", "prefix": "Players: ",
           "icon": "package:players.png"}]}]}}
    })json"));
    std::map<std::string, DesktopTheme::ResourceMap> resources;
    resources["text-format"]["package:players.png"] = std::filesystem::path(icon_file.toStdString());
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package}, resources);
    CHECK(f.Apply("text-format"));
    const auto leaf = [&](const char* id) {
        return f.host->HostWidget()->findChild<DesktopTheme::TextLeaf*>(QLatin1String(id));
    };
    CHECK(leaf("whole") != nullptr && leaf("halves") != nullptr && leaf("players") != nullptr);
    CHECK(leaf("players")->IconLabel() != nullptr && !leaf("players")->IconLabel()->pixmap().isNull());
    std::vector<QStandardItem*> items;
    std::vector<std::unique_ptr<QTemporaryFile>> files;
    const auto add = [&](const QString& title, std::optional<double> rating, const QString& players) {
        files.push_back(std::make_unique<QTemporaryFile>());
        CHECK(files.back()->open());
        auto row = LeafRow(files.back()->fileName(), title, kProgram + 0x80 + files.size(), {}, {});
        if (rating) {
            row.front()->setData(*rating, GameListItemPath::RatingRole);
        }
        row.front()->setData(players, GameListItemPath::PlayersRole);
        f.base.source->AddEntry(row, f.base.folder);
    };
    add(QStringLiteral("Zero"), 0.0, QStringLiteral("1-4"));
    add(QStringLiteral("Half"), 0.5, {});
    add(QStringLiteral("Full"), 1.0, {});
    add(QStringLiteral("None"), std::nullopt, {});
    f.base.source->DonePopulating({});
    QApplication::processEvents();
    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    CHECK(view != nullptr);
    if (view == nullptr) {
        return;
    }
    const auto select = [&](const char* title) {
        view->setCurrentIndex(RowTitled(view, QLatin1String(title)));
        QApplication::processEvents();
    };
    const QString full(QChar(0x2605));
    const QString empty(QChar(0x2606));
    select("Zero");
    CHECK(leaf("whole")->Text() == empty.repeated(5) && leaf("halves")->Text() == QStringLiteral("----"));
    CHECK(leaf("players")->Text() == QStringLiteral("Players: 1-4") && leaf("players")->isVisible());
    select("Half");
    // 0.5 of five whole stars rounds up to three; of four with halves it is two exactly.
    CHECK(leaf("whole")->Text() == full.repeated(3) + empty.repeated(2) &&
          leaf("halves")->Text() == QStringLiteral("**--"));
    // No players: the prefix and the icon collapse with the field.
    CHECK(leaf("players")->Text().isEmpty() && !leaf("players")->isVisible() &&
          !leaf("players")->IconLabel()->isVisible());
    select("Full");
    CHECK(leaf("whole")->Text() == full.repeated(5) && leaf("halves")->Text() == QStringLiteral("****"));
    select("None");
    CHECK(!leaf("whole")->isVisible() && !leaf("halves")->isVisible());
    // A half step of its own: 0.35 of four is 2.8 halves, so one star and a half; whole, 1.4 rounds to one.
    CHECK(DesktopTheme::StarText(0.35, 4, {QStringLiteral("*"), QStringLiteral("+"), QStringLiteral("-")}) ==
          QStringLiteral("*+--"));
    CHECK(DesktopTheme::StarText(0.35, 4, {QStringLiteral("*"), QString{}, QStringLiteral("-")}) ==
          QStringLiteral("*---"));
}

void ExerciseNarrowLayout() {
    ThemeFixture f;
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "narrow", "name": "Narrow",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "layout": {"type": "row", "children": [
          {"id": "games", "type": "collection", "view": "grid", "grow": 1, "minSize": [600, 0]},
          {"id": "panel", "type": "details", "minSize": [600, 0], "children": [
            {"type": "text", "field": "title"},
            {"type": "actions", "items": ["play"], "emphasis": "primary"}]}]},
        "breakpoints": [{"maxWidth": 760, "patches": [{"target": "panel", "set": {"visible": false}}]}]
      }
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});
    logged_warnings_cleared();
    f.base.window.resize(1100, 600);
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    CHECK(!f.host->Apply({"narrow", "", "narrow", ""}, f.base.window.size(), f.base.list->size()));
    QTest::qWait(30);
    // Both preferred minimums (1200) do not fit: the layout compresses and says which node, once.
    CHECK(f.host->CompressionWarnings() >= 1 && WarnedAbout("below its minSize 600x0"));
    const int warnings = f.host->CompressionWarnings();
    f.base.window.resize(1110, 600); // same resolved combination and sizes: no second line
    QTest::qWait(30);
    CHECK(f.host->CompressionWarnings() == warnings);
    CHECK(!f.host->DetailsHidden());

    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    view->setCurrentIndex(view->model()->index(0, 0));
    QToolButton* play = nullptr;
    for (auto* button : f.host->HostWidget()->findChildren<QToolButton*>()) {
        if (button->defaultAction() == f.base.list->PlayAction()) {
            play = button;
        }
    }
    CHECK(play != nullptr);
    play->setFocus();
    CHECK(QTest::qWaitFor([&] { return QApplication::focusWidget() == play; }));
    const int applied = f.host->AppliedCount();
    // The window reaches the narrow breakpoint: minSize never pinned its width.
    f.base.window.resize(700, 600);
    QTest::qWait(30);
    CHECK(f.base.window.width() == 700 && f.host->AppliedCount() == applied + 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(QTest::qWaitFor([&] { return QApplication::focusWidget() == f.base.list->CurrentView(); }));
    CHECK(f.host->DetailsHidden() && !TextFor(*f.host, "title")->isVisibleTo(f.host->HostWidget()));
    // On demand: the main menu offers the folded panel, which opens with the selected entry.
    f.host->ShowMainMenu();
    auto* menu = f.host->HostWidget()->findChild<QMenu*>(QStringLiteral("mainMenu"));
    CHECK(menu && menu->findChild<QAction*>(QStringLiteral("showDetails")));
    menu->close();
    auto* popup = f.host->ShowDetails();
    CHECK(popup != nullptr);
    const auto texts = popup->findChildren<DesktopTheme::TextLeaf*>();
    CHECK(texts.size() == 1 && texts.front()->Text() == view->currentIndex().data(GameListItemPath::TitleRole).toString() &&
          texts.front()->isVisibleTo(popup));
    popup->close();
    // Back above the breakpoint: the panel is shown again and the menu entry goes away.
    f.base.window.resize(1100, 600);
    QTest::qWait(30);
    CHECK(!f.host->DetailsHidden());
}

// 4b-D9: the full controller's labels follow a language change; a router built before it does not
// keep the old text.
void ExerciseRouterLabelLanguage() {
    struct Portuguese : QTranslator {
        QString translate(const char*, const char* source, const char*, int) const override {
            return QLatin1String(source) == QLatin1String("D-pad") ? QStringLiteral("Direcional")
                                                                   : QString{};
        }
        bool isEmpty() const override {
            return false;
        }
    };
    QWidget window;
    DesktopTheme::ControllerRouter router(&window, {});
    CHECK(router.ButtonLabel(DesktopTheme::PadButton::Up) == QStringLiteral("D-pad"));
    Portuguese translator;
    CHECK(QCoreApplication::installTranslator(&translator));
    CHECK(router.ButtonLabel(DesktopTheme::PadButton::Up) == QStringLiteral("Direcional") &&
          router.ButtonLabel(DesktopTheme::PadButton::A) == QStringLiteral("A"));
    QCoreApplication::removeTranslator(&translator);
    CHECK(router.ButtonLabel(DesktopTheme::PadButton::Left) == QStringLiteral("D-pad"));
}

// 4b-D6: collapsing a folder or sorting the tree moves the selected game in the visible order
// without a new selection; the `ordinal` leaf follows at once.
void ExerciseTreeOrdinal() {
    ThemeFixture f;
    UISettings::values.game_dirs.append({.path = "/ordinal", .expanded = true});
    auto* second = new GameListDir(UISettings::values.game_dirs.back());
    f.base.source->AddDirEntry(second);
    std::vector<std::unique_ptr<QTemporaryFile>> files;
    const auto add = [&](const char* title, u64 id, GameListDir* folder) {
        files.push_back(std::make_unique<QTemporaryFile>());
        CHECK(files.back()->open());
        f.base.source->AddEntry(LeafRow(files.back()->fileName(), QLatin1String(title), id, {}, {}),
                                folder);
    };
    add("Ordinal a", kProgram + 0x71, f.base.folder);
    add("Ordinal b", kProgram + 0x72, f.base.folder);
    add("Ordinal y", kProgram + 0x74, second);
    add("Ordinal z", kProgram + 0x73, second);
    f.base.source->DonePopulating({});
    QApplication::processEvents();
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "ordinal", "name": "Ordinal",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {"layout": {"type": "row", "children": [
        {"id": "games", "type": "collection", "view": "tree", "grow": 1},
        {"type": "details", "children": [{"type": "text", "field": "ordinal"}]}]}}
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});
    CHECK(f.Apply("ordinal"));
    auto* tree = f.base.list->findChild<GameTree*>();
    CHECK(tree && f.base.list->CurrentView() == tree);
    tree->expandAll();
    tree->sortByColumn(0, Qt::AscendingOrder);
    const auto find = [&](const QString& title) {
        const auto hits = tree->model()->match(tree->model()->index(0, 0), Qt::DisplayRole, title, 1,
                                               Qt::MatchContains | Qt::MatchRecursive);
        CHECK(hits.size() == 1);
        return hits.front();
    };
    tree->setCurrentIndex(find(QStringLiteral("Ordinal z")));
    const QString before = TextFor(*f.host, "ordinal")->Text();
    CHECK(!before.isEmpty() && before == QString::number(f.base.list->CurrentEntry().ordinal));
    // Folding the first folder takes its games out of the visible order ahead of the selection.
    tree->collapse(find(QStringLiteral("Ordinal a")).parent());
    const auto folded = f.base.list->CurrentEntry().ordinal;
    CHECK(QString::number(folded) != before &&
          TextFor(*f.host, "ordinal")->Text() == QString::number(folded));
    tree->expandAll();
    CHECK(TextFor(*f.host, "ordinal")->Text() == before);
    // A new order without a new selection: z goes ahead of y.
    tree->sortByColumn(0, Qt::DescendingOrder);
    CHECK(TextFor(*f.host, "ordinal")->Text() == QString::number(f.base.list->CurrentEntry().ordinal));
    CHECK(TextFor(*f.host, "ordinal")->Text() != before);
}

// 4b-D8, 4b-D7: image leaves hold their own copy of the package files (a reload replaces the host's
// index while old leaves await deletion), and the details popup builds with the live layer's leaf
// context, so a `package:` image loads in it and its panel follows the layer's accent rule (art
// that is not a cover gives no accent: the layer accent).
void ExerciseLeafPackageArt() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    const auto save = [&](const char* name, Qt::GlobalColor color) {
        QImage image(32, 32, QImage::Format_ARGB32);
        image.fill(color);
        CHECK(image.save(dir.filePath(QLatin1String(name)), "PNG"));
        return std::filesystem::path(dir.filePath(QLatin1String(name)).toStdString());
    };
    const auto red = save("red.png", Qt::red);
    const auto blue = save("blue.png", Qt::blue);
    const auto center_of = [](const QPixmap& pixmap) {
        const auto image = pixmap.toImage();
        return image.pixelColor(image.width() / 2, image.height() / 2);
    };

    ThemeFixture f;
    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    CHECK(view && view->model()->rowCount() > 0);
    view->setCurrentIndex(view->model()->index(0, 0));
    const auto entry = f.base.list->CurrentEntry();
    CHECK(entry.valid);

    DesktopTheme::Node node;
    node.kind = DesktopTheme::Kind::Image;
    node.sources = {"package:art.png"};
    DesktopTheme::ResourceMap files{{"package:art.png", red}};
    DesktopTheme::LeafContext context;
    context.media = f.base.list->Media();
    context.resources = files;
    QWidget holder;
    auto* leaf = new DesktopTheme::ImageLeaf(node, context, &holder);
    files["package:art.png"] = blue; // the host's index changes after the leaf was built
    holder.resize(64, 64);
    leaf->resize(64, 64);
    holder.show();
    leaf->Update(entry);
    CHECK(QTest::qWaitFor([&] { return !leaf->Pixmap().isNull(); }));
    CHECK(center_of(leaf->Pixmap()) == QColor(Qt::red));

    // Design 6: a decode in flight when the game starts is dropped; while suspended the leaf asks
    // nothing, and after the resume the same entry at the same size asks again.
    leaf->Update(DesktopTheme::EntrySnapshot{}); // an invalid entry clears the leaf
    leaf->resize(80, 80);
    leaf->Update(entry); // a new size: not in the cache, decoded on the pool
    f.base.list->SuspendForGame();
    const int asked = leaf->Requests();
    leaf->Update(entry);
    CHECK(leaf->Requests() == asked);
    f.base.list->Media()->WaitForDone();
    QApplication::processEvents();
    CHECK(leaf->Pixmap().isNull());
    f.base.list->ResumeAfterGame();
    leaf->Update(entry);
    CHECK(QTest::qWaitFor([&] { return !leaf->Pixmap().isNull(); }));

    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "popart", "name": "Popup art",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "style": {"accent": "#204060", "accentFrom": "cover"},
        "layout": {"type": "row", "children": [
          {"id": "games", "type": "collection", "view": "grid", "grow": 1},
          {"id": "panel", "type": "details", "visible": false, "children": [
            {"type": "image", "sources": ["package:art.png"], "minSize": [48, 48]},
            {"type": "text", "field": "title"}]}]}
      }
    })json"));
    std::map<std::string, DesktopTheme::ResourceMap> resources;
    resources["popart"]["package:art.png"] = red;
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package}, resources);
    f.base.window.resize(900, 600);
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    CHECK(f.Apply("popart"));
    view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    view->setCurrentIndex(view->model()->index(0, 0));
    CHECK(f.host->DetailsHidden());
    auto* popup = f.host->ShowDetails();
    CHECK(popup != nullptr);
    auto* art = popup->findChild<DesktopTheme::ImageLeaf*>();
    CHECK(art != nullptr);
    CHECK(QTest::qWaitFor([&] { return !art->Pixmap().isNull(); }));
    CHECK(center_of(art->Pixmap()) == QColor(Qt::red));
    auto* panel = art->parentWidget();
    CHECK(panel && panel->property("themeDetails").toBool() &&
          panel->property("themeAccent").toString() == QStringLiteral("#204060"));
    popup->close();
}

// 4b.3 item 3 (4b-B3): row fields read from their own columns and the visible order, cover cards with
// the icon as fallback in the card's own size, and a text-only composition that asks for no art.
void ExerciseThemedViews() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    constexpr u64 kCover = kProgram + 0x40;
    constexpr u64 kIconOnly = kProgram + 0x50;
    const QString cover_id = QStringLiteral("%1").arg(kCover, 16, 16, QLatin1Char('0')).toUpper();
    CHECK(dir.mkpath(QStringLiteral("media/") + cover_id));
    QImage cover(300, 600, QImage::Format_ARGB32);
    cover.fill(QColor(0xC0, 0x30, 0x30));
    CHECK(cover.save(dir.filePath(QStringLiteral("media/") + cover_id + QStringLiteral("/cover.png")), "PNG"));

    ThemeFixture f;
    auto* provider = f.base.list->Media();
    f.base.list->SetMediaDirectory(std::filesystem::path(dir.filePath(QStringLiteral("media")).toStdString()));
    // A second folder: the tree has two branches and the ordinal runs across both.
    UISettings::values.game_dirs.append({.path = "/more", .expanded = true});
    auto* second = new GameListDir(UISettings::values.game_dirs[1]);
    f.base.source->AddDirEntry(second);
    // Paths and titles sort the same way, so "Beta match" is the third row of its folder whatever
    // the sort column; two filtered entries ahead of it make its row differ from its visible position.
    const auto game_path = [&](const char* name) { return dir.filePath(QLatin1String(name)); };
    const auto icon = PngBytes(QSize(48, 48), QColor(Qt::yellow));
    f.base.source->AddEntry(LeafRow(game_path("a1.nsp"), QStringLiteral("Alpha match"), kCover, {}, {}), f.base.folder);
    f.base.source->AddEntry(LeafRow(game_path("a2.nsp"), QStringLiteral("Alpha other"), kProgram + 0x41, {}, {}), f.base.folder);
    f.base.source->AddEntry(LeafRow(game_path("b1.nsp"), QStringLiteral("Beta aaa"), kProgram + 0x52, {}, {}), second);
    f.base.source->AddEntry(LeafRow(game_path("b2.nsp"), QStringLiteral("Beta abc"), kProgram + 0x53, {}, {}), second);
    f.base.source->AddEntry(LeafRow(game_path("b3.nsp"), QStringLiteral("Beta match"), kIconOnly, {}, icon), second);
    f.base.source->AddEntry(LeafRow(game_path("b4.nsp"), QStringLiteral("Beta other"), kProgram + 0x51, {}, {}), second);
    f.base.source->DonePopulating({});
    QApplication::processEvents();
    f.base.list->findChild<GameTree*>()->sortByColumn(0, Qt::AscendingOrder);

    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "themed", "name": "Themed",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "style": {"accent": "#3355ff", "accentGradient": ["#3355ff", "#aa22ff"], "focusGlow": 6},
        "layout": {"type": "row", "children": [
          {"id": "games", "type": "collection", "view": "tree", "grow": 1, "cardRows": true,
           "rowFields": [{"field": "title"}, {"field": "ordinal", "align": "end"},
                         {"field": "size", "line": 2}, {"field": "playTime", "line": 2, "align": "end"}]},
          {"id": "panel", "type": "details", "children": [
            {"type": "image", "sources": ["cover", "icon"]}, {"type": "text", "field": "ordinal"}]}]},
        "variants": {
          "cards": [{"target": "games", "set": {"view": "grid", "rowFields": [{"field": "title"}]}}],
          "strip": [{"target": "games", "set": {"view": "carousel", "rowFields": [{"field": "title"}]}}],
          "titles": [{"target": "games", "set": {"view": "list", "rowFields": [{"field": "title"}]}},
                     {"target": "panel", "set": {"visible": false}}],
          "icons": [{"target": "games", "set": {"view": "list",
                     "rowFields": [{"field": "icon", "size": 40}, {"field": "title"}]}}]
        }
      }
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});

    // Tree: the filter leaves one game per branch; the ordinal counts only the games it shows.
    CHECK(f.Apply("themed"));
    auto* tree = f.base.list->findChild<GameTree*>();
    CHECK(f.base.list->CurrentView() == tree);
    auto* rows = qobject_cast<GameRowDelegate*>(tree->itemDelegateForColumn(0));
    CHECK(rows != nullptr && rows->Style().card_rows);
    // 4b-D3: the selected text is resolved over the whole gradient, from the layer's text and card.
    CHECK(rows->Style().gradient && rows->Style().on_gradient.isValid() &&
          (rows->Style().on_gradient == rows->Style().text ||
           rows->Style().on_gradient == rows->Style().surface));
    f.base.list->findChild<QLineEdit*>()->setText(QStringLiteral("match"));
    QApplication::processEvents();
    QModelIndex beta;
    for (int r = 0; r < f.base.source->rowCount(); ++r) {
        const auto folder = f.base.source->index(r, 0);
        for (int c = 0; c < f.base.source->rowCount(folder); ++c) {
            const auto game = f.base.source->index(c, 0, folder);
            if (game.data(GameListItemPath::TitleRole).toString() == QStringLiteral("Beta match")) {
                beta = game;
            }
        }
    }
    CHECK(beta.isValid() && !tree->isRowHidden(beta.row(), beta.parent()) && beta.row() + 1 != 2);
    const auto lines = rows->LineTexts(beta);
    // "Sample" (first folder) is filtered out; Alpha match is 1, Beta match is 2.
    CHECK(lines.size() == 2 && lines[0] == QStringLiteral("Beta match\t2") &&
          lines[1].startsWith(QStringLiteral("3.0 MiB\t")) && lines[1].size() > 8);
    tree->setCurrentIndex(beta);
    CHECK(f.base.list->CurrentEntry().ordinal == 2 && TextFor(*f.host, "ordinal")->Text() == QStringLiteral("2"));
    // A folder row keeps its own text.
    CHECK(rows->LineTexts(beta.parent())[0] == beta.parent().data(Qt::DisplayRole).toString());
    // The selected card background is rendered once and then reused.
    tree->viewport()->repaint();
    const int renders = rows->Decor().Renders();
    tree->viewport()->repaint();
    CHECK(renders > 0 && rows->Decor().Renders() == renders);
    f.base.list->findChild<QLineEdit*>()->clear();
    QApplication::processEvents();

    // Cover cards: the cover in the card's art size (proportion kept), the icon where there is no cover.
    const auto card_art = [&](const char* title) {
        auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
        return RowTitled(view, QString::fromLatin1(title)).data(GameListItemPath::ArtRole).value<QPixmap>();
    };
    for (const char* variant : {"cards", "strip"}) {
        CHECK(f.Apply("themed", variant));
        auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
        CHECK(view == (std::string_view(variant) == "cards"
                           ? static_cast<QAbstractItemView*>(f.base.list->findChild<GameGrid*>())
                           : f.base.list->findChild<GameCarousel*>()));
        auto* card = std::string_view(variant) == "cards" ? f.base.list->findChild<GameGrid*>()->Card()
                                                           : f.base.list->findChild<GameCarousel*>()->Card();
        const QSize art = card->ArtSize();
        CHECK(QTest::qWaitFor([&] { return !card_art("Alpha match").isNull() && !card_art("Beta match").isNull(); }));
        const QSizeF cover_size = card_art("Alpha match").deviceIndependentSize();
        // 300x600 contained in the portrait art box: the full height, half as wide.
        CHECK(std::abs(cover_size.height() - art.height()) <= 1 &&
              std::abs(cover_size.width() - art.height() / 2.0) <= 1.5);
        CHECK(card_art("Beta match").toImage().pixelColor(card_art("Beta match").width() / 2,
                                                          card_art("Beta match").height() / 2) ==
              QColor(Qt::yellow));
    }

    // `titles`: text rows without an icon field and the panel folded: no request at all.
    CHECK(f.Apply("themed", "titles"));
    QTest::qWait(30);
    const auto requests = provider->RequestCount();
    auto* list = f.base.list->findChild<GameRowList*>();
    CHECK(f.base.list->CurrentView() == list && list->Delegate()->LineTexts(list->model()->index(0, 0)).size() == 1);
    for (int row = 0; row < list->model()->rowCount(); ++row) {
        list->setCurrentIndex(list->model()->index(row, 0));
    }
    list->scrollToBottom();
    QTest::qWait(50);
    CHECK(provider->RequestCount() == requests);

    // `icons`: the text list asks for the icon at the field's own size.
    CHECK(f.Apply("themed", "icons"));
    CHECK(QTest::qWaitFor([&] { return !card_art("Beta match").isNull(); }));
    CHECK(std::max(card_art("Beta match").deviceIndependentSize().width(),
                   card_art("Beta match").deviceIndependentSize().height()) <= 40.5);
    UISettings::values.game_dirs.removeLast();
}

// 4b.3 item 4 (4b-B4, 4b-D1): one geometry for painting, hit-test, visualRect, navigation, cursor
// restoration and the context menu of the projective carousel, with the accumulated angle clamped.
void ExerciseDepthCarousel() {
    ThemeFixture f;
    std::vector<std::unique_ptr<QTemporaryFile>> files;
    for (int i = 0; i < 7; ++i) {
        files.push_back(std::make_unique<QTemporaryFile>());
        CHECK(files.back()->open());
        f.base.source->AddEntry(LeafRow(files.back()->fileName(), QStringLiteral("Strip %1").arg(i),
                                        kProgram + 0x100 + static_cast<u64>(i), {}, {}),
                                f.base.folder);
    }
    f.base.source->DonePopulating({});
    QApplication::processEvents();
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "depth", "name": "Depth",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "style": {"surface": "#202020", "border": "#ff0000"},
        "layout": {"type": "collection", "id": "strip", "view": "carousel", "focusAnchor": 0.3,
                   "neighborScale": 0.8, "overlap": 0.3, "visibleNeighbors": 3, "tilt": 0, "tiltStep": 45,
                   "rowFields": [{"field": "title"}]},
        "variants": {"flat": [{"target": "strip", "set": {"focusAnchor": 0.5, "neighborScale": 1,
                                                          "overlap": 0, "tiltStep": 0}}]}
      }
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});
    f.base.window.resize(1200, 500);
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    f.base.list->SetReduceMotion(true);
    CHECK(f.Apply("depth"));
    auto* strip = f.base.list->findChild<GameCarousel*>();
    CHECK(f.base.list->CurrentView() == strip && strip->DepthMode());
    // 8.14: the depth strip is not a widget of its own: no frame, no scrollbar (the background: below).
    CHECK(strip->frameShape() == QFrame::NoFrame && strip->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff &&
          strip->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);
    // The theme's rule for item views (a border and a fill) does not box the strip: its viewport is the
    // whole widget and a point away from every card is transparent, so the art behind shows.
    const auto away = [&] { return strip->grab().toImage().pixelColor(2, 2); };
    CHECK(strip->viewport()->geometry() == strip->rect() && away().alpha() == 0);
    auto* model = strip->model();
    CHECK(model->rowCount() >= 8);
    strip->setCurrentIndex(model->index(3, 0));
    CHECK(strip->Position() == 3.0); // reduced motion: at once

    // 0 + 2 x 45 = 90 degrees would be edge-on: clamped to 60, still invertible.
    const auto far = strip->ItemGeometry(5);
    CHECK(far.angle == GameCarousel::MaxAngle && far.transform.isInvertible());
    CHECK(strip->ItemGeometry(4).angle == 45.0 && strip->ItemGeometry(1).angle == -GameCarousel::MaxAngle);
    // The hierarchy holds: the focused card is the largest.
    CHECK(strip->visualRect(model->index(3, 0)).height() > strip->visualRect(model->index(4, 0)).height());

    // Painting order: far to near, the lower row first on a tie, the focused card last.
    const auto order = strip->PaintOrder();
    CHECK(!order.empty() && order.back() == 3);
    for (std::size_t i = 1; i < order.size(); ++i) {
        const double previous = std::abs(order[i - 1] - 3.0);
        const double current = std::abs(order[i] - 3.0);
        CHECK(previous > current || (previous == current && order[i - 1] < order[i]));
    }
    // Every card answers on its projected centre, and the menu point is that centre.
    for (const int row : order) {
        CHECK(strip->indexAt(strip->ProjectedCenter(model->index(row, 0))).row() == row);
    }
    // A point inside the bounding rectangle of the tilted card but outside its projected polygon
    // never selects it; a point inside the polygon and under no nearer card does.
    const auto polygon_of = [&](int row) {
        const auto g = strip->ItemGeometry(row);
        return g.transform.map(QPolygonF(g.local));
    };
    const QRect bounds = strip->visualRect(model->index(5, 0));
    bool outside_checked = false;
    bool inside_checked = false;
    bool overlap_checked = false;
    for (int y = bounds.top(); y <= bounds.bottom(); y += 3) {
        for (int x = bounds.left(); x <= bounds.right(); x += 3) {
            const QPoint point(x, y);
            const bool in5 = polygon_of(5).containsPoint(point, Qt::OddEvenFill);
            const bool under_nearer = polygon_of(4).containsPoint(point, Qt::OddEvenFill) ||
                                      polygon_of(3).containsPoint(point, Qt::OddEvenFill);
            if (!in5) {
                outside_checked = true;
                CHECK(strip->indexAt(point).row() != 5);
            } else if (!under_nearer) {
                inside_checked = true;
                CHECK(strip->indexAt(point).row() == 5);
            }
        }
    }
    // Where the focused card overlaps its neighbour, the focused one (painted later) takes the click.
    const QRect neighbour = strip->visualRect(model->index(4, 0));
    for (int y = neighbour.top(); y <= neighbour.bottom(); y += 3) {
        for (int x = neighbour.left(); x <= neighbour.right(); x += 3) {
            const QPoint point(x, y);
            if (polygon_of(4).containsPoint(point, Qt::OddEvenFill) &&
                polygon_of(3).containsPoint(point, Qt::OddEvenFill)) {
                overlap_checked = true;
                CHECK(strip->indexAt(point).row() == 3);
            }
        }
    }
    CHECK(outside_checked && inside_checked && overlap_checked);

    // Keyboard and controller move one entry at a time; Home and End go to the ends.
    strip->setFocus();
    QTest::keyClick(strip, Qt::Key_Right);
    CHECK(strip->currentIndex().row() == 4 && strip->Position() == 4.0);
    QTest::keyClick(strip, Qt::Key_Home);
    CHECK(strip->currentIndex().row() == 0);
    QTest::keyClick(strip, Qt::Key_End);
    CHECK(strip->currentIndex().row() == model->rowCount() - 1);
    QTest::keyClick(strip, Qt::Key_Up); // one row of entries: no move
    CHECK(strip->currentIndex().row() == model->rowCount() - 1);
    QTest::keyClick(strip, Qt::Key_Home);
    QTest::keyClick(strip, Qt::Key_PageDown); // a page is the visible neighbours of one side
    CHECK(strip->currentIndex().row() == 3);
    DesktopTheme::ControllerRouter::Env env;
    env.fallback = [&] { return f.base.list->CurrentView(); };
    DesktopTheme::ControllerRouter router(&f.base.window, env);
    router.Press(DesktopTheme::PadButton::Left, true);
    router.Press(DesktopTheme::PadButton::Left, false);
    CHECK(strip->currentIndex().row() == 2);

    // The context menu opens on the selected entry, whatever overlaps its rectangle.
    strip->setCurrentIndex(model->index(2, 0));
    const auto expected_path = model->index(2, 0).data(GameListItemPath::FullPathRole).toString();
    QTimer::singleShot(0, strip, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        CHECK(menu != nullptr);
        for (auto* action : menu->actions()) {
            if (action->text() == QObject::tr("Start Game")) {
                action->trigger();
            }
        }
        menu->close();
    });
    const auto boots_before = f.base.boots.size();
    f.base.list->OpenCurrentContextMenu();
    CHECK(f.base.boots.size() == boots_before + 1 && f.base.boots.back().first == expected_path);
    f.base.list->RestoreAfterLaunch();

    // Rendered cards: the band only, under the byte budget, and reused while nothing changes.
    strip->viewport()->repaint();
    const int renders = strip->CardRenders();
    strip->viewport()->repaint();
    CHECK(renders > 0 && strip->CardRenders() == renders && strip->CacheBytes() <= GameCarousel::MaxCacheBytes);
    // Art arriving for a card renders it again.
    QPixmap arrived(8, 8);
    arrived.fill(Qt::darkCyan);
    f.base.source->setData(qobject_cast<QAbstractProxyModel*>(model)->mapToSource(model->index(2, 0)),
                           arrived, GameListItemPath::ArtRole);
    strip->viewport()->repaint();
    CHECK(strip->CardRenders() > renders);

    // Flat variant and back: the same selection, the plain strip's geometry, then depth again.
    CHECK(f.Apply("depth", "flat"));
    CHECK(!strip->DepthMode() && strip->currentIndex().row() == 2);
    // The flat strip keeps its scrollbar (still without a frame).
    CHECK(strip->frameShape() == QFrame::NoFrame && strip->horizontalScrollBarPolicy() == Qt::ScrollBarAsNeeded);
    CHECK(strip->viewport()->geometry().left() == 0 && away().alpha() == 255); // the flat strip keeps the fill
    const QRect flat_rect = strip->visualRect(model->index(2, 0));
    CHECK(strip->indexAt(flat_rect.center()).row() == 2 && strip->ItemGeometry(2).transform.isIdentity());
    // With motion on, the restored cursor still settles at once (a restore is a jump).
    f.base.list->SetReduceMotion(false);
    CHECK(f.Apply("depth"));
    CHECK(strip->DepthMode() && strip->currentIndex().row() == 2 && strip->Position() == 2.0);

    // Without reduced motion the move animates, and hit-testing follows what is painted meanwhile.
    strip->setCurrentIndex(model->index(4, 0));
    CHECK(strip->Position() < 4.0);
    QTest::qWait(40);
    const double midway = strip->Position();
    if (midway > 2.0 && midway < 4.0) {
        const int nearest = static_cast<int>(std::lround(midway));
        CHECK(strip->indexAt(strip->ProjectedCenter(model->index(nearest, 0))).row() == nearest);
    }
    CHECK(QTest::qWaitFor([&] { return strip->Position() == 4.0; }));
    // A restored view state is a jump even with motion on.
    const auto saved = f.base.list->SaveViewState();
    strip->setCurrentIndex(model->index(6, 0));
    CHECK(QTest::qWaitFor([&] { return strip->Position() == 6.0; }));
    f.base.list->RestoreViewState(saved);
    CHECK(strip->currentIndex().row() == 4 && strip->Position() == 4.0);

    // 4b-D5: a long animated jump leaves the new current card outside the band; the menu still
    // opens on it (the strip settles first), not on the viewport corner.
    strip->setCurrentIndex(model->index(0, 0));
    CHECK(QTest::qWaitFor([&] { return strip->Position() == 0.0; }));
    strip->setCurrentIndex(model->index(6, 0));
    CHECK(!strip->ItemGeometry(6).visible);
    const auto jumped_path = model->index(6, 0).data(GameListItemPath::FullPathRole).toString();
    QTimer::singleShot(0, strip, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        CHECK(menu != nullptr);
        for (auto* action : menu->actions()) {
            if (action->text() == QObject::tr("Start Game")) {
                action->trigger();
            }
        }
        menu->close();
    });
    const auto boots_jump = f.base.boots.size();
    f.base.list->OpenCurrentContextMenu();
    CHECK(f.base.boots.size() == boots_jump + 1 && f.base.boots.back().first == jumped_path);
    f.base.list->RestoreAfterLaunch();
    f.base.list->SetReduceMotion(true);

    // 4b-B9: a filter resets the projection, so row 0 holds another game; the band must paint the
    // same frame as with a cleared cache, never the card rendered for the old entry of that row.
    strip->setCurrentIndex(model->index(0, 0));
    strip->viewport()->repaint();
    auto* filter = f.base.list->findChild<QLineEdit*>();
    CHECK(filter != nullptr);
    filter->setText(QStringLiteral("Strip 4"));
    QApplication::processEvents();
    CHECK(model->rowCount() >= 1 &&
          model->index(0, 0).data(Qt::DisplayRole).toString().contains(QStringLiteral("Strip 4")));
    strip->setCurrentIndex(model->index(0, 0));
    const QImage filtered = strip->viewport()->grab().toImage();
    QEvent restyle(QEvent::StyleChange); // drops every rendered card
    QApplication::sendEvent(strip, &restyle);
    CHECK(strip->CacheBytes() == 0);
    CHECK(strip->viewport()->grab().toImage() == filtered);
    filter->clear();
    QApplication::processEvents();
}

// 4b.3 item 5 (4b-D2): the generated sheet paints the primary button with the gradient only when one
// text color reaches AA on both ends; a light-to-dark gradient gets the solid accent.
// The bounding box of the pixels that satisfy `pick`, in the image's own pixels; null when none.
template <typename Pick>
QRect BoundsOf(const QImage& image, Pick pick) {
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (pick(image.pixelColor(x, y), y)) {
                bounds = bounds.isNull() ? QRect(x, y, 1, 1) : bounds.united(QRect(x, y, 1, 1));
            }
        }
    }
    return bounds;
}

// 8.14: a cover card with a focus glow keeps its art and title inside the body, selected or not. The
// glow's room is inside the cell, around the body: the art never touches the border, the title never
// crosses the bottom edge, and the body does not move when the glow appears.
// 8.8 item 4: cardSize. "fit" makes the strip's card as tall as the strip and its art follows a
// resize; a number is the art's width; without it the player's icon size stays in charge.
void ExerciseCardSize() {
    ThemeFixture f;
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "sized", "name": "Sized",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {"style": {"focusGlow": 6},
                  "layout": {"type": "column", "children": [
        {"id": "strip", "type": "collection", "view": "carousel", "grow": 1, "cardSize": "fit",
         "rowFields": [{"field": "title"}]}]},
                  "variants": {"fixed": [{"target": "strip", "set": {"view": "grid", "cardSize": 72}}],
                               "plain": [{"target": "strip", "set": {"cardSize": 120}}],
                               "icons": [{"target": "strip", "set": {"cardSize": 72,
                                   "rowFields": [{"field": "icon"}, {"field": "title"}]}}]}}
    })json"));
    std::vector<DesktopTheme::Manifest> packages{ParseOrDie(Json::parse(ShippedClassic())), package};
    f.host->SetPackages(packages);
    f.base.window.resize(900, 400);
    CHECK(f.Apply("sized"));
    QApplication::processEvents();
    auto* strip = qobject_cast<GameCarousel*>(f.base.list->CurrentView());
    CHECK(strip != nullptr);
    if (strip == nullptr) {
        return;
    }
    const auto fills = [&] {
        const int cell = strip->viewport()->height() - 16;
        return strip->Card()->ThemedContentSize(strip->font()).height() == cell;
    };
    const QSize low = strip->Card()->ArtSize();
    CHECK(fills() && low.width() == low.height() * 3 / 4);
    f.base.window.resize(900, 700);
    QApplication::processEvents();
    const QSize tall = strip->Card()->ArtSize();
    CHECK(fills() && tall.height() > low.height() + 200);
    // The art is asked for again at the new size (the demand names the art's size).
    CHECK(f.base.list->ArtDemand().find(std::to_string(tall.width()) + "x" + std::to_string(tall.height())) !=
          std::string::npos);
    // A number is the art's width; the icon size setting no longer matters.
    const auto saved = UISettings::values.game_icon_size.GetValue();
    UISettings::values.game_icon_size = 256;
    CHECK(f.Apply("sized", "plain"));
    QApplication::processEvents();
    strip = qobject_cast<GameCarousel*>(f.base.list->CurrentView());
    CHECK(strip && strip->Card()->ArtSize() == QSize(120, 160));
    CHECK(f.Apply("sized", "fixed"));
    QApplication::processEvents();
    auto* grid = qobject_cast<GameGrid*>(f.base.list->CurrentView());
    CHECK(grid && grid->Card()->ArtSize() == QSize(72, 96));
    CHECK(f.base.list->ArtDemand().ends_with("|cover|icon"));
    // An `icon` field makes the card's art the square icon, asked for alone.
    CHECK(f.Apply("sized", "icons"));
    QApplication::processEvents();
    strip = qobject_cast<GameCarousel*>(f.base.list->CurrentView());
    CHECK(strip && strip->Card()->ArtSize() == QSize(72, 72));
    CHECK(f.base.list->ArtDemand().find("72x72") != std::string::npos && f.base.list->ArtDemand().ends_with("|icon") &&
          f.base.list->ArtDemand().find("cover") == std::string::npos);
    UISettings::values.game_icon_size = saved;
    CHECK(f.Apply("classic"));
}

// 8.8 item 3: a collection's artRadius cuts the corners of each card's art, and only the art's.
void ExerciseCardArtCorners() {
    CardStyle style;
    style.fields = {{.field = "title", .line = 1}};
    style.surface = QColor(0x20, 0x20, 0x20);
    style.border = QColor(0x50, 0x50, 0x50);
    style.text = Qt::white;
    style.text_muted = Qt::gray;
    style.accent = QColor(0xff, 0xb8, 0x4d);
    GameCard card;
    QStandardItemModel model;
    auto* item = new QStandardItem;
    item->setData(QStringLiteral("Title"), GameListItemPath::TitleRole);
    model.appendRow(item);
    const auto render = [&](int radius) {
        style.art_radius = radius;
        card.SetStyle(style);
        QPixmap art(card.ArtSize());
        art.fill(Qt::magenta);
        item->setData(art, GameListItemPath::ArtRole);
        const QSize content = card.ThemedContentSize(QFont()) + QSize(16, 16);
        card.setSize(content, content, 0, 0);
        QImage image(content, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.rect = QRect(QPoint(0, 0), content);
        option.font = QFont();
        card.paint(&painter, option, model.index(0, 0));
        painter.end();
        return image;
    };
    const auto magenta = [](const QColor& c, int) { return c == QColor(Qt::magenta); };
    const QImage square = render(0);
    const QImage round = render(12);
    const QRect art = BoundsOf(square, magenta);
    CHECK(!art.isNull() && BoundsOf(round, magenta) == art);
    CHECK(square.pixelColor(art.topLeft()) == QColor(Qt::magenta) && round.pixelColor(art.topLeft()) != QColor(Qt::magenta) &&
          round.pixelColor(art.bottomRight()) != QColor(Qt::magenta) && round.pixelColor(art.center()) == QColor(Qt::magenta));
    // Outside the art the card is the same.
    CHECK(square.pixelColor(art.left() - 4, art.top() - 4) == round.pixelColor(art.left() - 4, art.top() - 4));
}

void ExerciseCardGlowRoom() {
    constexpr int kGlow = 8;
    CardStyle style;
    style.fields = {{.field = "title", .line = 1}};
    style.surface = QColor(0x20, 0x20, 0x20);
    style.border = QColor(0x50, 0x50, 0x50);
    style.text = Qt::white;
    style.text_muted = Qt::gray;
    style.accent = QColor(0xff, 0xb8, 0x4d);
    style.radius = 6;
    style.glow = kGlow;
    GameCard card;
    card.SetStyle(style);
    const QFont font;
    const QSize art_size = card.ArtSize();
    const QSize content = card.ThemedContentSize(font) + QSize(16, 16);
    CHECK(content.width() >= art_size.width() + 16 + 2 * kGlow); // the glow adds to the cell, not to the art's share
    card.setSize(content, content, 0, 0);
    QStandardItemModel model;
    auto* item = new QStandardItem;
    QPixmap art(art_size);
    art.fill(Qt::magenta);
    item->setData(QStringLiteral("A title long enough to be elided at the card's width"),
                  GameListItemPath::TitleRole);
    item->setData(art, GameListItemPath::ArtRole);
    model.appendRow(item);
    const auto render = [&](bool selected) {
        QImage image(content, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.rect = QRect(QPoint(0, 0), content);
        option.font = font;
        option.state = selected ? QStyle::State_Selected : QStyle::State_None;
        card.paint(&painter, option, model.index(0, 0));
        painter.end();
        return image;
    };
    const auto opaque = [](const QColor& c) { return c.alpha() == 255; };
    const QImage selected = render(true);
    const QImage plain = render(false);
    // The body is what is opaque: the glow around it is partly transparent.
    const QRect outline = BoundsOf(selected, [&](const QColor& c, int) { return opaque(c); });
    const QRect art_bounds = BoundsOf(selected, [&](const QColor& c, int) { return c == QColor(Qt::magenta); });
    CHECK(!outline.isNull() && !art_bounds.isNull());
    // The card margin (8) keeps the art off the border, on the sides and on top, with a pixel to spare.
    CHECK(art_bounds.left() >= outline.left() + 7 && art_bounds.right() <= outline.right() - 7 &&
          art_bounds.top() >= outline.top() + 7);
    const QRect title_bounds = BoundsOf(selected, [&](const QColor& c, int y) {
        return y > art_bounds.bottom() && c.alpha() == 255 && c.value() < 90;
    });
    CHECK(!title_bounds.isNull() && title_bounds.bottom() <= outline.bottom() - 3 &&
          title_bounds.left() >= outline.left() + 7 && title_bounds.right() <= outline.right() - 7);
    // The body keeps its rectangle when the glow appears (the unselected one has no glow around it).
    const QRect body = BoundsOf(plain, [&](const QColor& c, int) { return opaque(c); });
    CHECK(!body.isNull() && std::abs(body.left() - outline.left()) <= 2 && std::abs(body.top() - outline.top()) <= 2 &&
          std::abs(body.right() - outline.right()) <= 2 && std::abs(body.bottom() - outline.bottom()) <= 2);
    // The title is elided inside the body, not clipped by it.
    CHECK(title_bounds.width() < art_bounds.width() + 8);
}

void ExercisePrimaryContrast() {
    const auto sheet_for = [](const char* style) {
        const auto manifest = ParseOrDie(Json::parse(std::string(R"({"formatVersion": 1, "id": "p",
            "name": "P", "library": {"layout": {"type": "collection", "view": "grid"}, "style": )") +
                                                     style + "}}"));
        const auto resolved = DesktopTheme::ResolveStyle(manifest.library->style,
                                                         DesktopTheme::StyleBase{});
        const QString sheet = DesktopTheme::StyleApplier::MakeStyleSheet(resolved, std::nullopt);
        const auto at = sheet.indexOf(QStringLiteral("QToolButton[themeEmphasis=\"primary\"]"));
        CHECK(at >= 0);
        return sheet.mid(at, sheet.indexOf(QLatin1Char('}'), at) - at);
    };
    const auto dark = sheet_for(R"({"accent": "#1d3fae", "accentGradient": ["#1d3fae", "#4b1d9e"]})");
    CHECK(dark.contains(QStringLiteral("qlineargradient")) &&
          dark.contains(QStringLiteral("color: rgba(255, 255, 255, 255)")));
    const auto split = sheet_for(R"({"accent": "#2050c0", "accentGradient": ["#ffffff", "#000000"]})");
    CHECK(!split.contains(QStringLiteral("qlineargradient")) &&
          split.contains(QStringLiteral("background: rgba(32, 80, 192, 255)")));
    // 4b-D3: black reads on both ends of this gradient (4.9 and 4.8) but not in its middle (2.9):
    // the sampled gradient refuses it, and no other candidate reaches AA, so the accent is solid.
    const DesktopTheme::Rgba black{0, 0, 0, 255};
    const DesktopTheme::Rgba white{255, 255, 255, 255};
    const DesktopTheme::Rgba pink{0xf2, 0x02, 0x53, 255};
    const DesktopTheme::Rgba green{0x0e, 0x8b, 0x34, 255};
    CHECK(DesktopTheme::ContrastRatio(pink, black) >= DesktopTheme::MinimumContrast &&
          DesktopTheme::ContrastRatio(green, black) >= DesktopTheme::MinimumContrast &&
          DesktopTheme::GradientContrast(pink, green, black) < 3.0);
    const auto middle = sheet_for(R"({"text": "#000000", "surface": "#000000", "accent": "#1d3fae",
                                      "accentGradient": ["#f20253", "#0e8b34"]})");
    CHECK(!middle.contains(QStringLiteral("qlineargradient")));
    // Selected cards and rows: the text that reads best over the whole gradient, which is not the
    // one that reads best on its first stop.
    const DesktopTheme::Rgba grey{0x80, 0x80, 0x80, 255};
    const std::array<DesktopTheme::Rgba, 2> on{black, white};
    CHECK(DesktopTheme::ContrastRatio(grey, black) > DesktopTheme::ContrastRatio(grey, white));
    const auto chosen = DesktopTheme::BestOnGradient(grey, black, on);
    CHECK(chosen.r == 255 && chosen.g == 255 && chosen.b == 255);
}

QImage Solid(QSize size, QColor color) {
    QImage image(size, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

// 4b.3 item 6 (4b-B7): the hint bar shows what the router would do with the focus where it is, follows
// a change of focus and of mapping, and decorative art over the collection takes no click or focus.
void ExerciseHintsAndDecoration() {
    ThemeFixture f;
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "hinted", "name": "Hinted",
      "ui": {"layout": {"type": "column", "children": [
        {"type": "libraryHost", "grow": 1}, {"id": "bar", "type": "hints"}]}},
      "library": {"layout": {"type": "stack", "children": [
        {"id": "games", "type": "collection", "view": "grid"},
        {"id": "art", "type": "image", "sources": ["cover", "icon", "package:art.png"]}]}}
    })json"));
    // The fixture's game has no art of its own: the package's file keeps the image shown (an image
    // without any source collapses, 8.8 item 5).
    QTemporaryDir art_dir;
    CHECK(art_dir.isValid());
    const QString art_file = QDir(art_dir.path()).filePath(QStringLiteral("art.png"));
    CHECK(Solid(QSize(32, 32), QColor(0x30, 0x60, 0x90)).save(art_file, "PNG"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package},
                        {{"hinted", {{"package:art.png", std::filesystem::path(art_file.toStdString())}}}});
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    DesktopTheme::ControllerRouter::Env env;
    env.fallback = [&] { return f.base.list->CurrentView(); };
    env.regions = [&] { return f.host->FocusRegions(); };
    env.open_search = [] {};
    env.open_filter_menu = [] {};
    DesktopTheme::ControllerRouter router(&f.base.window, env);
    f.host->SetControllerRouter(&router);
    CHECK(f.Apply("hinted"));
    auto* bar = f.host->HostWidget()->findChild<DesktopTheme::HintsBar*>();
    CHECK(bar != nullptr);
    f.base.list->CurrentView()->setFocus();
    QApplication::processEvents();
    const auto has = [&](const QString& text) { return bar->Texts().contains(text); };
    CHECK(has(QStringLiteral("A  Confirm")) && has(QStringLiteral("X  Search")) &&
          has(QStringLiteral("−  Filters")));
    // No context menu and no main menu in this window: the bar does not promise them.
    CHECK(!has(QStringLiteral("Y  Options")) && !has(QStringLiteral("+  Menu")));
    // An open menu takes the buttons: search and filters are not available over it.
    QMenu popup;
    popup.addAction(QStringLiteral("item"));
    popup.popup(f.base.window.mapToGlobal(QPoint(10, 10)));
    CHECK(QTest::qWaitFor([&] { return QApplication::activePopupWidget() == &popup; }));
    bar->Refresh();
    CHECK(!has(QStringLiteral("X  Search")) && has(QStringLiteral("B  Back")));
    popup.close();
    QTest::qWait(20);
    // The focus moving into a modal dialog changes what the buttons do; the bar follows by itself.
    {
        QDialog dialog(&f.base.window);
        auto* field = new QLineEdit(&dialog);
        dialog.open();
        CHECK(QTest::qWaitForWindowActive(&dialog));
        field->setFocus();
        CHECK(QTest::qWaitFor([&] { return !has(QStringLiteral("X  Search")) && !bar->Texts().isEmpty(); }));
        dialog.close();
    }
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    f.base.list->CurrentView()->setFocus();
    CHECK(QTest::qWaitFor([&] { return has(QStringLiteral("X  Search")); }));
    QTest::qWait(20);
    // A new mapping relabels the buttons from the event loop, with nothing else changing.
    std::array<QString, static_cast<std::size_t>(DesktopTheme::PadButton::Count)> labels;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        labels[i] = router.ButtonLabel(static_cast<DesktopTheme::PadButton>(i));
    }
    labels[static_cast<std::size_t>(DesktopTheme::PadButton::A)] = QStringLiteral("Right");
    router.SetButtonLabels(labels);
    CHECK(QTest::qWaitFor([&] { return has(QStringLiteral("Right  Confirm")); }));
    // The hint follows what Press does: the button the bar shows performs that action.
    int searches = 0;
    env.open_search = [&] { ++searches; };
    DesktopTheme::ControllerRouter counting(&f.base.window, env);
    f.base.list->CurrentView()->setFocus();
    counting.Press(DesktopTheme::PadButton::X, true);
    counting.Press(DesktopTheme::PadButton::X, false);
    CHECK(searches == 1);
    // The image is stacked over the collection: the collection under it still gets the click.
    auto* art = f.host->HostWidget()->findChild<DesktopTheme::ImageLeaf*>();
    CHECK(art && QTest::qWaitFor([&] { return !art->Pixmap().isNull(); }));
    CHECK(art && art->isVisible() && art->focusPolicy() == Qt::NoFocus);
    const QPoint inside = art->mapTo(&f.base.window, art->rect().center());
    QWidget* hit = f.base.window.childAt(inside);
    CHECK(hit != nullptr && hit != art && f.base.list->CurrentView()->isAncestorOf(hit));
    f.host->SetControllerRouter(nullptr);
}

// 4b.3 item 6 (4b-B8): an option that is valid on the base layout but not with the active variant is
// refused from the menu with the diagnostic; the checked choice and the composition stay.
void ExerciseOptionMenu() {
    ThemeFixture f;
    auto package = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "option-menu", "name": "Option menu",
      "ui": {"layout": {"type": "libraryHost"}},
      "library": {
        "layout": {"type": "collection", "id": "games", "view": "carousel"},
        "variants": {"tree": [{"target": "games", "set": {"view": "tree"}}]},
        "options": {
          "angle": {"default": "off", "choices": {
            "off": {}, "on": {"patches": [{"target": "games", "set": {"tilt": 15}}]}}},
          "scheme": {"default": "dark", "choices": {"dark": {}, "light": {"style": {"surface": "#ffffff"}}}}
        }
      }
    })json"));
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), package});
    const DesktopTheme::ThemeChoice choice{.ui_id = package.id, .library_id = package.id,
                                           .library_variant = "tree"};
    CHECK(!f.host->Apply(choice, QSize(800, 600), QSize(800, 600)));
    std::optional<DesktopTheme::ApplyProblem> reported;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::VariantApplyFailed, f.host.get(),
                     [&](const DesktopTheme::ApplyProblem& problem) { reported = problem; });
    f.host->ShowFilterMenu();
    auto* menu = f.host->HostWidget()->findChild<QMenu*>(QStringLiteral("filterMenu"));
    auto* angle = menu ? menu->findChild<QMenu*>(QStringLiteral("option:angle")) : nullptr;
    auto* scheme = menu ? menu->findChild<QMenu*>(QStringLiteral("option:scheme")) : nullptr;
    CHECK(angle && scheme && angle->actions().size() == 2 && angle->actions()[0]->text() == QStringLiteral("off"));
    // The submenus keep the declared order.
    const auto submenu_index = [&](QMenu* sub) { return menu->actions().indexOf(sub->menuAction()); };
    CHECK(submenu_index(angle) < submenu_index(scheme));
    CHECK(angle->actions()[0]->isChecked() && !angle->actions()[1]->isChecked());
    const auto* previous_root = f.host->HostWidget();
    const int previous_count = f.host->AppliedCount();
    angle->actions()[1]->trigger();
    CHECK(reported && reported->package == package.id && reported->json_path.ends_with(".tilt"));
    CHECK(angle->actions()[0]->isChecked() && !angle->actions()[1]->isChecked());
    CHECK(f.host->HostWidget() == previous_root && f.host->AppliedCount() == previous_count &&
          f.host->Current() == choice);
    // A choice that composes is applied and kept.
    scheme->actions()[1]->trigger();
    CHECK(f.host->Current().library_options.at("scheme") == "light" &&
          f.host->AppliedCount() == previous_count + 1);
    menu->close();
}

// 4b.3 items 6 and 7: the shipped Studio and Living Room run: covers and the icon fallback, the depth
// strip, the hint bar, and Studio's text variant without a single media request.
void ExerciseShippedPackages() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    constexpr u64 kCovered = kProgram + 0x200;
    const QString covered_id = QStringLiteral("%1").arg(kCovered, 16, 16, QLatin1Char('0')).toUpper();
    CHECK(dir.mkpath(QStringLiteral("media/") + covered_id));
    QImage cover(200, 300, QImage::Format_ARGB32);
    cover.fill(QColor(0x10, 0x50, 0x30)); // dark: AA against Living Room's light text
    CHECK(cover.save(dir.filePath(QStringLiteral("media/") + covered_id + QStringLiteral("/cover.png")), "PNG"));
    ThemeFixture f;
    f.base.list->SetMediaDirectory(std::filesystem::path(dir.filePath(QStringLiteral("media")).toStdString()));
    QTemporaryFile file_a, file_b;
    CHECK(file_a.open() && file_b.open());
    f.base.source->AddEntry(LeafRow(file_a.fileName(), QStringLiteral("Covered"), kCovered,
                                    QStringLiteral("Synopsis"), {}), f.base.folder);
    f.base.source->AddEntry(LeafRow(file_b.fileName(), QStringLiteral("Icon only"), kCovered + 1, {},
                                    PngBytes(QSize(32, 32), QColor(Qt::magenta))), f.base.folder);
    f.base.source->DonePopulating({});
    QApplication::processEvents();
    const auto read = [](const std::string& id) {
        std::ifstream file("dist/themes/" + id + "/theme.json");
        return ParseOrDie(Json::parse(std::string{std::istreambuf_iterator<char>(file),
                                                  std::istreambuf_iterator<char>()}));
    };
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), read("studio"), read("lounge")});
    f.base.window.resize(1300, 800);
    f.base.window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&f.base.window));
    const auto art_of = [&](const char* title) {
        auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
        return RowTitled(view, QString::fromLatin1(title)).data(GameListItemPath::ArtRole).value<QPixmap>();
    };
    const auto apply = [&](const char* id, const char* variant) {
        const auto problem = f.host->Apply({id, "", id, variant}, f.base.window.size(), f.base.list->size());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents();
        return !problem;
    };

    CHECK(apply("studio", ""));
    CHECK(f.base.list->CurrentView() == f.base.list->findChild<GameGrid*>());
    CHECK(QTest::qWaitFor([&] { return !art_of("Covered").isNull() && !art_of("Icon only").isNull(); }));
    CHECK(art_of("Icon only").toImage().pixelColor(art_of("Icon only").width() / 2,
                                                   art_of("Icon only").height() / 2) == QColor(Qt::magenta));
    auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Covered")));
    CHECK(TextFor(*f.host, "title")->Text() == QStringLiteral("Covered") &&
          TextFor(*f.host, "description")->isVisibleTo(f.host->HostWidget()));
    auto* panel_cover = LeavesOf<DesktopTheme::ImageLeaf>(*f.host).front();
    CHECK(QTest::qWaitFor([&] { return !panel_cover->Pixmap().isNull(); }));

    // Studio `titles`: the whole composition makes no media request.
    auto* provider = f.base.list->Media();
    CHECK(apply("studio", "titles"));
    QTest::qWait(30);
    const auto requests = provider->RequestCount();
    view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    CHECK(view == f.base.list->findChild<GameRowList*>());
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Icon only")));
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Covered")));
    QTest::qWait(50);
    CHECK(provider->RequestCount() == requests);

    // Living Room: the depth strip with covers, the hint bar in the window layer.
    CHECK(apply("lounge", ""));
    auto* strip = f.base.list->findChild<GameCarousel*>();
    CHECK(f.base.list->CurrentView() == strip && strip->DepthMode());
    CHECK(QTest::qWaitFor([&] { return !art_of("Covered").isNull() && !art_of("Icon only").isNull(); }));
    CHECK(f.host->HostWidget()->findChild<DesktopTheme::HintsBar*>() != nullptr);
    // accentFrom: cover is local to each image: the backdrop's scene takes the cover's color (the
    // layer accent without a cover); the details panel follows its own image, the logo (absent here).
    view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    auto* scene = f.host->HostWidget()->findChild<QWidget*>(QStringLiteral("scene"));
    auto* info = f.host->HostWidget()->findChild<QWidget*>(QStringLiteral("info"));
    CHECK(scene != nullptr && info != nullptr);
    // A stack paints in declaration order: the strip's column is above the backdrop, which takes no
    // click, so the collection under the art still gets the input.
    auto* backdrop_art = scene->findChild<QWidget*>(QStringLiteral("backdrop"));
    auto* front = scene->findChild<QWidget*>(QStringLiteral("front"));
    CHECK(backdrop_art && front && scene->children().indexOf(front) > scene->children().indexOf(backdrop_art));
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Covered")));
    CHECK(QTest::qWaitFor([&] { return scene->property("themeAccent").toString() == QStringLiteral("#105030"); }));
    CHECK(info->property("themeAccent").toString() == QStringLiteral("#ffb84d"));
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Icon only")));
    CHECK(QTest::qWaitFor([&] { return scene->property("themeAccent").toString() == QStringLiteral("#ffb84d"); }));
    CHECK(f.host->HostWidget()->property("themeAccent").isNull()); // never the whole window
    // The plain art option folds the backdrop away; the strip stays.
    DesktopTheme::ThemeChoice plain{"lounge", "", "lounge", "", {}, {{"art", "plain"}}};
    CHECK(!f.host->Apply(plain, f.base.window.size(), f.base.list->size()));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    // After the event loop, so the queued show of the new composition has run (4b-B10).
    QTest::qWait(30);
    auto* backdrop = f.host->HostWidget()->findChild<DesktopTheme::ImageLeaf*>(QStringLiteral("backdrop"));
    CHECK(backdrop && !backdrop->isVisible() && backdrop->Requests() == 0 &&
          f.base.list->CurrentView() == strip);
    view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
    view->setCurrentIndex(RowTitled(view, QStringLiteral("Covered")));
    QTest::qWait(30);
    CHECK(!backdrop->isVisible() && backdrop->Requests() == 0);
}

} // namespace

// 5a item 3: Classic's colors come only from the applier (palette, structural sheet, icon set), and
// A light package style on a dark system (Windows dark mode, Classic "default" or "midnight-blue"):
// a style that sets colors without naming a widget style gets Fusion, which paints panes, tab pages,
// menu bars and buttons from the palette. The platform style stands in for the native one here.
void ExerciseColorsOnDarkSystem() {
    const QPalette startup = QApplication::palette();
    const QString startup_sheet = qApp->styleSheet();
    const QString startup_style = QApplication::style()->name();
    QApplication::setStyle(QStringLiteral("windows"));
    QPalette dark = startup;
    for (const auto role : {QPalette::Window, QPalette::Base, QPalette::Button}) {
        dark.setColor(role, QColor(QStringLiteral("#202020")));
    }
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        dark.setColor(role, QColor(QStringLiteral("#ffffff")));
    }
    QApplication::setPalette(dark);
    qApp->setStyleSheet({});
    const auto contrast = [](QColor a, QColor b) {
        const auto lum = [](QColor c) {
            return DesktopTheme::RelativeLuminance(DesktopTheme::Rgba{
                static_cast<std::uint8_t>(c.red()), static_cast<std::uint8_t>(c.green()),
                static_cast<std::uint8_t>(c.blue()), 255});
        };
        const double la = lum(a), lb = lum(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    };
    for (const auto& [surface, text] : {std::pair{"#f0f0f0", "#000000"}, std::pair{"#1f2738", "#f0f0f0"}}) {
        DesktopTheme::StyleApplier applier;
        DesktopTheme::Style declared;
        declared.colors = {{"surface", surface}, {"text", text}};
        applier.ApplyUi(DesktopTheme::ResolveStyle(declared, applier.Base()), {});
        CHECK(applier.CurrentWidgetStyle().compare(QStringLiteral("fusion"), Qt::CaseInsensitive) == 0);

        QDialog dialog;
        auto* const layout = new QVBoxLayout(&dialog);
        auto* const menu_bar = new QMenuBar;
        menu_bar->addMenu(QStringLiteral("File"));
        layout->setMenuBar(menu_bar);
        auto* const tabs = new QTabWidget;
        auto* const page = new QWidget;
        auto* const rows = new QVBoxLayout(page);
        rows->addWidget(new QLabel(QStringLiteral("Label")));
        auto* const disabled = new QCheckBox(QStringLiteral("Disabled"));
        disabled->setEnabled(false);
        rows->addWidget(disabled);
        rows->addWidget(new QComboBox);
        rows->addWidget(new QListWidget);
        rows->addWidget(new QPushButton(QStringLiteral("Button")));
        tabs->addTab(page, QStringLiteral("General"));
        layout->addWidget(tabs);
        dialog.resize(400, 400);
        dialog.show();
        QCoreApplication::processEvents();
        const QColor want_text(QString::fromLatin1(text));
        // The text reads on what the tab page, the menu bar and a message box paint; each widget's
        // text roles read on their background in every color group.
        const QImage shot = dialog.grab().toImage();
        const QPoint page_corner = page->mapTo(&dialog, QPoint(page->width() - 2, page->height() - 2));
        const QColor page_pixel = shot.pixelColor(page_corner * shot.devicePixelRatio());
        CHECK(contrast(page_pixel, want_text) >= 4.5);
        const QImage bar = menu_bar->grab().toImage();
        CHECK(contrast(bar.pixelColor(bar.width() - 2, bar.height() / 2), want_text) >= 4.5);
        for (QWidget* widget : page->findChildren<QWidget*>()) {
            const QPalette p = widget->palette();
            for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
                CHECK(contrast(p.color(group, QPalette::WindowText), p.color(group, QPalette::Window)) >= 4.5);
                CHECK(contrast(p.color(group, QPalette::Text), p.color(group, QPalette::Base)) >= 4.5);
                CHECK(contrast(p.color(group, QPalette::ButtonText), p.color(group, QPalette::Button)) >= 3.0);
            }
        }
        QMessageBox box(QMessageBox::Question, QStringLiteral("Exit"), QStringLiteral("Body"),
                        QMessageBox::Yes | QMessageBox::No);
        box.show();
        QCoreApplication::processEvents();
        const QPalette bp = box.button(QMessageBox::Yes)->palette();
        CHECK(contrast(bp.color(QPalette::ButtonText), bp.color(QPalette::Button)) >= 3.0);
        const QImage body = box.grab().toImage();
        CHECK(contrast(body.pixelColor(2, 2), want_text) >= 4.5);
        dialog.hide();
        box.hide();
        applier.ApplyUi(std::nullopt, {});
    }
    QApplication::setPalette(startup);
    qApp->setStyleSheet(startup_sheet);
    QApplication::setStyle(startup_style);
}

// "is it dark" is the active surface's, also with no package style (the system colors).
void ExerciseClassicColors() {
    const QPalette startup = QApplication::palette();
    const QString startup_sheet = qApp->styleSheet();
    const QString startup_icons = QIcon::themeName();
    {
        // The structural sheet follows the active surface: its status tokens are filled for it.
        QPalette light = startup;
        light.setColor(QPalette::Window, QColor(QStringLiteral("#f0f0f0")));
        QApplication::setPalette(light);
        qApp->setStyleSheet({});
        std::vector<std::optional<bool>> title;
        DesktopTheme::StyleApplier applier([&](std::optional<bool> dark) { title.push_back(dark); },
                                           {}, QStringLiteral("A { color: @gpu-on@; }"));
        applier.ApplyUi(std::nullopt, {});
        CHECK(!applier.IsDark() && applier.FollowsSystem());
        CHECK(qApp->styleSheet() == QStringLiteral("A { color: #b06020; }"));
        // The system turns dark: what UpdateUITheme does takes it and the sheet follows.
        QPalette dark = startup;
        dark.setColor(QPalette::Window, QColor(QStringLiteral("#202020")));
        QApplication::setPalette(dark);
        applier.Restore();
        qApp->setStyleSheet({});
        applier.Rebase();
        CHECK(applier.IsDark() && qApp->styleSheet() == QStringLiteral("A { color: #ff8040; }"));
        CHECK(!title.empty() && !title.back().has_value());
        // A light package on a dark system: the package's surface decides.
        DesktopTheme::Style declared;
        declared.colors = {{"surface", "#f4f0e8"}, {"text", "#202020"}};
        applier.ApplyUi(DesktopTheme::ResolveStyle(declared, applier.Base()), {});
        CHECK(!applier.IsDark() && !applier.FollowsSystem());
        CHECK(qApp->styleSheet().startsWith(QStringLiteral("A { color: #b06020; }\n")));
        applier.ApplyUi(std::nullopt, {});
        CHECK(applier.IsDark() && qApp->styleSheet() == QStringLiteral("A { color: #ff8040; }"));
        CHECK(DesktopTheme::StyleApplier::StructureSheet(QStringLiteral("@renderer-off@ @gpu-off@"), false) ==
              QStringLiteral("#0066ff #109010"));
    }
    QApplication::setPalette(startup);
    qApp->setStyleSheet(startup_sheet);

    ThemeFixture f;
    const QPalette original = QApplication::palette();
    struct Expected {
        const char* id;
        const char* surface; // null: the system palette stays
        const char* icons;
        bool dark;
    };
    constexpr Expected expected[] = {
        {"system", nullptr, "colorful", false},
        {"default", "#f0f0f0", "default", false},
        {"default-colorful", "#f0f0f0", "colorful", false},
        {"dark", "#31363b", "qdarkstyle", true},
        {"dark-colorful", "#31363b", "colorful_dark", true},
        {"midnight-blue", "#19232d", "qdarkstyle_midnight_blue", true},
        {"midnight-blue-colorful", "#19232d", "colorful_midnight_blue", true},
    };
    for (const auto& want : expected) {
        const DesktopTheme::ThemeChoice choice{
            .ui_id = "classic", .library_id = "classic", .ui_options = {{"colors", want.id}}};
        CHECK(!f.host->Apply(choice, QSize(900, 900), QSize(900, 900)));
        QApplication::processEvents();
        CHECK(QIcon::themeName() == QLatin1String(want.icons));
        if (want.surface == nullptr) {
            CHECK(QApplication::palette() == original && !f.title_dark.has_value());
            CHECK(f.applier.IsDark() ==
                  (DesktopTheme::RelativeLuminance(f.applier.Base().surface) < DesktopTheme::DarkLuminance));
        } else {
            CHECK(QApplication::palette().color(QPalette::Window).name() == QLatin1String(want.surface));
            CHECK(f.title_dark == want.dark && f.applier.IsDark() == want.dark);
        }
    }
    // Back to the system colors: nothing of the last choice stays.
    CHECK(f.Apply("classic"));
    CHECK(QApplication::palette() == original && QIcon::themeName() == QStringLiteral("colorful"));
    QIcon::setThemeName(startup_icons);
}

// 5a item 4: with no saved choice, the old Qt style name becomes Classic with its colors, once, and is
// saved; an unknown one is logged and keeps the system colors; a saved choice wins over the old key.
void ExerciseLegacyThemeMigration() {
    ThemeFixture f;
    const ThemeChoiceReceiver receiver{f.host.get()};
    const auto saved = UISettings::values.appearance_choice.GetValue();
    UISettings::values.appearance_choice.SetValue({});
    UISettings::values.legacy_theme = "qdarkstyle_midnight_blue";
    auto choice = receiver.ReadThemeChoice(true);
    CHECK(choice.ui_id == "classic" && choice.ui_options.at("colors") == "midnight-blue");
    CHECK(UISettings::values.legacy_theme.empty());
    auto stored = DesktopTheme::ParseChoice(UISettings::values.appearance_choice.GetValue());
    CHECK(std::holds_alternative<DesktopTheme::ThemeChoice>(stored) &&
          std::get<DesktopTheme::ThemeChoice>(stored).ui_options.at("colors") == "midnight-blue");
    CHECK(!f.host->Apply(choice, QSize(900, 900), QSize(900, 900)));
    CHECK(QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#19232d"));

    logged_warnings_cleared();
    UISettings::values.appearance_choice.SetValue({});
    UISettings::values.legacy_theme = "solarized";
    choice = receiver.ReadThemeChoice(true);
    CHECK(choice.ui_id == "classic" && choice.ui_options.empty() && WarnedAbout("solarized"));
    CHECK(!UISettings::values.appearance_choice.GetValue().empty() &&
          UISettings::values.legacy_theme.empty());

    // A choice already saved is not overwritten by an old key still in the ini.
    const DesktopTheme::ThemeChoice studio{.ui_id = "top", .library_id = "classic"};
    UISettings::values.appearance_choice.SetValue(DesktopTheme::FormatChoice(studio));
    UISettings::values.legacy_theme = "qdarkstyle";
    choice = receiver.ReadThemeChoice(true);
    CHECK(choice.ui_id == "top" && choice.ui_options.empty());
    UISettings::values.legacy_theme.clear();
    UISettings::values.appearance_choice.SetValue(saved);
    CHECK(f.Apply("classic"));
}

// 5a items 5 and 6: Configure -> UI picks both layers and their option groups by the package's names,
// rebuilds the groups when the package changes, applies through the host's preview and commit, and a
// choice that does not build keeps the theme on and the picked values.
void ExerciseAppearancePicker() {
    ThemeFixture f;
    auto failing = ParseOrDie(Json::parse(R"json({
      "formatVersion": 1, "id": "option-menu", "name": "Option menu",
      "library": {
        "layout": {"type": "collection", "id": "games", "view": "carousel"},
        "variants": {"grid": [{"target": "games", "set": {"view": "grid"}}]},
        "options": {"angle": {"name": "Angle", "default": "off", "choices": {
            "off": {}, "on": {"name": "Tilted", "patches": [{"target": "games", "set": {"tilt": 15}}]}}}}
      }
    })json"));
    const DesktopTheme::Manifest classic = ParseOrDie(Json::parse(ShippedClassic()));
    f.host->SetPackages({classic, ParseOrDie(Json::parse(kTop)), failing});
    CHECK(f.Apply("classic"));
    int commits = 0;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::Committed, f.host.get(),
                     [&](const DesktopTheme::ThemeChoice&) { ++commits; });
    int calls = 0;
    // The MainWindow path: the list mode's variant (the fixture's grid), Preview, then Commit when it
    // builds, Cancel when it does not. The tilt only composes on a carousel, so "on" fails on the grid.
    const auto apply = [&](const DesktopTheme::ThemeChoice& picked) -> std::optional<QString> {
        ++calls;
        const auto choice = DesktopTheme::ChoiceForMode(picked, "grid", f.host->Packages());
        if (const auto problem = f.host->Preview(choice, QSize(900, 900), QSize(900, 900))) {
            f.host->Cancel();
            return QString::fromStdString(problem->json_path);
        }
        f.host->Commit();
        return std::nullopt;
    };
    DesktopTheme::AppearancePicker picker({.packages = {f.host->Packages(), {}}, .current = f.host->Current(), .apply = apply});
    auto* interface_theme = picker.findChild<QComboBox*>(QStringLiteral("interfaceTheme"));
    auto* library_theme = picker.findChild<QComboBox*>(QStringLiteral("libraryTheme"));
    const auto colors = [&] { return picker.findChild<QComboBox*>(QStringLiteral("interfaceOption:colors")); };
    CHECK(interface_theme && library_theme && colors());
    // Only packages with that layer are listed, by name; Classic's colors by their names, on "system".
    CHECK(interface_theme->count() == 2 && library_theme->count() == 3);
    CHECK(interface_theme->currentText() == QString::fromStdString(classic.name));
    CHECK(colors()->count() == 7 && colors()->currentData().toString() == QStringLiteral("system") &&
          colors()->itemText(colors()->findData(QStringLiteral("dark"))) == QStringLiteral("Dark"));
    auto* form = picker.findChild<QFormLayout*>();
    CHECK(form && qobject_cast<QLabel*>(form->labelForField(colors()))->text() == QStringLiteral("Colors"));

    // Nothing changed: nothing is applied. A combo change applies and commits at once.
    CHECK(!picker.Apply() && calls == 0);
    colors()->setCurrentIndex(colors()->findData(QStringLiteral("midnight-blue")));
    CHECK(calls == 1 && commits == 1 && picker.Applied().ui_options.at("colors") == "midnight-blue");
    CHECK(f.host->Current().ui_options.at("colors") == "midnight-blue" &&
          QApplication::palette().color(QPalette::Window).name() == QStringLiteral("#19232d"));
    CHECK(!picker.Apply() && calls == 1);

    // Another package applies with its own groups (Top has none); back on Classic, its defaults.
    // Replaced option rows go with the event loop (deleteLater).
    const auto flush = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); };
    interface_theme->setCurrentIndex(interface_theme->findData(QStringLiteral("top")));
    flush();
    CHECK(!colors() && calls == 2 && commits == 2 && f.host->Current().ui_id == "top");
    interface_theme->setCurrentIndex(interface_theme->findData(QStringLiteral("classic")));
    flush();
    CHECK(colors() && colors()->currentData().toString() == QStringLiteral("system") && commits == 3);
    library_theme->setCurrentIndex(library_theme->findData(QStringLiteral("option-menu")));
    flush();
    CHECK(commits == 4 && f.host->Current().library_id == "option-menu");
    auto* angle = picker.findChild<QComboBox*>(QStringLiteral("libraryOption:angle"));
    CHECK(angle && angle->count() == 2 && angle->itemText(angle->findData(QStringLiteral("off"))) == QStringLiteral("off") &&
          angle->itemText(angle->findData(QStringLiteral("on"))) == QStringLiteral("Tilted") &&
          qobject_cast<QLabel*>(form->labelForField(angle))->text() == QStringLiteral("Angle"));

    // A choice that does not build: the theme stays, nothing is committed, the combos go back to
    // the applied choice and the status line says why.
    const auto before = f.host->Current();
    const auto applied_before = picker.Applied();
    const auto* root = f.host->HostWidget();
    angle->setCurrentIndex(angle->findData(QStringLiteral("on")));
    CHECK(commits == 4 && f.host->Current() == before && f.host->HostWidget() == root && !f.host->IsPreviewing());
    flush();
    angle = picker.findChild<QComboBox*>(QStringLiteral("libraryOption:angle"));
    CHECK(picker.Applied() == applied_before && angle && angle->currentData().toString() == QStringLiteral("off") &&
          library_theme->currentData().toString() == QStringLiteral("option-menu"));
    auto* status = picker.findChild<QLabel*>(QStringLiteral("appearanceStatus"));
    CHECK(status && !status->isHidden() && status->text().endsWith(QStringLiteral(".tilt")));
    // No Preview button any more.
    CHECK(!picker.findChild<QPushButton*>(QStringLiteral("appearancePreview")));
    CHECK(f.Apply("classic"));
}


// 5b: the Appearance tab over the built-in packages (from the compiled resources, as the app reads
// them), the shipped ones of dist/themes/ (8.12) and the user's themes/ folder: each change applies and saves at once and the dialog
// going changes nothing, editable copies, Open folder, the opening recovery line and the nine built-in combinations.
void ExerciseAppearanceDialog() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir themes(temp.path());
    const auto themes_dir = std::filesystem::path(temp.path().toStdString());
    CHECK(themes.mkpath(QStringLiteral("ext-a")));
    {
        QFile file(themes.filePath(QStringLiteral("ext-a/theme.json")));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(R"json({"formatVersion": 1, "id": "ext-a", "name": "Ext A",
          "library": {"layout": {"type": "collection", "id": "games", "view": "grid"}}})json");
    }
    CHECK(themes.mkpath(QStringLiteral("bad")));
    {
        QFile file(themes.filePath(QStringLiteral("bad/theme.json")));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("{\"formatVersion\": 1, \"id\": ");
    }
    const auto build = [&] {
        std::vector<DesktopTheme::BuiltinSource> builtins;
        for (const auto id : DesktopTheme::BuiltinIds) {
            QFile file(QStringLiteral(":/themes/%1/theme.json").arg(QString::fromUtf8(id.data(), id.size())));
            CHECK(file.open(QIODevice::ReadOnly));
            builtins.push_back({std::string(id), file.readAll().toStdString()});
        }
        return DesktopTheme::BuildCatalog(
            builtins, themes_dir, "dist/themes",
            +[](const std::filesystem::path& path, std::string& error) {
                return !DesktopTheme::ReadPackageImage(path, error).isNull();
            });
    };
    const auto packages_of = [](const DesktopTheme::Catalog& catalog) {
        DesktopTheme::AppearancePicker::Packages out{catalog.manifests, {}};
        for (const auto* entries : {&catalog.shipped, &catalog.externals}) {
            for (const auto& entry : *entries) {
                out.external_roots.emplace(entry.manifest.id, entry.root);
            }
        }
        return out;
    };
    ThemeFixture f;
    auto catalog = build();
    CHECK(catalog.builtins.size() == DesktopTheme::BuiltinIds.size() && catalog.shipped.size() == 7 &&
          catalog.externals.size() == 1 && !catalog.problems.empty());
    f.host->SetPackages(catalog.manifests, DesktopTheme::ResourceIndex(catalog));
    CHECK(f.Apply("classic"));
    int commits = 0;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::Committed, f.host.get(),
                     [&](const DesktopTheme::ThemeChoice&) { ++commits; });
    const QSize size(900, 900);
    const auto settle = [] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents();
    };
    std::vector<QUrl> opened;
    int reloads = 0;
    const auto context = [&] {
        DesktopTheme::AppearancePicker::Context c;
        c.packages = packages_of(catalog);
        c.current = f.host->Current();
        c.apply = [&](const DesktopTheme::ThemeChoice& picked) -> std::optional<QString> {
            if (const auto problem = f.host->Preview(picked, size, size)) {
                f.host->Cancel();
                return QString::fromStdString(problem->message);
            }
            f.host->Commit();
            settle();
            return std::nullopt;
        };
        c.reload = [&] {
            ++reloads;
            catalog = build();
            CHECK(!f.host->ReloadTransactional(catalog.manifests, DesktopTheme::ResourceIndex(catalog),
                                               catalog.warning_counts, f.host->Current(), size, size));
            return packages_of(catalog);
        };
        c.themes_dir = themes_dir;
        c.open_url = [&](const QUrl& url) {
            opened.push_back(url);
            return true;
        };
        return c;
    };
    const auto combo = [](QWidget& picker, const char* name) {
        return picker.findChild<QComboBox*>(QString::fromLatin1(name));
    };
    const auto pick = [&](QWidget& picker, const char* name, const char* id) {
        auto* box = combo(picker, name);
        box->setCurrentIndex(box->findData(QString::fromLatin1(id)));
        return box->currentData().toString() == QString::fromLatin1(id);
    };
    const auto button = [](QWidget& picker, const char* name) {
        return picker.findChild<QPushButton*>(QString::fromLatin1(name));
    };

    // (1) Each combo change applies and saves at once; the picker going (OK or Cancel) changes nothing.
    {
        DesktopTheme::AppearancePicker picker(context());
        CHECK(pick(picker, "interfaceTheme", "studio"));
        settle();
        CHECK(!f.host->IsPreviewing() && f.host->Current().ui_id == "studio" && commits == 1);
        CHECK(pick(picker, "libraryTheme", "lounge"));
        settle();
        CHECK(f.host->Current().library_id == "lounge" && commits == 2);
        CHECK(!button(picker, "appearancePreview"));
    }
    settle();
    CHECK(!f.host->IsPreviewing() && f.host->Current().ui_id == "studio" &&
          f.host->Current().library_id == "lounge" && commits == 2);
    {
        DesktopTheme::AppearancePicker picker(context());
        CHECK(pick(picker, "interfaceTheme", "classic") && pick(picker, "libraryTheme", "studio"));
        settle();
        CHECK(commits == 4 && f.host->Current().ui_id == "classic" && f.host->Current().library_id == "studio");
    }
    settle();
    CHECK(f.host->Current().library_id == "studio" && commits == 4);

    // (3) Open folder: disabled with a tip on a built-in, the package root on a shipped or external one.
    {
        DesktopTheme::AppearancePicker picker(context());
        auto* open_ui = button(picker, "interfaceOpenFolder");
        auto* open_library = button(picker, "libraryOpenFolder");
        CHECK(open_ui && !open_ui->isEnabled() && !open_ui->toolTip().isEmpty());
        CHECK(pick(picker, "libraryTheme", "ext-a") && open_library->isEnabled());
        open_library->click();
        CHECK(opened.size() == 1 &&
              std::filesystem::path(opened[0].toLocalFile().toStdString()) ==
                  catalog.externals.front().root);
        CHECK(pick(picker, "libraryTheme", "classic") && !open_library->isEnabled());
        CHECK(pick(picker, "libraryTheme", "lounge") && open_library->isEnabled());
        open_library->click();
        CHECK(opened.size() == 2 && std::filesystem::path(opened[1].toLocalFile().toStdString()) ==
                                        std::filesystem::canonical("dist/themes/lounge"));

        // (2) Copies: a shipped package into the user's folder (8.12), then again (a free ID), a
        // built-in from the resources, then an external one.
        CHECK(pick(picker, "libraryTheme", "studio"));
        button(picker, "libraryCopy")->click();
        CHECK(reloads == 1 && combo(picker, "libraryTheme")->currentData().toString() == QStringLiteral("studio-copy"));
        CHECK(combo(picker, "libraryTheme")->currentText() == QStringLiteral("Studio (copy)"));
        CHECK(combo(picker, "interfaceTheme")->currentData().toString() == QStringLiteral("classic"));
        CHECK(button(picker, "libraryOpenFolder")->isEnabled());
        CHECK(pick(picker, "libraryTheme", "studio"));
        button(picker, "libraryCopy")->click();
        CHECK(combo(picker, "libraryTheme")->currentData().toString() == QStringLiteral("studio-copy-2"));
        CHECK(pick(picker, "libraryTheme", "classic"));
        button(picker, "libraryCopy")->click();
        CHECK(combo(picker, "libraryTheme")->currentData().toString() == QStringLiteral("classic-copy"));
        CHECK(pick(picker, "libraryTheme", "ext-a"));
        button(picker, "libraryCopy")->click();
        CHECK(combo(picker, "libraryTheme")->currentData().toString() == QStringLiteral("ext-a-copy") &&
              combo(picker, "libraryTheme")->currentText() == QStringLiteral("Ext A (copy)"));
        // The copy applies at once, like any pick.
        settle();
        CHECK(f.host->Current().library_id == "ext-a-copy");
    }
    settle();
    const auto entries = [&] {
        return themes.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
    };
    CHECK(entries() == QStringList({QStringLiteral("bad"), QStringLiteral("classic-copy"), QStringLiteral("ext-a"),
                                    QStringLiteral("ext-a-copy"), QStringLiteral("studio-copy"),
                                    QStringLiteral("studio-copy-2")}));
    // A copy that fails half-way (its manifest is not JSON) says why and leaves no folder.
    const auto failed = DesktopTheme::CreateEditableCopy(themes.filePath(QStringLiteral("bad")), "bad",
                                                         QStringLiteral("Bad (copy)"), catalog.manifests,
                                                         themes_dir);
    CHECK(std::holds_alternative<QString>(failed) &&
          std::get<QString>(failed).contains(QStringLiteral("not a JSON object")));
    CHECK(entries().size() == 6);
    // In the tab the reason is shown.
    {
        auto c = context();
        c.themes_dir = themes_dir / "ext-a" / "theme.json" / "sub"; // under a file: cannot be created
        DesktopTheme::AppearancePicker picker(std::move(c));
        CHECK(pick(picker, "libraryTheme", "studio"));
        button(picker, "libraryCopy")->click();
        auto* status = picker.findChild<QLabel*>(QStringLiteral("appearanceStatus"));
        CHECK(status && !status->isHidden() && status->text().contains(QStringLiteral("not created")));
    }
    CHECK(entries().size() == 6);

    // (4) Opening recovery: a saved package that is gone, and one the catalog refused.
    CHECK(!f.host->ApplyWithLayerRecovery({"gone", "", "classic", ""}, size, size));
    settle();
    CHECK(f.host->LayerRecovery() && f.host->LayerRecovery()->package == "gone");
    const QString gone = DesktopTheme::AppearancePicker::LayerRecoveryNote(*f.host->LayerRecovery(), catalog.problems);
    CHECK(gone.contains(QStringLiteral("\"gone\"")) && gone.contains(QStringLiteral("not available")) &&
          gone.contains(QStringLiteral("using Classic")));
    CHECK(!f.host->ApplyWithLayerRecovery({"classic", "", "bad", ""}, size, size));
    settle();
    CHECK(f.host->LayerRecovery() && f.host->LayerRecovery()->package == "bad");
    const auto refusal = std::ranges::find(catalog.problems, std::string("bad"), &DesktopTheme::PackageProblem::package);
    CHECK(refusal != catalog.problems.end());
    const QString bad = DesktopTheme::AppearancePicker::LayerRecoveryNote(*f.host->LayerRecovery(), catalog.problems);
    CHECK(bad.contains(QString::fromStdString(refusal->message)) && !bad.contains(QStringLiteral("not available")));
    {
        auto c = context();
        c.recovery_note = bad;
        DesktopTheme::AppearancePicker picker(std::move(c));
        auto* line = picker.findChild<QLabel*>(QStringLiteral("appearanceRecovery"));
        CHECK(line && !line->isHidden() && line->text() == bad);
        DesktopTheme::AppearancePicker plain(context());
        CHECK(plain.findChild<QLabel*>(QStringLiteral("appearanceRecovery"))->isHidden());
    }
    // A choice that applies as it was leaves no recovery behind.
    CHECK(!f.host->ApplyWithLayerRecovery({"classic", "", "classic", ""}, size, size) && !f.host->LayerRecovery());
    settle();

    // (5) The nine built-in combinations: each applies, keeps the picked rows, leaves no orphan.
    {
        DesktopTheme::AppearancePicker picker(context());
        const auto baseline = f.WidgetCounts();
        // Top-levels without a parent (a combo's popup has its combo for parent).
        const auto orphans = [] {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return std::ranges::count_if(QApplication::topLevelWidgets(),
                                         [](const QWidget* w) { return w->parentWidget() == nullptr; });
        };
        const auto baseline_orphans = orphans();
        const auto picker_widgets = picker.findChildren<QComboBox*>().size();
        const auto initial_overlay = combo(picker, "overlayTheme")->currentData().toString().toStdString();
        // The built-in and shipped packages that declare each layer (the overlay packages declare
        // neither; the copies made above are left out).
        const auto with_layer = [&](bool library_layer) {
            std::vector<std::string> ids;
            for (const auto& manifest : catalog.manifests) {
                const bool official = DesktopTheme::IsBuiltinId(manifest.id) ||
                                      std::ranges::any_of(catalog.shipped, [&](const auto& entry) {
                                          return entry.manifest.id == manifest.id;
                                      });
                if (official &&
                    (library_layer ? manifest.library.has_value() : manifest.ui.has_value())) {
                    ids.push_back(manifest.id);
                }
            }
            return ids;
        };
        CHECK(with_layer(false).size() == 7 && with_layer(true).size() == 8);
        for (const auto& ui : with_layer(false)) {
            for (const auto& library : with_layer(true)) {
                QPointer<QWidget> previous_root = f.host->HostWidget();
                CHECK(pick(picker, "interfaceTheme", ui.c_str()) && pick(picker, "libraryTheme", library.c_str()));
                const auto problem = picker.Apply();
                settle();
                CHECK(!problem && f.host->Current().ui_id == ui && f.host->Current().library_id == library);
                CHECK(combo(picker, "interfaceTheme")->currentData().toString() == QString::fromStdString(ui) &&
                      combo(picker, "libraryTheme")->currentData().toString() == QString::fromStdString(library) &&
                      picker.Applied().ui_id == ui && picker.Applied().library_id == library);
                CHECK(orphans() == baseline_orphans &&
                      (previous_root.isNull() || previous_root == f.host->HostWidget()));
            }
        }
        CHECK(pick(picker, "interfaceTheme", "classic") && pick(picker, "libraryTheme", "classic") &&
              pick(picker, "overlayTheme", initial_overlay.c_str()) && !picker.Apply());
        settle();
        CHECK(f.WidgetCounts().first == baseline.first && orphans() == baseline_orphans);
        // Option rows are rebuilt, not stacked up.
        CHECK(picker.findChildren<QComboBox*>().size() == picker_widgets);
    }
}

// 6b: the game inside the composition. A plain widget stands in for the render window; this drives
// the same plan and helper MainWindow::PlaceGameSurface does (main_window.cpp), and the overlay slot.
const char* kGameRow = R"json({"formatVersion": 1, "id": "game", "name": "Game",
  "ui": {"layout": {"type": "row", "children": [
      {"type": "libraryHost", "id": "lib", "grow": 1, "visibleWhen": "idle"},
      {"type": "column", "id": "side", "grow": 2, "children": [
          {"type": "gameSurface", "grow": 1, "visibleWhen": "running"},
          {"type": "overlay", "visibleWhen": "running"}]}]}},
  "library": {"layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "grid", "grow": 1}]}}})json";
const char* kGameColumn = R"json({"formatVersion": 1, "id": "game2", "name": "Game 2",
  "ui": {"layout": {"type": "column", "children": [
      {"type": "hints", "id": "bar", "visibleWhen": "running"},
      {"type": "gameSurface", "grow": 1},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "grid", "grow": 1}]}}})json";

void ExerciseGameSurface() {
    using DesktopTheme::CompositionAction;
    using DesktopTheme::GameHome;
    using DesktopTheme::PlanGameSurface;
    using DesktopTheme::SurfacePlan;
    using DesktopTheme::SurfaceState;
    using DesktopTheme::VisibleWhen;

    // The decision: without a slot it is what the window always did.
    const SurfacePlan main_keep{GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Keep};
    const SurfacePlan main_hide{GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Hide};
    const SurfacePlan in_slot{GameHome::Slot, GameHome::Slot, CompositionAction::Show};
    const SurfacePlan detached{GameHome::Detached, GameHome::MainLayout, CompositionAction::Keep};
    for (const bool slot : {false, true}) {
        CHECK(PlanGameSurface({true, false, false, slot}) == main_keep);
        CHECK(PlanGameSurface({true, true, true, slot}) == main_hide);
        CHECK(PlanGameSurface({false, true, false, slot}) == detached);
        CHECK(PlanGameSurface({false, false, false, slot}) == detached);
    }
    CHECK(PlanGameSurface({true, true, false, false}) == main_hide);
    CHECK(PlanGameSurface({true, true, false, true}) == in_slot);
    CHECK(DesktopTheme::ShownWhen(VisibleWhen::Idle, true, false) &&
          !DesktopTheme::ShownWhen(VisibleWhen::Idle, true, true) &&
          DesktopTheme::ShownWhen(VisibleWhen::Running, true, true) &&
          !DesktopTheme::ShownWhen(VisibleWhen::Running, true, false) &&
          !DesktopTheme::ShownWhen(VisibleWhen::Running, false, true) &&
          DesktopTheme::ShownWhen(VisibleWhen::Always, true, true) &&
          DesktopTheme::ShownWhen(VisibleWhen::Always, true, false));

    ThemeFixture f;
    auto packages = f.host->Packages();
    packages.push_back(ParseOrDie(Json::parse(kGameRow)));
    packages.push_back(ParseOrDie(Json::parse(kGameColumn)));
    f.host->SetPackages(std::move(packages));
    auto* list = f.base.list.get();
    auto& window = f.base.window;

    // Stand-ins: the render window (a child of the window, hidden, like GRenderWindow at start), the
    // loading screen (in the main layout) and the performance overlay (a floating tool window).
    QPointer<QWidget> game = new QWidget(&window);
    game->setObjectName(QStringLiteral("game"));
    game->setFocusPolicy(Qt::StrongFocus);
    game->hide();
    QPointer<QLabel> loading = new QLabel(QStringLiteral("loading"));
    f.base.hbox->addWidget(loading);
    loading->hide();
    const Qt::WindowFlags floating = Qt::FramelessWindowHint | Qt::Tool;
    QPointer<QWidget> meter = new QWidget(&window, floating);
    meter->resize(80, 40);
    DesktopTheme::GameSurfaceHost surface(*game, *f.base.hbox, {loading.data()});

    SurfaceState state;
    const auto place = [&](bool running, bool single = true, bool fullscreen = false) {
        state = {single, running, fullscreen, f.host->GameSlot() != nullptr};
        f.host->SetGameRunning(running);
        const auto plan = PlanGameSurface(state);
        const int moved = surface.Apply(plan, f.host->GameSlot(), f.host->HostWidget());
        QWidget* overlay_slot =
            plan.composition != CompositionAction::Hide ? f.host->OverlaySlot() : nullptr;
        DesktopTheme::PlaceOverlay(*meter, overlay_slot, window, floating);
        QApplication::processEvents();
        return moved;
    };
    const auto swap_connection = QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::CompositionSwapped, f.host.get(),
                     [&] { place(f.host->GameRunning(), state.single_window, state.fullscreen); },
                     Qt::DirectConnection);
    const auto slot_of = [](QWidget* w, QWidget* slot) {
        return slot != nullptr && w->parentWidget() == slot && slot->layout()->indexOf(w) >= 0;
    };
    const auto in_main = [&](QWidget* w) { return f.base.hbox->indexOf(w) >= 0; };

    // Idle: the game is parked hidden in the main layout; the idle node shows, the running ones not.
    CHECK(f.Apply("game")); // the swap already placed the game once
    CHECK(surface.Moves() == 1 && place(false) == 0);
    CHECK(surface.Home() == GameHome::MainLayout && in_main(game) && game->isHidden() && in_main(loading));
    QPointer<QWidget> first_slot = f.host->GameSlot();
    CHECK(first_slot && f.host->OverlaySlot() && !first_slot->isVisible() && list->isVisible());
    CHECK(f.host->HostWidget()->isVisible());

    // The start: the focus was on the collection; the game and the loading screen enter the slot once,
    // the composition stays, the nodes switch.
    auto* grid = list->findChild<GameGrid*>();
    grid->setFocus();
    QApplication::processEvents();
    surface.RememberTrigger(window.focusWidget());
    loading->show();
    meter->show();
    CHECK(place(true) == 2);
    CHECK(slot_of(game, first_slot) && slot_of(loading, first_slot) && game->isHidden() &&
          loading->isVisible());
    CHECK(f.host->HostWidget()->isVisible() && first_slot->isVisible() && !list->isVisible());
    CHECK(slot_of(meter, f.host->OverlaySlot()) && !meter->isWindow() && meter->isVisible());
    CHECK(place(true) == 0 && surface.Moves() == 3); // the same state moves nothing again
    // The loading screen ends: the game shows and takes the focus (MainWindow's LoadingScreen::Hidden).
    loading->hide();
    game->show();
    game->setFocus();
    QApplication::processEvents();
    CHECK(game->isVisible() && window.focusWidget() == game);

    // A theme switch while running re-homes the game into the new slot, shown and focused.
    QPointer<QWidget> old_slot = first_slot;
    CHECK(f.Apply("game2"));
    CHECK(!old_slot); // the old composition is gone, and the game was not inside it
    CHECK(game && slot_of(game, f.host->GameSlot()) && game->isVisible() && window.focusWidget() == game);
    CHECK(f.host->HostWidget()->isVisible() && list->isVisible()); // libraryHost has no visibleWhen here
    CHECK(f.host->HostWidget()->findChild<DesktopTheme::HintsBar*>()->isVisible()); // running node
    // No overlay slot in this layout: the overlay floats again, still shown.
    CHECK(meter->isWindow() && meter->parentWidget() == &window && meter->isVisible());
    // To a theme without a slot: the whole window for the game, the composition hidden.
    CHECK(f.Apply("top"));
    CHECK(game && in_main(game) && game->isVisible() && !f.host->HostWidget()->isVisible());
    CHECK(f.Apply("game"));
    CHECK(game && slot_of(game, f.host->GameSlot()) && f.host->HostWidget()->isVisible() &&
          slot_of(meter, f.host->OverlaySlot()));

    // Fullscreen: only the game; leaving it brings the composition back with the same geometry.
    const QRect composition_at = f.host->HostWidget()->geometry();
    const QRect game_at = game->geometry();
    CHECK(place(true, true, true) == 2);
    CHECK(in_main(game) && game->isVisible() && !f.host->HostWidget()->isVisible());
    CHECK(meter->isWindow() && meter->isVisible());
    CHECK(place(true, true, false) == 2);
    CHECK(slot_of(game, f.host->GameSlot()) && f.host->HostWidget()->isVisible());
    CHECK(f.host->HostWidget()->geometry() == composition_at && game->geometry() == game_at);
    CHECK(slot_of(meter, f.host->OverlaySlot()));

    // Separate window: the game leaves for its own window, the slot stays empty, visibleWhen still holds.
    CHECK(place(true, false) == 2);
    CHECK(game->isWindow() && game->parentWidget() == nullptr && in_main(loading));
    CHECK(f.host->GameSlot()->isVisible() && f.host->GameSlot()->findChildren<QWidget*>().isEmpty());
    CHECK(!list->isVisible());
    CHECK(place(true, true) == 2 && slot_of(game, f.host->GameSlot()));
    game->show(); // MainWindow::ToggleWindowMode shows it after the move, as before

    // The stop: everything back, once; the focus returns to the trigger.
    game->hide();
    CHECK(place(false) == 2);
    CHECK(in_main(game) && in_main(loading) && game->isHidden() && list->isVisible() &&
          !f.host->GameSlot()->isVisible());
    CHECK(place(false) == 0);
    CHECK(surface.RestoreTrigger() && window.focusWidget() == grid);

    // A cancelled boot: nothing moved, so nothing comes back and the focus stays where it is.
    surface.RememberTrigger(grid);
    CHECK(place(false) == 0 && !surface.RestoreTrigger());

    // A slot that is not shown within the composition (it or an ancestor hidden, which the manifest
    // reader refuses; here the idle state hides it): the game takes the main layout with the composition
    // hidden, as with no slot, and the reason is logged once per slot.
    logged_errors_cleared();
    QWidget* const hidden_slot = f.host->GameSlot();
    CHECK(hidden_slot != nullptr && !hidden_slot->isVisibleTo(f.host->HostWidget()));
    CHECK(surface.Apply(in_slot, hidden_slot, f.host->HostWidget()) == 0);
    CHECK(surface.Home() == GameHome::MainLayout && in_main(game) && game->isHidden() &&
          !f.host->HostWidget()->isVisible() && ErroredAbout("game slot is hidden while the game runs"));
    logged_errors_cleared();
    CHECK(surface.Apply(in_slot, hidden_slot, f.host->HostWidget()) == 0 &&
          !ErroredAbout("game slot is hidden while the game runs"));
    // A hidden ancestor counts the same: hide the slot's parent and show the slot itself. A second host
    // (its own stand-in for the game) reports it afresh.
    f.host->SetGameRunning(true);
    QWidget* const slot_parent = hidden_slot->parentWidget();
    CHECK(slot_parent != nullptr && slot_parent != f.host->HostWidget());
    slot_parent->hide();
    CHECK(hidden_slot->isVisibleTo(slot_parent) && !hidden_slot->isVisibleTo(f.host->HostWidget()));
    QPointer<QWidget> probe_game = new QWidget(&window);
    probe_game->hide();
    DesktopTheme::GameSurfaceHost probe(*probe_game, *f.base.hbox);
    logged_errors_cleared();
    CHECK(probe.Apply(in_slot, hidden_slot, f.host->HostWidget()) == 1 && probe.Home() == GameHome::MainLayout &&
          f.base.hbox->indexOf(probe_game) >= 0 && ErroredAbout("game slot is hidden while the game runs"));
    // Shown again, the game goes in; hidden again, it is reported again.
    slot_parent->show();
    CHECK(probe.Apply(in_slot, hidden_slot, f.host->HostWidget()) == 1 && probe.Home() == GameHome::Slot &&
          slot_of(probe_game, hidden_slot));
    slot_parent->hide();
    logged_errors_cleared();
    CHECK(probe.Apply(in_slot, hidden_slot, f.host->HostWidget()) == 1 && probe.Home() == GameHome::MainLayout &&
          ErroredAbout("game slot is hidden while the game runs"));
    slot_parent->show();
    delete probe_game.data();
    f.host->SetGameRunning(false);
    f.host->HostWidget()->show();
    QApplication::processEvents();
    CHECK(place(false) == 0 && f.host->HostWidget()->isVisible());

    // The safety net: a widget the owner leaves in the old slot is kept, hidden, and logged.
    logged_errors_cleared();
    CHECK(place(true) == 2);
    QObject::disconnect(swap_connection);
    CHECK(f.Apply("game"));
    CHECK(game && game->isHidden() && game->parentWidget() == &window && ErroredAbout("old gameSurface slot"));
    // The host itself shows the new composition for the run state: the idle library host stays hidden.
    CHECK(f.host->GameRunning() && !list->isVisible() && f.host->GameSlot()->isVisible());
    CHECK(loading && loading->parentWidget() == &window);
    delete meter.data();
}

// 8.4 item 2: panels, `panel-toggle:<id>`, the title bar buttons, the saved state and the menu entry.
const char* kPanels = R"json({"formatVersion": 1, "id": "panels", "name": "Panels",
  "ui": {"layout": {"type": "column", "children": [
      {"type": "panel", "id": "perf", "title": "PERF", "collapsible": true, "closable": true,
       "maxSize": [0, 200], "titleBar": {"background": "#203040", "text": "#ffffff", "height": 22},
       "children": [{"type": "actions", "items": ["panel-toggle:perf", "panel-toggle:side"]}]},
      {"type": "panel", "id": "side", "children": [{"type": "hints"}]},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"layout": {"type": "column", "children": [{"type": "collection", "view": "grid"}]}}})json";

void ExercisePanels() {
    using DesktopTheme::PanelState;
    ThemeFixture f;
    auto packages = f.host->Packages();
    packages.push_back(ParseOrDie(Json::parse(kPanels)));
    f.host->SetPackages(std::move(packages));

    // The registry: one enabled action per panel, shared, whose operation is the signal.
    QStringList requested;
    QObject::connect(&f.registry, &DesktopTheme::CommandRegistry::PanelToggleRequested,
                     [&](const QString& panel) { requested.push_back(panel); });
    auto* toggle = f.registry.Resolve("panel-toggle:perf");
    CHECK(toggle != nullptr && toggle->isEnabled() && toggle == f.registry.Resolve("panel-toggle:perf"));
    CHECK(f.registry.IsBound("panel-toggle:perf") && f.registry.Resolve("panel-toggle:Perf") == nullptr &&
          !f.registry.Bind("panel-toggle:perf", &f.settings));

    // The saved state is read before the build: `side` comes back closed.
    int saves = 0;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::PanelStatesChanged, [&] { ++saves; });
    f.host->SetPanelStates({{"panels", {{"side", PanelState::Closed}}}});
    CHECK(f.Apply("panels"));
    auto* perf = f.host->HostWidget()->findChild<DesktopTheme::PanelWidget*>(QStringLiteral("perf"));
    auto* side = f.host->HostWidget()->findChild<DesktopTheme::PanelWidget*>(QStringLiteral("side"));
    CHECK(perf && side && perf->isVisible() && side->isHidden() && perf->Title() == QStringLiteral("PERF"));
    CHECK(perf->TitleBar() && perf->TitleBar()->height() == 22 && perf->CollapseButton() &&
          perf->CloseButton() && side->TitleBar() == nullptr && side->CollapseButton() == nullptr);
    CHECK(perf->TitleBar()->palette().color(QPalette::Window) == QColor(0x20, 0x30, 0x40));
    const auto panels = f.host->Panels();
    CHECK(panels.size() == 2 && panels[0].id == "perf" && panels[1].id == "side" &&
          panels[1].state == PanelState::Closed && panels[1].title.isEmpty());

    // "_" goes through the panel-toggle command: collapsed shows only the title bar, under its cap.
    QTest::mouseClick(perf->CollapseButton(), Qt::LeftButton);
    QApplication::processEvents();
    CHECK(requested == QStringList{QStringLiteral("perf")} && perf->State() == PanelState::Collapsed);
    CHECK(perf->Body()->isHidden() && perf->isVisible() && perf->maximumHeight() == 22 && saves == 1);
    CHECK(DesktopTheme::FormatPanelStates(f.host->GetPanelStates()) == "panels=perf:collapsed+side:closed");

    // An actions button naming the toggle opens it again, and the declared maxSize comes back.
    toggle->trigger();
    QApplication::processEvents();
    CHECK(perf->State() == PanelState::Open && !perf->Body()->isHidden() && perf->maximumHeight() == 200);
    CHECK(DesktopTheme::FormatPanelStates(f.host->GetPanelStates()) == "panels=side:closed" && saves == 2);

    // "x" closes; the layout's own show (visibleWhen, a stack) does not bring a closed panel back.
    QTest::mouseClick(perf->CloseButton(), Qt::LeftButton);
    CHECK(perf->State() == PanelState::Closed && perf->isHidden());
    perf->setVisible(true);
    CHECK(perf->isHidden());
    // The menu shows it again, where the layout wants it.
    CHECK(f.host->ChangePanel("perf", DesktopTheme::PanelEvent::Show) && perf->isVisible());
    CHECK(f.host->ChangePanel("side", DesktopTheme::PanelEvent::Toggle) && side->isVisible());
    perf->setVisible(false);
    f.host->ChangePanel("perf", DesktopTheme::PanelEvent::Close);
    f.host->ChangePanel("perf", DesktopTheme::PanelEvent::Show);
    CHECK(perf->isHidden() && perf->State() == PanelState::Open);
    perf->setVisible(true);
    CHECK(perf->isVisible());

    // A panel the layout lacks is a logged no-op.
    logged_warnings_cleared();
    CHECK(!f.host->ChangePanel("nope", DesktopTheme::PanelEvent::Toggle) &&
          WarnedAbout("panel 'nope' is not in the current layout"));

    // A rebuild (resize, reload) reads the saved state again.
    f.host->ChangePanel("side", DesktopTheme::PanelEvent::Toggle);
    CHECK(DesktopTheme::FormatPanelStates(f.host->GetPanelStates()) == "panels=side:collapsed");
    CHECK(f.Apply("classic") && f.Apply("panels"));
    side = f.host->HostWidget()->findChild<DesktopTheme::PanelWidget*>(QStringLiteral("side"));
    CHECK(side && side->State() == PanelState::Collapsed && side->isVisible() && side->Body()->isHidden());
}

// 8.4 item 3: the window reads only the fields of the status leaves on screen, and a new composition
// starts from the last snapshot.
const char* kStatus = R"json({"formatVersion": 1, "id": "status", "name": "Status",
  "ui": {"layout": {"type": "column", "children": [
      {"type": "row", "children": [
          {"type": "status", "id": "fps", "field": "fps", "label": "FPS"},
          {"type": "status", "id": "fps-again", "field": "fps"},
          {"type": "status", "id": "light", "field": "shaderState"}]},
      {"type": "panel", "id": "bottom", "closable": true, "children": [
          {"type": "status", "id": "clock", "field": "clock"}]},
      {"type": "status", "id": "ram", "field": "ram", "visible": false},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"layout": {"type": "column", "children": [{"type": "collection", "view": "grid"}]}}})json";

void ExerciseStatusHost() {
    using DesktopTheme::StatusField;
    ThemeFixture f;
    auto packages = f.host->Packages();
    packages.push_back(ParseOrDie(Json::parse(kStatus)));
    f.host->SetPackages(std::move(packages));
    DesktopTheme::StatusSnapshot snap;
    snap[StatusField::Fps] = QStringLiteral("59 FPS");
    f.host->SetStatus(snap); // before the composition: kept for it
    CHECK(f.Apply("status"));
    const auto fields = f.host->ShownStatusFields();
    CHECK((fields == std::vector<StatusField>{StatusField::Fps, StatusField::ShaderState, StatusField::Clock}));
    auto* fps = f.host->HostWidget()->findChild<DesktopTheme::StatusLeaf*>(QStringLiteral("fps"));
    CHECK(fps && fps->Text() == QStringLiteral("FPS 59 FPS"));
    // A closed panel's leaves are not read.
    CHECK(f.host->ChangePanel("bottom", DesktopTheme::PanelEvent::Close));
    CHECK((f.host->ShownStatusFields() == std::vector<StatusField>{StatusField::Fps, StatusField::ShaderState}));
    snap[StatusField::Fps] = QStringLiteral("30 FPS");
    snap.shader = DesktopTheme::ShaderState::Stall;
    f.host->SetStatus(snap);
    auto* light = f.host->HostWidget()->findChild<DesktopTheme::StatusLeaf*>(QStringLiteral("light"));
    CHECK(fps->Text() == QStringLiteral("FPS 30 FPS") && light && light->State() == DesktopTheme::ShaderState::Stall);
    // Without a window on screen nothing is read.
    f.base.window.hide();
    CHECK(f.host->ShownStatusFields().empty());
    f.base.window.show();
    f.host->ChangePanel("bottom", DesktopTheme::PanelEvent::Show);
}

// 8.6 items 1 to 3: the look of status, actions and the panel title (font from a package file, loaded
// once per composition and released at the next swap), the title bar's art and glyphs, the pressed
// frame and the light's images per state.
const char* kSkin = R"json({"formatVersion": 1, "id": "skin", "name": "Skin",
  "ui": {"style": {"surface": "#3c3f46", "text": "#e4e6ea"}, "layout": {"type": "column", "children": [
      {"type": "panel", "id": "top", "title": "SKIN", "collapsible": true, "closable": true,
       "titleBar": {"background": "#2a2c33", "height": 20,
                    "frame": {"image": "package:art/bar.png", "slice": [3, 6, 3, 6]},
                    "glyphs": {"collapse": "package:art/min.png", "close": "package:art/close.png"},
                    "look": {"font": "fonts/lcd.ttf", "size": 9, "color": "#d6b45a", "align": "center"}},
       "children": [
          {"type": "status", "id": "fps", "field": "fps", "label": "FPS",
           "look": {"font": "fonts/lcd.ttf", "size": 14, "color": "#58ff74", "align": "right", "padding": 2,
                    "frame": {"image": "package:art/lcd.png", "slice": [3, 3, 3, 3]}}},
          {"type": "status", "id": "light", "field": "shaderState",
           "states": {"compiling": {"image": "package:art/led-orange.png"}}},
          {"type": "actions", "id": "keys", "items": [{"command": "settings", "label": "SET"}],
           "look": {"font": "Sans", "color": "#101010", "padding": 1,
                    "frame": {"image": "package:art/key.png", "slice": [4, 4, 4, 4]},
                    "pressedFrame": {"image": "package:art/key-down.png", "slice": [4, 4, 4, 4]}}}]},
      {"type": "libraryHost", "grow": 1}]}},
  "library": {"style": {"font": "fonts/lcd.ttf"},
              "layout": {"type": "column", "children": [{"type": "collection", "view": "list",
                  "rowFields": [{"field": "title"}, {"field": "playTime", "align": "end"}]}]}}})json";

void ExerciseSkinLooks() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    CHECK(dir.mkpath(QStringLiteral("skin/art")) && dir.mkpath(QStringLiteral("skin/fonts")));
    const auto put = [&](const char* name, QSize size, QColor color) {
        CHECK(Solid(size, color).save(dir.filePath(QStringLiteral("skin/art/") + QLatin1String(name)), "PNG"));
    };
    put("bar.png", QSize(24, 16), QColor(0, 0, 0xff));
    put("min.png", QSize(12, 12), QColor(0xff, 0xff, 0));
    put("close.png", QSize(12, 12), QColor(0xff, 0, 0xff));
    put("lcd.png", QSize(16, 16), QColor(0xff, 0, 0));
    put("led-orange.png", QSize(12, 12), QColor(0xff, 0x80, 0));
    put("key.png", QSize(16, 16), QColor(0, 0x80, 0));
    put("key-down.png", QSize(16, 16), QColor(0x80, 0, 0x80));
    // A real font of the shipped EmuAmp package, so registering it gives a family.
    CHECK(QFile::copy(QStringLiteral("dist/themes/emuamp/fonts/VT323-Regular.ttf"),
                      dir.filePath(QStringLiteral("skin/fonts/lcd.ttf"))));
    {
        QFile manifest(dir.filePath(QStringLiteral("skin/theme.json")));
        CHECK(manifest.open(QIODevice::WriteOnly));
        manifest.write(kSkin);
    }
    const auto decode = +[](const std::filesystem::path& path, std::string& error) {
        return !DesktopTheme::ReadPackageImage(path, error).isNull();
    };
    auto loaded = DesktopTheme::LoadPackage(std::filesystem::path(dir.filePath(QStringLiteral("skin")).toStdString()), decode);
    CHECK(std::holds_alternative<DesktopTheme::PackageEntry>(loaded));
    if (!std::holds_alternative<DesktopTheme::PackageEntry>(loaded)) {
        return;
    }
    auto entry = std::get<DesktopTheme::PackageEntry>(std::move(loaded));
    ThemeFixture f;
    auto packages = f.host->Packages();
    packages.push_back(entry.manifest);
    f.host->SetPackages(std::move(packages), {{"skin", entry.resources}});
    CHECK(!QFontDatabase::families().contains(QStringLiteral("VT323")));
    CHECK(f.Apply("skin"));
    f.base.window.resize(900, 400);
    QApplication::processEvents();

    // One registration for the two looks that name the file; the family is the file's.
    CHECK(f.host->LookFontCount() == 1 && f.host->LookFamilies().at("fonts/lcd.ttf") == QStringLiteral("VT323"));
    CHECK(QFontDatabase::families().contains(QStringLiteral("VT323")));
    auto* fps = f.host->HostWidget()->findChild<DesktopTheme::StatusLeaf*>(QStringLiteral("fps"));
    CHECK(fps && fps->font().family() == QStringLiteral("VT323") && fps->font().pointSize() == 14);
    auto* fps_label = fps ? fps->findChild<QLabel*>() : nullptr;
    CHECK(fps_label && fps_label->font().family() == QStringLiteral("VT323") &&
          fps_label->palette().color(QPalette::WindowText) == QColor(0x58, 0xff, 0x74) &&
          (fps_label->alignment() & Qt::AlignRight));
    if (fps != nullptr) {
        // The look's frame is drawn behind the text: its color at the corner.
        const QImage shot = fps->grab().toImage();
        CHECK(shot.pixelColor(1, 1) == QColor(0xff, 0, 0));
        // The text starts inside the cut and the padding.
        CHECK(fps->layout()->contentsMargins().left() == 3 + 2 && fps->layout()->contentsMargins().top() == 3 + 2);
    }

    // The title bar: its art, the title over a patch of the bar color, centered, and image glyphs.
    auto* top = f.host->HostWidget()->findChild<DesktopTheme::PanelWidget*>(QStringLiteral("top"));
    CHECK(top && top->TitleBar() && top->TitleLabel());
    if (top != nullptr && top->TitleBar() != nullptr) {
        const QImage bar = top->TitleBar()->grab().toImage();
        CHECK(bar.pixelColor(1, bar.height() / 2) == QColor(0, 0, 0xff));
        auto* label = top->TitleLabel();
        CHECK(label->font().family() == QStringLiteral("VT323") && label->font().pointSize() == 9 &&
              label->palette().color(QPalette::WindowText) == QColor(0xd6, 0xb4, 0x5a));
        // Centered: as wide as its text, with the art on both sides.
        const int middle = label->geometry().center().x();
        CHECK(label->width() < top->TitleBar()->width() / 2 && std::abs(middle - top->TitleBar()->width() / 2) < 40);
        CHECK(label->contentsMargins().left() == 4); // air around the text on the patch
        const QImage patch = label->grab().toImage();
        CHECK(patch.pixelColor(0, patch.height() / 2) == QColor(0x2a, 0x2c, 0x33));
        CHECK(top->CollapseButton()->text().isEmpty() && !top->CollapseButton()->icon().isNull() &&
              top->CollapseButton()->iconSize() == QSize(12, 12) && top->CloseButton()->text().isEmpty());
        const QImage close = top->CloseButton()->grab().toImage();
        CHECK(close.pixelColor(close.width() / 2, close.height() / 2) == QColor(0xff, 0, 0xff));
    }

    // The buttons: the frame, and the pressed frame while held down.
    auto* keys = f.host->HostWidget()->findChild<QWidget*>(QStringLiteral("keys"));
    auto* key = keys ? keys->findChild<QToolButton*>() : nullptr;
    CHECK(key && key->font().family() == QStringLiteral("Sans"));
    // 8.9 item 1: the package's label on the button, the action's text in its tooltip, also after the
    // action changes (QToolButton copies the action's text again then).
    CHECK(key && key->text() == QStringLiteral("SET") && !key->toolTip().isEmpty() &&
          key->toolTip() == key->defaultAction()->text().remove(QLatin1Char('&')));
    if (key != nullptr) {
        key->defaultAction()->setText(QStringLiteral("Configure again"));
        CHECK(key->text() == QStringLiteral("SET") && key->toolTip() == QStringLiteral("Configure again"));
    }
    // 8.9 item 2: the Library layer's font file reaches the list under the application's sheet.
    {
        int shown = 0;
        for (auto* view : f.base.list->findChildren<QAbstractItemView*>()) {
            if (view->isVisibleTo(&f.base.window)) {
                ++shown;
                CHECK(view->font().family() == QStringLiteral("VT323"));
            }
        }
        CHECK(shown > 0 && !qApp->styleSheet().isEmpty());
    }
    // 8.9 item 3: a row field with no value stays empty; the end column shows nothing, not another field.
    {
        auto* rows = f.base.list->findChild<GameRowList*>();
        const auto first = rows ? rows->model()->index(0, 0) : QModelIndex{};
        CHECK(first.isValid() && first.siblingAtColumn(GameListModel::COLUMN_PLAY_TIME).data().toString().isEmpty());
        CHECK(rows && rows->Delegate()->LineTexts(first) == QStringList{QStringLiteral("Sample")});
    }
    if (key != nullptr) {
        QImage up = key->grab().toImage();
        // Inside the outline the widget style may draw, away from the centered text.
        CHECK(up.pixelColor(8, up.height() / 2) == QColor(0, 0x80, 0));
        key->setDown(true);
        QImage down = key->grab().toImage();
        CHECK(down.pixelColor(8, down.height() / 2) == QColor(0x80, 0, 0x80));
        key->setDown(false);
    }

    // The light: the package's image in the compiling state, the painted light where it gave none.
    auto* light = f.host->HostWidget()->findChild<DesktopTheme::StatusLeaf*>(QStringLiteral("light"));
    CHECK(light && light->HasStateImage(DesktopTheme::ShaderState::Compiling) &&
          !light->HasStateImage(DesktopTheme::ShaderState::Stall));
    if (light != nullptr) {
        DesktopTheme::StatusSnapshot snap;
        snap.shader = DesktopTheme::ShaderState::Compiling;
        f.host->SetStatus(snap);
        const int line = light->fontMetrics().height();
        QImage lit = light->grab().toImage();
        CHECK(lit.pixelColor(static_cast<int>(line * 0.45), light->height() / 2) == QColor(0xff, 0x80, 0));
        snap.shader = DesktopTheme::ShaderState::Stall;
        f.host->SetStatus(snap);
        lit = light->grab().toImage();
        CHECK(lit.pixelColor(static_cast<int>(line * 0.45), light->height() / 2) ==
              DesktopTheme::DefaultShaderStateColor(DesktopTheme::ShaderState::Stall));
    }

    // The next theme releases the file.
    CHECK(f.Apply("classic"));
    CHECK(f.host->LookFontCount() == 0 && !QFontDatabase::families().contains(QStringLiteral("VT323")));

    // A file that does not load as a font (right signature, no font inside) is logged with its path and
    // the element keeps the layer's font.
    {
        QFile broken(dir.filePath(QStringLiteral("skin/fonts/lcd.ttf")));
        CHECK(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write(QByteArray("\x00\x01\x00\x00", 4) + QByteArray(64, 'x'));
    }
    logged_errors_cleared();
    CHECK(f.Apply("skin"));
    CHECK(f.host->LookFontCount() == 0 &&
          ErroredAbout("Theme 'skin' $.ui.layout.children[0].children[0].look.font: the font file"));
    fps = f.host->HostWidget()->findChild<DesktopTheme::StatusLeaf*>(QStringLiteral("fps"));
    CHECK(fps && fps->font().family() == QApplication::font().family() && fps->font().pointSize() == 14);
    CHECK(f.Apply("classic"));
}

const char* kLauncher = R"json({"formatVersion": 1, "id": "launch", "name": "Launch",
  "ui": {"layout": {"type": "libraryHost"}},
  "library": {"style": {"surface": "#111113", "text": "#ececf1", "font": "Sans"},
              "layout": {"type": "column", "children": [
      {"type": "details", "children": [
          {"id": "cover", "type": "image", "sources": ["package:art/solid.png"], "radius": 18,
           "minSize": [120, 120], "maxSize": [120, 120]},
          {"type": "text", "field": "title", "minSize": [0, 90],
           "look": {"font": "fonts/title.ttf", "size": 22, "color": "#a0b0c0", "align": ["center", "bottom"]}},
          {"id": "go", "type": "actions", "items": [{"command": "library-variant:grid", "label": "All"}]}]},
      {"id": "strip", "type": "collection", "view": "carousel", "grow": 1,
       "rowFields": [{"field": "title", "look": {"size": 16, "color": "#9a9aa8"}}]}]},
              "variants": {"home": [], "grid": [
                  {"target": "strip", "set": {"view": "grid"}},
                  {"target": "go", "set": {"items": [{"command": "library-variant:home", "label": "Home"}]}}]}}})json";

// 8.8: the launcher pieces of the format, on a package read from disk like a player's.
void ExerciseLauncherPieces() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir dir(temp.path());
    CHECK(dir.mkpath(QStringLiteral("launch/fonts")) && dir.mkpath(QStringLiteral("launch/art")));
    CHECK(Solid(QSize(64, 64), QColor(0, 0xc0, 0)).save(dir.filePath(QStringLiteral("launch/art/solid.png")), "PNG"));
    CHECK(QFile::copy(QStringLiteral("dist/themes/emuamp/fonts/VT323-Regular.ttf"),
                      dir.filePath(QStringLiteral("launch/fonts/title.ttf"))));
    {
        QFile manifest(dir.filePath(QStringLiteral("launch/theme.json")));
        CHECK(manifest.open(QIODevice::WriteOnly));
        manifest.write(kLauncher);
    }
    const auto decode = +[](const std::filesystem::path& path, std::string& error) {
        return !DesktopTheme::ReadPackageImage(path, error).isNull();
    };
    auto loaded = DesktopTheme::LoadPackage(std::filesystem::path(dir.filePath(QStringLiteral("launch")).toStdString()), decode);
    CHECK(std::holds_alternative<DesktopTheme::PackageEntry>(loaded));
    if (!std::holds_alternative<DesktopTheme::PackageEntry>(loaded)) {
        return;
    }
    auto entry = std::get<DesktopTheme::PackageEntry>(std::move(loaded));
    ThemeFixture f;
    auto packages = f.host->Packages();
    packages.push_back(entry.manifest);
    f.host->SetPackages(std::move(packages), {{"launch", entry.resources}});
    CHECK(f.Apply("launch"));
    f.base.window.resize(900, 500);
    QApplication::processEvents();

    // Item 1: the library's look font is registered with the composition; the text takes the look, over
    // the family the layer's own font gives every widget below its root.
    CHECK(f.host->LookFontCount() == 1 && f.host->LibraryLookFamilies().at("fonts/title.ttf") == QStringLiteral("VT323"));
    const auto texts = LeavesOf<DesktopTheme::TextLeaf>(*f.host);
    CHECK(texts.size() == 1);
    if (!texts.empty()) {
        const QLabel* label = texts.front()->Label();
        CHECK(label->font().family() == QStringLiteral("VT323") && label->font().pointSize() == 22 &&
              label->palette().color(QPalette::WindowText) == QColor(0xa0, 0xb0, 0xc0) &&
              (label->alignment() & Qt::AlignHCenter) && (label->alignment() & Qt::AlignBottom));
    }
    // The row field's look reaches the cards: its size and color, and a taller line under the art.
    auto* strip = f.base.list->findChild<GameCarousel*>();
    CHECK(strip != nullptr);
    if (strip != nullptr) {
        const auto& style = strip->Card()->Style();
        CHECK(style.field_looks.size() == 1 && style.field_looks[0].point_size == 16 &&
              style.field_looks[0].family.isEmpty() && style.field_looks[0].color == QColor(0x9a, 0x9a, 0xa8));
        GameCard plain;
        CardStyle without = style;
        without.field_looks.clear();
        plain.SetStyle(without);
        QFont small = strip->font();
        small.setPointSize(9);
        CHECK(strip->Card()->TextChrome(small) > plain.TextChrome(small));
        CHECK(style.FieldFont(0, small).pointSize() == 16 && without.FieldFont(0, small).pointSize() == 9);
    }

    // Item 3: the image's corners are cut at its radius; the middle is the picture.
    if (strip != nullptr) {
        strip->setCurrentIndex(strip->model()->index(0, 0));
    }
    QTest::qWait(300);
    QApplication::processEvents();
    const auto images = LeavesOf<DesktopTheme::ImageLeaf>(*f.host);
    CHECK(images.size() == 1 && !images.front()->Pixmap().isNull());
    if (!images.empty() && !images.front()->Pixmap().isNull()) {
        const QImage shot = images.front()->grab().toImage();
        const QColor green(0, 0xc0, 0);
        CHECK(shot.pixelColor(shot.width() / 2, shot.height() / 2) == green && shot.pixelColor(1, 1) != green &&
              shot.pixelColor(shot.width() - 2, shot.height() - 2) != green && shot.pixelColor(shot.width() / 2, 1) == green);
    }

    // Item 2: the package's button picks a variant of its library and saves it like the player's pick.
    int committed = 0;
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::Committed, f.host.get(),
                     [&committed](const DesktopTheme::ThemeChoice&) { ++committed; });
    const auto button_titled = [&](const QString& text) -> QToolButton* {
        for (auto* button : f.host->HostWidget()->findChildren<QToolButton*>()) {
            if (button->text() == text && button->isVisibleTo(f.host->HostWidget())) {
                return button;
            }
        }
        return nullptr;
    };
    CHECK(f.registry.IsBound("library-variant:grid") && f.registry.Resolve("library-variant:grid") != nullptr &&
          f.registry.Resolve("library-variant:grid") == f.registry.Resolve("library-variant:grid"));
    auto* all = button_titled(QStringLiteral("All"));
    CHECK(all != nullptr);
    if (all != nullptr) {
        all->click();
        CHECK(f.host->Current().library_variant.empty()); // from the loop, not inside the click
        QApplication::processEvents();
        CHECK(f.host->Current().library_variant == "grid" && committed == 1 &&
              qobject_cast<GameGrid*>(f.base.list->CurrentView()) != nullptr);
    }
    // The old composition goes at the next deferred delete; the new one shows from the loop.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    auto* home = button_titled(QStringLiteral("Home"));
    CHECK(home != nullptr && button_titled(QStringLiteral("All")) == nullptr);
    if (home != nullptr) {
        home->click();
        QApplication::processEvents();
        QApplication::processEvents();
        CHECK(f.host->Current().library_variant == "home" && committed == 2 &&
              qobject_cast<GameCarousel*>(f.base.list->CurrentView()) != nullptr);
    }
    // A library without the variant (Classic has no "home"): the action logs and changes nothing.
    CHECK(f.Apply("classic"));
    CHECK(f.host->LookFontCount() == 0);
    logged_warnings_cleared();
    f.registry.Resolve("library-variant:home")->trigger();
    QApplication::processEvents();
    CHECK(f.host->Current().library_id == "classic" && f.host->Current().library_variant.empty() && committed == 2 &&
          WarnedAbout("Theme 'classic': library variant 'home' is not in this library"));
}

// 8.6 item 4: an interface with `nativeStatusBar: false` hides the window's status bar and greys
// "Show Status Bar" out unchecked; the player's choice is saved as it was and comes back with the
// next theme, also when the setting is read while the theme hides the bar.
void ExerciseStatusBarGate() {
    QWidget window;
    QWidget bar(&window);
    QAction toggle(QStringLiteral("Show Status Bar"));
    toggle.setCheckable(true);
    bool fullscreen = false;
    DesktopTheme::StatusBarGate gate(&toggle, &bar, [&] { return !fullscreen; });
    window.show();
    gate.SetPlayerChoice(true);
    CHECK(toggle.isChecked() && bar.isVisible() && gate.PlayerChoice());

    ThemeFixture f;
    auto packages = f.host->Packages();
    Json own = Json::parse(kPanels);
    own["id"] = "own-bar";
    own["ui"]["nativeStatusBar"] = false;
    packages.push_back(ParseOrDie(own));
    f.host->SetPackages(std::move(packages));
    QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::CompositionSwapped, f.host.get(),
                     [&] { gate.SetThemeAllows(f.host->NativeStatusBar()); });
    CHECK(f.Apply("own-bar") && !f.host->NativeStatusBar());
    CHECK(bar.isHidden() && !toggle.isChecked() && !toggle.isEnabled() && toggle.toolTip().contains(QStringLiteral("own status bar")) &&
          gate.HiddenByTheme() && gate.PlayerChoice());
    // The setting read at startup does not bring the bar back under the theme, and is what is saved.
    gate.SetPlayerChoice(false);
    CHECK(bar.isHidden() && !toggle.isChecked() && !gate.PlayerChoice());
    gate.SetPlayerChoice(true);
    CHECK(bar.isHidden() && !toggle.isChecked() && gate.PlayerChoice());
    // Another theme gives the bar and the menu entry back, as the player had them.
    CHECK(f.Apply("classic") && f.host->NativeStatusBar());
    CHECK(bar.isVisible() && toggle.isChecked() && toggle.isEnabled() && !toggle.toolTip().contains(QStringLiteral("own status bar")) &&
          !gate.HiddenByTheme() && gate.PlayerChoice());
    // In fullscreen the bar stays hidden when it comes back; unchecked it stays hidden too.
    CHECK(f.Apply("own-bar"));
    fullscreen = true;
    CHECK(f.Apply("classic") && bar.isHidden() && toggle.isChecked());
    fullscreen = false;
    toggle.setChecked(false);
    CHECK(f.Apply("own-bar") && !gate.PlayerChoice());
    CHECK(f.Apply("classic") && bar.isHidden() && !toggle.isChecked() && toggle.isEnabled());
}

// 8.6 item 5: in Configure → UI, picking a package's interface selects its library and overlay too,
// and applies the three at once; afterwards each row changes on its own.
void ExerciseJoinedLayersPicker() {
    ThemeFixture f;
    const auto read = [](const std::string& id) {
        std::ifstream file("src/yuzu/theme/packages/" + id + "/theme.json");
        return ParseOrDie(Json::parse(std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()}));
    };
    Json all = Json::parse(kTop);
    all["id"] = "all";
    all["name"] = "All";
    all["overlay"] = {{"blocks", {"fps"}}};
    f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), ParseOrDie(all), read("overlay-padrao")});
    CHECK(f.Apply("classic"));
    std::vector<DesktopTheme::ThemeChoice> applied;
    const auto apply = [&](const DesktopTheme::ThemeChoice& picked) -> std::optional<QString> {
        applied.push_back(picked);
        if (const auto problem = f.host->Preview(picked, QSize(900, 900), QSize(900, 900))) {
            f.host->Cancel();
            return QString::fromStdString(problem->json_path);
        }
        f.host->Commit();
        return std::nullopt;
    };
    DesktopTheme::AppearancePicker picker({.packages = {f.host->Packages(), {}}, .current = f.host->Current(), .apply = apply});
    auto* interface_theme = picker.findChild<QComboBox*>(QStringLiteral("interfaceTheme"));
    auto* library_theme = picker.findChild<QComboBox*>(QStringLiteral("libraryTheme"));
    auto* overlay_theme = picker.findChild<QComboBox*>(QStringLiteral("overlayTheme"));
    CHECK(interface_theme && library_theme && overlay_theme);
    logged_infos.clear();
    interface_theme->setCurrentIndex(interface_theme->findData(QStringLiteral("all")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(applied.size() == 1 && applied[0].ui_id == "all" && applied[0].library_id == "all" &&
          applied[0].overlay_id == "all");
    CHECK(library_theme->currentData().toString() == QStringLiteral("all") &&
          overlay_theme->currentData().toString() == QStringLiteral("all"));
    CHECK(f.host->Current().library_id == "all" && f.host->Current().overlay_id == "all");
    CHECK(std::ranges::count(logged_infos,
                             std::string("Theme 'all' interface picked; its library and overlay layers came along")) == 1);
    // Afterwards the library changes alone.
    library_theme->setCurrentIndex(library_theme->findData(QStringLiteral("classic")));
    CHECK(applied.size() == 2 && applied[1].ui_id == "all" && applied[1].library_id == "classic" &&
          applied[1].overlay_id == "all");
    CHECK(f.Apply("classic"));
}

namespace {

// Media of the preview: covers, screenshots and logos drawn on the fly under a media directory, for
// some of the games only, so the preview shows what a package does with art that is missing.
struct PreviewGame {
    const char* title;
    bool cover;
    bool screenshot;
    bool logo;
    bool icon;
};

void WritePreviewMedia(const QDir& media, u64 program_id, const PreviewGame& game, int hue) {
    const QString id = QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char('0')).toUpper();
    CHECK(media.mkpath(id));
    const QString dir = media.filePath(id);
    const QString title = QString::fromLatin1(game.title);
    const auto gradient = [&](QSize size, int h) {
        QImage image(size, QImage::Format_ARGB32);
        QPainter painter(&image);
        QLinearGradient fill(0, 0, size.width() * 0.4, size.height());
        fill.setColorAt(0, QColor::fromHsv(h % 360, 170, 200));
        fill.setColorAt(1, QColor::fromHsv((h + 50) % 360, 220, 70));
        painter.fillRect(image.rect(), fill);
        return image;
    };
    if (game.cover) {
        QImage cover = gradient(QSize(600, 800), hue);
        QPainter painter(&cover);
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setPixelSize(56);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(QRect(30, 40, 540, 400), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, title);
        painter.end();
        CHECK(cover.save(dir + QStringLiteral("/cover.png"), "PNG"));
    }
    if (game.screenshot) {
        QImage shot = gradient(QSize(1920, 1080), hue + 20);
        QPainter painter(&shot);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 60));
        painter.drawEllipse(QPointF(1300, 420), 380, 380);
        QLinearGradient shade(0, 600, 0, 1080);
        shade.setColorAt(0, QColor(0, 0, 0, 0));
        shade.setColorAt(1, QColor(0, 0, 0, 110));
        painter.setBrush(shade);
        painter.drawRect(QRect(0, 600, 1920, 480));
        painter.end();
        CHECK(shot.save(dir + QStringLiteral("/screenshot.png"), "PNG"));
    }
    if (game.logo) {
        QImage logo(900, 300, QImage::Format_ARGB32);
        logo.fill(Qt::transparent);
        QPainter painter(&logo);
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setPixelSize(84);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(logo.rect(), Qt::AlignCenter | Qt::TextWordWrap, title);
        painter.end();
        CHECK(logo.save(dir + QStringLiteral("/logo.png"), "PNG"));
    }
}

} // namespace

// Cloud preview of one package of dist/themes/ (8.6, 8.12, 8.14), off by default: with THEME_PREVIEW_DIR naming a
// folder, the applied composition is grabbed at 1280x720 and 1920x1080 as <package>-idle-*.png (no game) and,
// when the interface has a game surface, <package>-running-*.png ("running": a dark gray widget in the game's
// place, the overlay and the status fields fed by hand). THEME_PREVIEW_PACKAGE picks the package (default
// emuamp). Eight games, some with art and some without; the focus sits on a game with art (idle) and then
// on one without (<package>-bare-*.png). Only at a scale of 1, so the 150% run does not write the same files
// again. Each library variant is grabbed too, as <package>-<variant>-*.png, and an overlay that floats (no
// overlay slot) as <package>-overlay.png. Not a test: nothing is checked beyond the theme applying, and no
// case is counted.
void CaptureThemePreview() {
    const QString out = qEnvironmentVariable("THEME_PREVIEW_DIR");
    if (out.isEmpty() || qApp->devicePixelRatio() != 1.0) {
        return;
    }
    const QString package_name = qEnvironmentVariableIsSet("THEME_PREVIEW_PACKAGE")
                                     ? qEnvironmentVariable("THEME_PREVIEW_PACKAGE")
                                     : QStringLiteral("emuamp");
    const std::string package_id = package_name.toStdString();
    CHECK(QDir().mkpath(out));
    QTemporaryDir media_root;
    CHECK(media_root.isValid());
    const QDir media(media_root.filePath(QStringLiteral("media")));
    CHECK(QDir().mkpath(media.path()));
    ThemeFixture f;
    f.base.list->SetMediaDirectory(std::filesystem::path(media.path().toStdString()));
    static constexpr PreviewGame games[] = {
        {"Fire Emblem: Fortune's Weave", true, true, true, true},
        {"Donkey Kong Bananza", true, true, false, true},
        {"Pokopia", true, false, false, true},
        {"Zelda: Ocarina of Time", true, true, true, true},
        {"Metroid Prime 4: Beyond", false, false, false, true},
        {"Mario Kart World", true, true, true, true},
        {"Kirby Air Riders", true, false, false, true},
        {"Super Mario Party Jamboree", false, false, false, false},
    };
    // Mario Kart World has every kind of art and sits in the middle of the list whatever its order;
    // Metroid Prime 4 has only an icon (the "bare" shot).
    constexpr int kWithArt = 5;
    constexpr int kBare = 4;
    // The icons stand in for the games' own: a gradient with a disc, so a backdrop made of one is not flat.
    QImage icon_image(QSize(256, 256), QImage::Format_ARGB32);
    {
        QPainter painter(&icon_image);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient fill(0, 0, 256, 256);
        fill.setColorAt(0, QColor(0x30, 0x90, 0xd0));
        fill.setColorAt(1, QColor(0x10, 0x30, 0x80));
        painter.fillRect(icon_image.rect(), fill);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 90));
        painter.drawEllipse(QPointF(170, 90), 60, 60);
    }
    QByteArray icon;
    {
        QBuffer buffer(&icon);
        CHECK(buffer.open(QIODevice::WriteOnly) && icon_image.save(&buffer, "PNG"));
    }
    for (int i = 0; i < 8; ++i) {
        const u64 id = kProgram + 1 + static_cast<u64>(i);
        WritePreviewMedia(media, id, games[i], i * 47);
        auto row = LeafRow(f.base.file.fileName(), QString::fromLatin1(games[i].title), id,
                           i == kBare ? QString{}
                                      : QStringLiteral("A short synopsis of the game, as the local metadata gives it."),
                           games[i].icon ? icon : QByteArray());
        if (i == kWithArt) {
            // Every local metadata field (8.16), as the worker writes them from scraped/metadata.json; the
            // bare game keeps only its title and icon (8.18 acceptance).
            auto* item = row.front();
            item->setData(QStringLiteral("Preview Studio"), GameListItemPath::DeveloperRole);
            item->setData(QStringLiteral("Preview Publishing"), GameListItemPath::PublisherRole);
            item->setData(QStringLiteral("Racing"), GameListItemPath::GenreRole);
            item->setData(QStringLiteral("2025-06-05"), GameListItemPath::ReleaseDateRole);
            item->setData(QStringLiteral("1-8"), GameListItemPath::PlayersRole);
            item->setData(0.9, GameListItemPath::RatingRole);
        }
        f.base.source->AddEntry(row, f.base.folder);
    }
    f.base.source->DonePopulating({});
    f.base.list->SetReduceMotion(true);
    std::vector<DesktopTheme::BuiltinSource> builtins;
    for (const auto id : DesktopTheme::BuiltinIds) {
        QFile file(QStringLiteral(":/themes/%1/theme.json").arg(QLatin1String(id.data(), static_cast<qsizetype>(id.size()))));
        CHECK(file.open(QIODevice::ReadOnly));
        builtins.push_back({std::string(id), file.readAll().toStdString()});
    }
    QTemporaryDir none;
    const auto catalog = DesktopTheme::BuildCatalog(
        builtins, std::filesystem::path(none.path().toStdString()) / "themes", "dist/themes",
        +[](const std::filesystem::path& path, std::string& error) {
            return !DesktopTheme::ReadPackageImage(path, error).isNull();
        });
    CHECK(catalog.problems.empty());
    f.host->SetPackages(catalog.manifests, DesktopTheme::ResourceIndex(catalog));
    const auto manifest_of = [&](const std::string& id) {
        return std::ranges::find(catalog.manifests, id, &DesktopTheme::Manifest::id);
    };
    const auto package = manifest_of(package_id);
    CHECK(package != catalog.manifests.end());
    if (package == catalog.manifests.end()) {
        return; // the line above already counted the failure; the name is not under dist/themes
    }
    f.before.hide();
    f.after.hide();
    f.base.hbox->setContentsMargins(0, 0, 0, 0);
    f.base.hbox->setSpacing(0);
    // A layer the package does not have keeps the shipped default.
    DesktopTheme::ThemeChoice choice;
    choice.ui_id = package->ui ? package_id : "classic";
    choice.library_id = package->library ? package_id : "classic";
    choice.overlay_id = package->overlay ? package_id : "overlay-padrao";
    const auto settle = [] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        for (int i = 0; i < 5; ++i) {
            QApplication::processEvents();
        }
    };
    QWidget game;
    game.setObjectName(QStringLiteral("previewGame"));
    game.setAutoFillBackground(true);
    QPalette gray = game.palette();
    gray.setColor(QPalette::Window, QColor(0x40, 0x40, 0x40));
    game.setPalette(gray);
    OverlayView overlay;
    const auto* overlay_manifest = &*manifest_of(choice.overlay_id);
    overlay.SetTheme(std::get<DesktopTheme::OverlaySettings>(
                         DesktopTheme::ResolveOverlay(choice.overlay_id, *overlay_manifest->overlay, "", {})),
                     {});
    auto snapshot = std::make_shared<OverlaySnapshot>();
    snapshot->fps = {QStringLiteral("59.9"), QStringLiteral("57"), QStringLiteral("59.8"), QStringLiteral("60")};
    snapshot->frametime = {QStringLiteral("16.7 ms"), QStringLiteral("15.9"), QStringLiteral("16.7"), QStringLiteral("21.0")};
    for (int i = 0; i < 90; ++i) {
        snapshot->graph.push_back(52.0 + (i * 37 % 9));
    }
    snapshot->ram = {QStringLiteral("ram: 3120 MiB")};
    snapshot->ram_free = {QStringLiteral("ram free: 9800 MiB"), OverlaySnapshot::Level::Good};
    overlay.SetSnapshot(snapshot);
    DesktopTheme::StatusSnapshot status;
    using DesktopTheme::StatusField;
    status[StatusField::GameTitle] = QStringLiteral("Fire Emblem: Fortune's Weave");
    status[StatusField::ActiveTime] = QStringLiteral("12:48");
    status[StatusField::BuildName] = QStringLiteral("Vibeden ui/temas-v1");
    status[StatusField::Backend] = QStringLiteral("Vulkan");
    status[StatusField::DockedMode] = QStringLiteral("Docked");
    status[StatusField::Scale] = QStringLiteral("2x");
    status[StatusField::Resolution] = QStringLiteral("3840x2160");
    status[StatusField::Fps] = QStringLiteral("59.9 FPS");
    status[StatusField::FrameTime] = QStringLiteral("16.7 ms");
    status[StatusField::Vram] = QStringLiteral("5200 / 16384 MiB");
    status[StatusField::Controller] = QStringLiteral("Pro Controller");
    status[StatusField::Clock] = QStringLiteral("21:47");
    status[StatusField::Ram] = QStringLiteral("3120 MiB");
    status[StatusField::RamFree] = QStringLiteral("9800 MiB");
    status[StatusField::Cpu] = QStringLiteral("38%");
    status.shader = DesktopTheme::ShaderState::Compiling;
    status.shader_count = 12;
    status.battery = {DesktopTheme::BatteryIndicator::Kind::Bars, 3, false};
    DesktopTheme::StatusSnapshot idle;
    idle[StatusField::BuildName] = status[StatusField::BuildName];
    idle[StatusField::Backend] = status[StatusField::Backend];
    idle[StatusField::DockedMode] = status[StatusField::DockedMode];
    idle[StatusField::Controller] = status[StatusField::Controller];
    idle[StatusField::Clock] = status[StatusField::Clock];
    idle.battery = status.battery;
    const auto focus = [&](const char* title) {
        auto* view = qobject_cast<QAbstractItemView*>(f.base.list->CurrentView());
        CHECK(view != nullptr);
        if (view != nullptr) {
            view->setCurrentIndex(RowTitled(view, QString::fromLatin1(title)));
            if (auto* strip = qobject_cast<GameCarousel*>(view)) {
                strip->SettleOn(strip->currentIndex());
            }
        }
        // The art is decoded off the event loop: give it time to arrive before the grab.
        QTest::qWait(400);
        settle();
    };
    const QString prefix = out + QLatin1Char('/') + package_name;
    // The cards of a themed strip take their size from the game icon size setting (64 by default).
    const auto saved_icon_size = UISettings::values.game_icon_size.GetValue();
    if (qEnvironmentVariableIsSet("THEME_PREVIEW_ICON_SIZE")) {
        UISettings::values.game_icon_size = qEnvironmentVariableIntValue("THEME_PREVIEW_ICON_SIZE");
    }
    for (const QSize size : {QSize(1280, 720), QSize(1920, 1080)}) {
        f.base.window.resize(size);
        settle();
        f.host->SetGameRunning(false);
        CHECK(!f.host->Apply(choice, size, size));
        f.host->SetStatus(idle);
        settle();
        const QString suffix = QStringLiteral("%1x%2.png").arg(size.width()).arg(size.height());
        focus(games[kWithArt].title);
        CHECK(f.base.window.grab().save(prefix + QStringLiteral("-idle-") + suffix));
        focus(games[kBare].title);
        CHECK(f.base.window.grab().save(prefix + QStringLiteral("-bare-") + suffix));
        // Each library variant of the package (8.8): <package>-<variant>-<size>.png, then the base again.
        if (package->library) {
            for (const auto& [variant, unused] : package->library->variants) {
                auto shown = choice;
                shown.library_variant = variant;
                CHECK(!f.host->Apply(shown, size, size));
                settle();
                focus(games[kWithArt].title);
                CHECK(f.base.window.grab().save(prefix + QLatin1Char('-') + QString::fromStdString(variant) +
                                                QLatin1Char('-') + suffix));
            }
            CHECK(!f.host->Apply(choice, size, size));
            settle();
        }
        focus(games[kWithArt].title);
        if (f.host->GameSlot() == nullptr) {
            continue; // an interface without a game surface: the game takes the whole window
        }
        f.host->GameSlot()->layout()->addWidget(&game);
        if (f.host->OverlaySlot() != nullptr) {
            f.host->OverlaySlot()->layout()->addWidget(&overlay);
        }
        game.show();
        overlay.show();
        f.host->SetGameRunning(true);
        f.host->SetStatus(status);
        settle();
        CHECK(f.base.window.grab().save(prefix + QStringLiteral("-running-") + suffix));
        if (f.host->OverlaySlot() == nullptr && size.width() == 1280) {
            // The overlay floats over the game in the app: grabbed on its own, over the game's gray.
            overlay.setParent(&game);
            overlay.adjustSize();
            overlay.show();
            settle();
            CHECK(overlay.grab().save(prefix + QStringLiteral("-overlay.png")));
        }
        game.setParent(nullptr);
        overlay.setParent(nullptr);
    }
    UISettings::values.game_icon_size = saved_icon_size;
    CHECK(f.Apply("classic"));
}

// 8.20: the `setting` leaf and `settings-menu:<panel>` over the injected registry. Only the player's
// gesture writes; building, syncing, a theme switch and a preview read.
constexpr const char* kSettings = R"json({
  "formatVersion": 1, "id": "settings", "name": "Settings",
  "ui": {"layout": {"type": "column", "children": [
    {"type": "panel", "id": "quick", "title": "QUICK", "children": [
      {"type": "setting", "key": "video.antialiasing"},
      {"type": "row", "children": [{"type": "setting", "key": "audio.volume", "look": {"size": 9, "color": "#58ff74"}}]}
    ]},
    {"type": "actions", "items": ["settings-menu:quick", {"command": "settings-menu:quick", "label": "QS"}]},
    {"type": "libraryHost", "grow": 1}
  ]}},
  "library": {"layout": {"type": "collection", "view": "grid"}}
})json";

void ExerciseThemeSettings() {
    ThemeFixture f;
    auto& sim = f.simulated;
    auto packages = f.host->Packages();
    packages.push_back(ParseOrDie(Json::parse(kSettings)));
    f.host->SetPackages(std::move(packages));
    CHECK(f.Apply("settings"));
    CHECK(sim.writes == 0);
    const auto leaves = f.host->HostWidget()->findChildren<DesktopTheme::SettingLeaf*>();
    CHECK(leaves.size() == 2);
    DesktopTheme::SettingLeaf* aa = nullptr;
    DesktopTheme::SettingLeaf* volume = nullptr;
    for (auto* leaf : leaves) {
        (leaf->Key() == "video.antialiasing" ? aa : volume) = leaf;
    }
    CHECK(aa && volume && aa->Combo() && !aa->Slider() && volume->Slider() && !volume->Combo());
    CHECK(aa->Label()->text() == QStringLiteral("Anti-aliasing") && aa->Combo()->count() == 3 &&
          aa->Combo()->currentData().toInt() == 1 && aa->Combo()->currentText() == QStringLiteral("FXAA"));
    CHECK(volume->Slider()->value() == 100 && volume->ValueLabel()->text() == QStringLiteral("100") &&
          volume->Slider()->maximum() == 200 && volume->Slider()->pageStep() == 5);
    CHECK(volume->Label()->font().pointSize() == 9 &&
          volume->Label()->palette().color(QPalette::WindowText) == QColor(0x58, 0xff, 0x74));

    // Two buttons for the same panel, each with its own menu; the package's label names the second.
    QList<QToolButton*> menu_buttons;
    for (auto* button : f.Buttons()) {
        if (button->property("themeSettingsMenu").toString() == QStringLiteral("quick")) {
            menu_buttons.push_back(button);
        }
    }
    CHECK(menu_buttons.size() == 2 && menu_buttons[0]->menu() && menu_buttons[1]->menu() &&
          menu_buttons[0]->menu() != menu_buttons[1]->menu() && menu_buttons[1]->text() == QStringLiteral("QS") &&
          menu_buttons[0]->popupMode() == QToolButton::InstantPopup);
    QMenu* menu = menu_buttons[0]->menu();
    auto* aa_menu = menu->findChild<QMenu*>(QStringLiteral("video.antialiasing"));
    auto* volume_slider = menu->findChild<QSlider*>(QStringLiteral("audio.volume"));
    CHECK(aa_menu && volume_slider && menu->actions().size() == 2 &&
          menu->actions()[0]->menu() == aa_menu && qobject_cast<QWidgetAction*>(menu->actions()[1]));
    const auto checked_value = [&] {
        for (auto* action : aa_menu->actions()) {
            if (action->isChecked()) {
                return action->data().toInt();
            }
        }
        return -1;
    };
    // The leaf and the menu show the same value.
    CHECK(checked_value() == aa->Combo()->currentData().toInt() && volume_slider->value() == volume->Slider()->value());

    // The player's pick on the leaf writes once, and the menu follows.
    emit aa->Combo()->activated(2);
    CHECK(sim.writes == 1 && sim.antialiasing == 2 && checked_value() == 2);
    volume->Slider()->triggerAction(QAbstractSlider::SliderPageStepAdd);
    CHECK(sim.writes == 2 && sim.volume == 105 && volume_slider->value() == 105 &&
          volume->ValueLabel()->text() == QStringLiteral("105"));
    // The player's pick in the menu writes once, and the leaf follows.
    aa_menu->actions()[0]->trigger();
    CHECK(sim.writes == 3 && sim.antialiasing == 0 && aa->Combo()->currentData().toInt() == 0);
    volume_slider->triggerAction(QAbstractSlider::SliderSingleStepSub);
    CHECK(sim.writes == 4 && sim.volume == 104 && volume->Slider()->value() == 104);

    // A change made elsewhere (the native control, a hotkey) updates both without writing.
    sim.antialiasing = 1;
    sim.volume = 30;
    sim.registry.NotifyChanged("video.antialiasing");
    sim.registry.NotifyChanged("audio.volume");
    CHECK(sim.writes == 4 && aa->Combo()->currentData().toInt() == 1 && checked_value() == 1 &&
          volume->Slider()->value() == 30 && volume_slider->value() == 30);

    // Scope: while the game has its own config, the label says so (leaf and menu).
    sim.per_game = true;
    sim.registry.NotifyChanged("video.antialiasing");
    CHECK(aa->Label()->text() == QStringLiteral("Anti-aliasing (this game)") &&
          aa_menu->title() == QStringLiteral("Anti-aliasing (this game)") && sim.writes == 4);
    sim.per_game = false;

    // The registry refuses a value outside the setting and an unknown ID, without writing.
    sim.registry.Write("video.antialiasing", 7);
    sim.registry.Write("audio.volume", 201);
    sim.registry.Write("video.unknown", 1);
    CHECK(sim.writes == 4);
    DesktopTheme::SettingEntry stray{.id = "video.unknown", .label = QStringLiteral("VSync"), .options = {{0, {}}}};
    stray.read = [] { return 0; };
    stray.write = [](int) {};
    stray.per_game = [] { return false; };
    CHECK(!sim.registry.Register(stray));
    stray.id = "audio.volume";
    CHECK(!sim.registry.Register(stray));

    // Switching themes, a preview and its cancel only read.
    CHECK(f.Apply("top"));
    CHECK(f.Apply("settings"));
    CHECK(!f.host->Preview({"lateral", "", "lateral", ""}, QSize(900, 900), QSize(900, 900)));
    f.host->Cancel();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!f.host->Preview({"settings", "", "settings", ""}, QSize(900, 900), QSize(900, 900)));
    f.host->Cancel();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(sim.writes == 4);
    const auto rebuilt = f.host->HostWidget()->findChildren<DesktopTheme::SettingLeaf*>();
    CHECK(rebuilt.size() == 2);
    for (auto* leaf : rebuilt) {
        CHECK(leaf->Key() == "video.antialiasing" ? leaf->Combo()->currentData().toInt() == 1
                                                  : leaf->Slider()->value() == 30);
    }

    // Without the window's registry a setting leaf and a settings menu are build problems at their path.
    const auto package = ParseOrDie(Json::parse(kSettings));
    const auto& layout = package.ui->layout->base;
    const auto no_registry = DesktopTheme::BuildHost(layout, "$.ui.layout", f.registry);
    const auto* problem = std::get_if<DesktopTheme::BuildProblem>(&no_registry);
    CHECK(problem && problem->json_path == "$.ui.layout.children[0].children[0].key");
    DesktopTheme::Node menu_only = layout;
    menu_only.children.erase(menu_only.children.begin());
    DesktopTheme::Node panel = layout.children[0];
    panel.visible = false;
    menu_only.children.push_back(panel);
    DesktopTheme::SettingRegistry partial;
    DesktopTheme::LeafContext partial_leaves;
    partial_leaves.settings = &partial;
    const auto lacking = DesktopTheme::BuildHost(menu_only, "$.ui.layout", f.registry, {}, partial_leaves);
    problem = std::get_if<DesktopTheme::BuildProblem>(&lacking);
    CHECK(problem && problem->json_path == "$.ui.layout.children[0].items[0]");
}

// 8.22 items 2, 3, 5 and 6 over a registry of its own: options that change rebuild the controls without
// writing, a value outside them shows off and is not written, an unavailable setting is off with its
// reason, and a slider gesture logs its trail line once, with the final value.
void ExerciseSettingOptions() {
    DesktopTheme::SettingRegistry registry;
    int vsync = 1;
    int volume = 100;
    int writes = 0;
    const auto names = [](int value) {
        static const char* const texts[] = {"Immediate", "Mailbox", "FIFO", "FIFO Relaxed"};
        return value >= 0 && value < 4 ? QString::fromUtf8(texts[value]) : QString{};
    };
    DesktopTheme::SettingEntry entry{.id = "video.vsync", .label = QStringLiteral("VSync"),
                                     .options = {{0, QStringLiteral("Immediate")}, {2, QStringLiteral("FIFO")}}};
    entry.value_text = names;
    entry.read = [&vsync] { return vsync; };
    entry.write = [&](int value) {
        ++writes;
        vsync = value;
        registry.NotifyChanged("video.vsync");
    };
    entry.per_game = [] { return false; };
    logged_warnings_cleared();
    CHECK(registry.Register(std::move(entry)));
    CHECK(WarnedAbout("'video.vsync': the current value 1 is not among the 2 options"));
    DesktopTheme::SettingEntry range{.id = "audio.volume", .label = QStringLiteral("Volume"), .minimum = 0,
                                     .maximum = 200, .step = 1, .page_step = 5};
    range.read = [&volume] { return volume; };
    range.write = [&](int value) {
        ++writes;
        volume = value;
        registry.NotifyChanged("audio.volume");
    };
    range.per_game = [] { return false; };
    CHECK(registry.Register(std::move(range)));
    int changes = 0;
    QObject::connect(&registry, &DesktopTheme::SettingRegistry::Changed, [&changes] { ++changes; });

    // A value outside the list: shown last and off, current, never written (item 3).
    QWidget window;
    auto* leaf = new DesktopTheme::SettingLeaf("video.vsync", registry, &window);
    auto* combo = leaf->Combo();
    const auto item_enabled = [](QComboBox* box, int row) {
        return qobject_cast<QStandardItemModel*>(box->model())->item(row)->isEnabled();
    };
    CHECK(combo->count() == 3 && combo->itemText(2) == QStringLiteral("Mailbox (not supported here)") &&
          !item_enabled(combo, 2) && item_enabled(combo, 0) && combo->currentIndex() == 2 && writes == 0);
    emit combo->activated(2);
    CHECK(writes == 0 && vsync == 1);
    QMenu menu;
    DesktopTheme::FillSettingsMenu(menu, {"video.vsync", "audio.volume"}, registry);
    auto* submenu = menu.findChild<QMenu*>(QStringLiteral("video.vsync"));
    const auto checked = [&submenu] {
        for (auto* action : submenu->actions()) {
            if (action->isChecked()) {
                return action;
            }
        }
        return static_cast<QAction*>(nullptr);
    };
    CHECK(submenu && submenu->actions().size() == 3 && checked() == submenu->actions()[2] &&
          !checked()->isEnabled() && checked()->text() == QStringLiteral("Mailbox (not supported here)"));
    checked()->trigger();
    CHECK(writes == 0);

    // The list changes (another device): rebuilt with signals blocked, nothing written (item 5).
    QAction* old_action = submenu->actions()[0];
    CHECK(registry.SetOptions("video.vsync",
                              {{0, QStringLiteral("Immediate")}, {1, QStringLiteral("Mailbox")}, {2, QStringLiteral("FIFO")}},
                              true, {}));
    CHECK(changes == 1 && writes == 0 && combo->count() == 3 && item_enabled(combo, 2) &&
          combo->currentData().toInt() == 1 && combo->currentText() == QStringLiteral("Mailbox"));
    CHECK(submenu->actions().size() == 3 && !submenu->actions().contains(old_action) && checked() &&
          checked()->data().toInt() == 1 && checked()->isEnabled());
    // The same list again is no change: no signal, no rebuild.
    QAction* kept = submenu->actions()[0];
    CHECK(registry.SetOptions("video.vsync",
                              {{0, QStringLiteral("Immediate")}, {1, QStringLiteral("Mailbox")}, {2, QStringLiteral("FIFO")}},
                              true, {}));
    CHECK(changes == 1 && submenu->actions()[0] == kept);
    // A sync of the value alone, or the menu opening, keeps the items.
    registry.NotifyChanged("video.vsync");
    emit menu.aboutToShow();
    CHECK(submenu->actions()[0] == kept);
    // The player's pick still writes once, from the leaf and from the rebuilt menu.
    emit combo->activated(0);
    CHECK(writes == 1 && vsync == 0 && checked()->data().toInt() == 0);
    submenu->actions()[2]->trigger();
    CHECK(writes == 2 && vsync == 2 && combo->currentData().toInt() == 2);

    // Unavailable (the Null renderer): off with the reason, and a write is refused (item 2).
    logged_errors_cleared();
    CHECK(registry.SetOptions("video.vsync", {}, false, QStringLiteral("Not available with the Null renderer")));
    CHECK(!combo->isEnabled() && leaf->toolTip() == QStringLiteral("Not available with the Null renderer") &&
          !submenu->isEnabled() &&
          submenu->menuAction()->toolTip() == QStringLiteral("Not available with the Null renderer") &&
          combo->count() == 1 && combo->currentText() == QStringLiteral("FIFO (not supported here)"));
    registry.Write("video.vsync", 2);
    CHECK(writes == 2 && ErroredAbout("'video.vsync' is not available"));
    CHECK(!registry.SetOptions("audio.volume", {}, true, {}) && !registry.SetOptions("video.nothing", {}, true, {}));
    CHECK(registry.SetOptions("video.vsync", {{2, QStringLiteral("FIFO")}}, true, {}));
    CHECK(combo->isEnabled() && leaf->toolTip().isEmpty() && submenu->isEnabled() && writes == 2);

    // One trail line per slider gesture, with the final value; every step still writes (item 6).
    const auto trail_lines = [] {
        return std::ranges::count_if(logged_infos, [](const std::string& line) {
            return line.starts_with("Theme setting 'audio.volume' =");
        });
    };
    logged_infos.clear();
    auto* volume_leaf = new DesktopTheme::SettingLeaf("audio.volume", registry, &window);
    auto* slider = volume_leaf->Slider();
    slider->setSliderDown(true);
    slider->triggerAction(QAbstractSlider::SliderSingleStepAdd);
    slider->triggerAction(QAbstractSlider::SliderSingleStepAdd);
    slider->triggerAction(QAbstractSlider::SliderSingleStepAdd);
    CHECK(writes == 5 && volume == 103 && trail_lines() == 0);
    slider->setSliderDown(false); // sliderReleased
    CHECK(trail_lines() == 1 && logged_infos.back() == "Theme setting 'audio.volume' = 103 (global) from theme");
    slider->setSliderDown(false);
    CHECK(trail_lines() == 1);
    // A key press is a gesture of its own.
    slider->triggerAction(QAbstractSlider::SliderSingleStepSub);
    CHECK(writes == 6 && trail_lines() == 2);
    // The menu's slider logs when the menu closes.
    auto* menu_slider = menu.findChild<QSlider*>(QStringLiteral("audio.volume"));
    menu_slider->triggerAction(QAbstractSlider::SliderPageStepAdd);
    menu_slider->triggerAction(QAbstractSlider::SliderPageStepAdd);
    CHECK(writes == 8 && volume == 112 && trail_lines() == 2);
    emit menu.aboutToHide();
    CHECK(trail_lines() == 3 && logged_infos.back() == "Theme setting 'audio.volume' = 112 (global) from theme");
    emit menu.aboutToHide();
    CHECK(trail_lines() == 3);
    // A theme switch in the middle of a drag keeps the line.
    slider->setSliderDown(true);
    slider->triggerAction(QAbstractSlider::SliderSingleStepAdd);
    CHECK(trail_lines() == 3);
    delete volume_leaf;
    CHECK(trail_lines() == 4 && logged_infos.back() == "Theme setting 'audio.volume' = 113 (global) from theme");
}

// 8.20 items 2 and 7 and 8.22: MainWindow's registry entries, SetVolume, SetAntiAliasing,
// SetVSyncMode, UpdateVSyncOptions and the native syncs, compiled from main_window.cpp into this
// fixture (the window itself does not build here). The slider is wired as the window wires it.
struct NativeSettings : QObject {
    static QString tr(const char* text, const char* = nullptr, int = -1) {
        return QString::fromUtf8(text);
    }
    QSlider* volume_slider = nullptr;
    QAction* mute_toggle_action = nullptr;
    QPushButton* volume_button = nullptr;
    QPushButton* aa_status_button = nullptr;
    DesktopTheme::SettingRegistry* theme_settings = nullptr;
    std::vector<VkDeviceInfo::Record> vk_device_records;
    void InitializeThemeSettings();
    void UpdateVSyncOptions();
    void SetVSyncMode(Settings::VSyncMode mode);
    void SetVolume(int percent);
    void SetAntiAliasing(Settings::AntiAliasing mode);
    void UpdateAAText();
    void UpdateVolumeUI();
};

#include "native_settings.inc"

void ExerciseNativeSettingSync() {
    QSlider slider(Qt::Horizontal);
    slider.setMaximum(200);
    QAction mute(QStringLiteral("Mute"));
    mute.setCheckable(true);
    QPushButton volume_button;
    QPushButton aa_button;
    aa_button.setCheckable(true);
    DesktopTheme::SettingRegistry registry;
    NativeSettings window;
    window.volume_slider = &slider;
    window.mute_toggle_action = &mute;
    window.volume_button = &volume_button;
    window.aa_status_button = &aa_button;
    window.theme_settings = &registry;
    QObject::connect(&slider, &QSlider::valueChanged, [&window](int value) { window.SetVolume(value); });
    QStringList changes;
    QObject::connect(&registry, &DesktopTheme::SettingRegistry::Changed,
                     [&changes](const QString& id) { changes.push_back(id); });
    const auto saved_volume = Settings::values.volume.GetValue();
    const auto saved_aa = Settings::values.anti_aliasing.GetValue();
    Settings::values.audio_muted = false;
    Settings::values.volume.SetValue(100);

    window.SetVolume(50);
    CHECK(changes == QStringList{QStringLiteral("audio.volume")} && Settings::values.volume.GetValue() == 50 &&
          slider.value() == 50 && !Settings::values.audio_muted.GetValue());
    // A sync with another value (the background auto-mute, a dialog) keeps the mute (8.20-B2).
    Settings::values.audio_muted = true;
    Settings::values.volume.SetValue(80);
    changes.clear();
    window.UpdateVolumeUI();
    CHECK(Settings::values.audio_muted.GetValue() && slider.value() == 80 && changes.size() == 1 &&
          volume_button.text() == QStringLiteral("VOLUME: MUTE") && mute.isChecked());
    // The player's move on the slider writes and unmutes, once.
    changes.clear();
    slider.triggerAction(QAbstractSlider::SliderSingleStepAdd);
    CHECK(!Settings::values.audio_muted.GetValue() && Settings::values.volume.GetValue() == 81 &&
          changes.size() == 1);
    window.SetVolume(260);
    CHECK(Settings::values.volume.GetValue() == 200 && slider.value() == 200);

    changes.clear();
    window.SetAntiAliasing(Settings::AntiAliasing::Smaa);
    CHECK(changes == QStringList{QStringLiteral("video.antialiasing")} &&
          Settings::values.anti_aliasing.GetValue() == Settings::AntiAliasing::Smaa &&
          aa_button.text() == QStringLiteral("SMAA") && aa_button.isChecked());
    window.SetAntiAliasing(Settings::AntiAliasing::None);
    CHECK(aa_button.text() == QStringLiteral("NO AA") && changes.size() == 2);

    Settings::values.volume.SetValue(saved_volume);
    Settings::values.anti_aliasing.SetValue(saved_aa);
    Settings::values.audio_muted = false;
}

// 8.22 item 1: the VSync names and the offered modes left Configure -> Graphics for qt_common/util/vk;
// the texts are the dialog's, in its translation context, and the list follows its rule.
void ExerciseVSyncOffer() {
    using Backend = Settings::RendererBackend;
    using VkDeviceInfo::TranslateVSyncMode;
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_IMMEDIATE_KHR, Backend::Vulkan) == QStringLiteral("Immediate (VSync Off)"));
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_MAILBOX_KHR, Backend::Vulkan) == QStringLiteral("Mailbox (Recommended)"));
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_FIFO_KHR, Backend::Vulkan) == QStringLiteral("FIFO (VSync On)"));
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_FIFO_RELAXED_KHR, Backend::Vulkan) == QStringLiteral("FIFO Relaxed"));
    for (const auto backend : {Backend::OpenGL_GLSL, Backend::OpenGL_GLASM, Backend::OpenGL_SPIRV}) {
        CHECK(TranslateVSyncMode(VK_PRESENT_MODE_IMMEDIATE_KHR, backend) == QStringLiteral("Off"));
        CHECK(TranslateVSyncMode(VK_PRESENT_MODE_FIFO_KHR, backend) == QStringLiteral("On"));
    }
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_SHARED_DEMAND_REFRESH_KHR, Backend::Vulkan).isEmpty());
    // The dialog's existing translations still apply: same context, same source texts.
    struct DialogTranslator : QTranslator {
        QString translate(const char* context, const char* source, const char*, int) const override {
            if (std::string_view(context) != "ConfigureGraphics") {
                return {};
            }
            return QStringLiteral("<%1>").arg(QString::fromUtf8(source));
        }
        bool isEmpty() const override {
            return false;
        }
    } translator;
    QCoreApplication::installTranslator(&translator);
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_IMMEDIATE_KHR, Backend::Vulkan) == QStringLiteral("Immediate (<VSync Off>)"));
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_FIFO_KHR, Backend::OpenGL_GLSL) == QStringLiteral("<On>"));
    CHECK(TranslateVSyncMode(VK_PRESENT_MODE_MAILBOX_KHR, Backend::Vulkan) == QStringLiteral("Mailbox (<Recommended>)"));
    QCoreApplication::removeTranslator(&translator);

    const auto modes = [](const VkDeviceInfo::VSyncOffer& offer) {
        std::vector<VkPresentModeKHR> list;
        for (const auto& [mode, text] : offer.modes) {
            CHECK(!text.isEmpty());
            list.push_back(mode);
        }
        return list;
    };
    std::vector<VkDeviceInfo::Record> records;
    records.emplace_back("GPU A", std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR,
                                                                 VK_PRESENT_MODE_SHARED_DEMAND_REFRESH_KHR},
                         false);
    records.emplace_back("GPU B", std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_IMMEDIATE_KHR,
                                                                 VK_PRESENT_MODE_FIFO_RELAXED_KHR},
                         false);
    // Vulkan: the chosen device's own modes in its order, an unnamed one left out.
    auto offer = VkDeviceInfo::OfferVSyncModes(Backend::Vulkan, 0, records);
    CHECK((offer.reason.isEmpty() &&
           modes(offer) == std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR}));
    offer = VkDeviceInfo::OfferVSyncModes(Backend::Vulkan, 1, records);
    CHECK((modes(offer) == std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_RELAXED_KHR}));
    // No device (the dialog's empty device list) and the other backends: the default pair.
    offer = VkDeviceInfo::OfferVSyncModes(Backend::Vulkan, std::nullopt, records);
    CHECK(offer.reason.isEmpty() && modes(offer) == default_present_modes);
    offer = VkDeviceInfo::OfferVSyncModes(Backend::OpenGL_GLSL, 1, records);
    CHECK(offer.reason.isEmpty() && modes(offer) == default_present_modes && offer.modes[0].second == QStringLiteral("Off"));
    // A device outside the records and the Null renderer offer nothing, with the reason.
    offer = VkDeviceInfo::OfferVSyncModes(Backend::Vulkan, 2, records);
    CHECK(offer.modes.empty() && offer.reason.contains(QStringLiteral("(2)")));
    offer = VkDeviceInfo::OfferVSyncModes(Backend::Vulkan, 0, {});
    CHECK(offer.modes.empty() && !offer.reason.isEmpty());
    offer = VkDeviceInfo::OfferVSyncModes(Backend::Null, 0, records);
    CHECK(offer.modes.empty() && offer.reason == QStringLiteral("Not available with the Null renderer"));
}

// 8.22 items 1, 2, 4 and 5 in the window's own code (InitializeThemeSettings, UpdateVSyncOptions and
// SetVSyncMode from main_window.cpp): the theme's list is the dialog's, held as VSyncMode values; the
// write is the setting's; a new list or an unavailable renderer never writes.
void ExerciseNativeVSync() {
    const auto saved_backend = Settings::values.renderer_backend.GetValue();
    const auto saved_device = Settings::values.vulkan_device.GetValue();
    const auto saved_vsync = Settings::values.vsync_mode.GetValue();
    Settings::values.renderer_backend.SetValue(Settings::RendererBackend::Vulkan);
    Settings::values.vulkan_device.SetValue(1);
    Settings::values.vsync_mode.SetValue(Settings::VSyncMode::Mailbox);
    NativeSettings window;
    window.InitializeThemeSettings();
    auto& registry = *window.theme_settings;
    const auto* entry = registry.Find("video.vsync");
    // Before the devices are read the setting is off, with the reason.
    CHECK(entry && !entry->available && entry->options.empty() && entry->label == QStringLiteral("VSync"));
    QStringList changes;
    QObject::connect(&registry, &DesktopTheme::SettingRegistry::Changed,
                     [&changes](const QString& id) { changes.push_back(id); });
    window.vk_device_records.emplace_back("GPU A", std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_FIFO_KHR}, false);
    window.vk_device_records.emplace_back(
        "GPU B", std::vector<VkPresentModeKHR>{VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR,
                                               VK_PRESENT_MODE_FIFO_KHR},
        false);
    window.UpdateVSyncOptions();
    const auto values = [entry] {
        std::vector<int> list;
        for (const auto& option : entry->options) {
            list.push_back(option.value);
        }
        return list;
    };
    const std::vector<int> all_three{static_cast<int>(Settings::VSyncMode::Immediate),
                                     static_cast<int>(Settings::VSyncMode::Mailbox),
                                     static_cast<int>(Settings::VSyncMode::Fifo)};
    CHECK(entry->available && entry->reason.isEmpty() && values() == all_three &&
          entry->options[1].text == QStringLiteral("Mailbox (Recommended)") &&
          entry->read() == static_cast<int>(Settings::VSyncMode::Mailbox) && !entry->per_game());
    // Device A lacks Mailbox: the value stays, named for the "(not supported here)" item.
    Settings::values.vulkan_device.SetValue(0);
    window.UpdateVSyncOptions();
    const std::vector<int> fifo_only{static_cast<int>(Settings::VSyncMode::Fifo)};
    CHECK(values() == fifo_only &&
          Settings::values.vsync_mode.GetValue() == Settings::VSyncMode::Mailbox &&
          DesktopTheme::SettingRegistry::OutsideText(*entry, entry->read()) ==
              QStringLiteral("Mailbox (Recommended) (not supported here)") &&
          entry->value_text(9).isEmpty());
    // The Null renderer and a device the enumeration did not return: off, nothing written.
    Settings::values.renderer_backend.SetValue(Settings::RendererBackend::Null);
    window.UpdateVSyncOptions();
    CHECK(!entry->available && entry->reason == QStringLiteral("Not available with the Null renderer"));
    Settings::values.renderer_backend.SetValue(Settings::RendererBackend::Vulkan);
    Settings::values.vulkan_device.SetValue(5);
    window.UpdateVSyncOptions();
    CHECK(!entry->available && entry->reason.contains(QStringLiteral("(5)")) &&
          Settings::values.vsync_mode.GetValue() == Settings::VSyncMode::Mailbox);
    // The write path: the setting itself, announced once.
    Settings::values.vulkan_device.SetValue(1);
    window.UpdateVSyncOptions();
    changes.clear();
    registry.Write("video.vsync", static_cast<int>(Settings::VSyncMode::Immediate));
    CHECK(Settings::values.vsync_mode.GetValue() == Settings::VSyncMode::Immediate &&
          changes == QStringList{QStringLiteral("video.vsync")});

    Settings::values.renderer_backend.SetValue(saved_backend);
    Settings::values.vulkan_device.SetValue(saved_device);
    Settings::values.vsync_mode.SetValue(saved_vsync);
}

void ExerciseThemeReviewFixes() {
    // 1. StyleApplier::MakeStyleSheet emits interactive states, focus color, scrollbars, and notice styles.
    {
        DesktopTheme::Style s;
        s.colors = {{"surface", "#181a24"}, {"text", "#e8eaf0"}, {"accent", "#314fef"}, {"focus", "#ffaa22"}};
        s.radius = 6;
        const auto resolved = DesktopTheme::ResolveStyle(s, DesktopTheme::StyleBase{});
        const QString sheet = DesktopTheme::StyleApplier::MakeStyleSheet(resolved, std::nullopt);
        CHECK(sheet.contains(QStringLiteral("rgba(255, 170, 34, 255)")));
        CHECK(sheet.contains(QStringLiteral(":hover")));
        CHECK(sheet.contains(QStringLiteral(":disabled")));
        CHECK(sheet.contains(QStringLiteral("QScrollBar")));
        CHECK(sheet.contains(QStringLiteral("themeNotice=\"warning\"")));
    }

    // 2. CardDecorCache caches hover state separately from normal state and produces distinct pixels.
    {
        CardDecorCache cache;
        CardStyle style;
        style.surface = QColor(0x20, 0x24, 0x30);
        style.border = QColor(0x50, 0x58, 0x70);
        style.accent = QColor(0x31, 0x4f, 0xef);
        style.radius = 6;
        const QPixmap normal = cache.Get(QSize(120, 80), 1.0, false, style, false, false);
        CHECK(cache.Renders() == 1);
        const QPixmap hovered = cache.Get(QSize(120, 80), 1.0, false, style, false, true);
        CHECK(cache.Renders() == 2);
        CHECK(normal.toImage() != hovered.toImage());
        const QPixmap hovered_cached = cache.Get(QSize(120, 80), 1.0, false, style, false, true);
        CHECK(cache.Renders() == 2);
        CHECK(hovered.toImage() == hovered_cached.toImage());
    }

    // 3. ShowFilterMenu shows friendly option/choice names, selects by choice.id, and emits Committed.
    {
        ThemeFixture f;
        auto pkg = ParseOrDie(Json::parse(R"json({
          "formatVersion": 1, "id": "friendly", "name": "Friendly",
          "ui": {"layout": {"type": "libraryHost"}},
          "library": {
            "layout": {"type": "collection", "id": "games", "view": "grid"},
            "options": {
              "palette": {
                "name": "Color Palette",
                "default": "calm",
                "choices": {
                  "calm": {"name": "Calm & Soft"},
                  "vibrant": {"name": "Vibrant & Bold"}
                }
              }
            }
          }
        })json"));
        f.host->SetPackages({ParseOrDie(Json::parse(ShippedClassic())), pkg});
        CHECK(f.Apply("friendly"));
        int commits = 0;
        DesktopTheme::ThemeChoice last_commit;
        QObject::connect(f.host.get(), &DesktopTheme::ThemeHost::Committed, f.host.get(),
                         [&](const DesktopTheme::ThemeChoice& c) {
                             ++commits;
                             last_commit = c;
                         });
        f.host->ShowFilterMenu();
        auto* menu = f.host->HostWidget()->findChild<QMenu*>(QStringLiteral("filterMenu"));
        auto* sub = menu ? menu->findChild<QMenu*>(QStringLiteral("option:palette")) : nullptr;
        CHECK(menu != nullptr && sub != nullptr);
        CHECK(sub->title() == QStringLiteral("Color Palette"));
        QAction* vibrant = nullptr;
        for (QAction* act : sub->actions()) {
            if (act->text() == QStringLiteral("Vibrant & Bold")) {
                vibrant = act;
                break;
            }
        }
        CHECK(vibrant != nullptr);
        vibrant->trigger();
        CHECK(commits == 1);
        CHECK(last_commit.library_options.at("palette") == "vibrant");
        CHECK(f.host->Current().library_options.at("palette") == "vibrant");
        menu->close();
    }

    // 4. AppearancePicker exposes appearanceReload button and sets themeNotice on recovery banner.
    {
        ThemeFixture f;
        const DesktopTheme::Manifest classic = ParseOrDie(Json::parse(ShippedClassic()));
        f.host->SetPackages({classic});
        CHECK(f.Apply("classic"));
        int reloads = 0;
        DesktopTheme::AppearancePicker picker({
            .packages = {f.host->Packages(), {}},
            .current = f.host->Current(),
            .apply = [](const DesktopTheme::ThemeChoice&) -> std::optional<QString> { return std::nullopt; },
            .reload =
                [&]() {
                    ++reloads;
                    return DesktopTheme::AppearancePicker::Packages{f.host->Packages(), {}};
                },
            .recovery_note = QStringLiteral("Recovered to Classic"),
        });
        auto* reload_btn = picker.findChild<QPushButton*>(QStringLiteral("appearanceReload"));
        CHECK(reload_btn != nullptr);
        reload_btn->click();
        CHECK(reloads == 1);
        auto* recovery_lbl = picker.findChild<QLabel*>(QStringLiteral("appearanceRecovery"));
        CHECK(recovery_lbl != nullptr &&
              recovery_lbl->property("themeNotice").toString() == QStringLiteral("warning"));
    }

    // 5. AppearancePicker unifiedTheme applies all package layers and syncs shared options across layers.
    {
        ThemeFixture f;
        auto synced_pkg = ParseOrDie(Json::parse(R"json({
          "formatVersion": 1, "id": "synced", "name": "Synced",
          "ui": {
            "layout": {"type": "libraryHost"},
            "options": {"tone": {"name": "Tone", "default": "dark", "choices": {"dark": {"name": "Dark"}, "light": {"name": "Light"}}}}
          },
          "library": {
            "layout": {"type": "collection", "id": "games", "view": "grid"},
            "options": {"tone": {"name": "Tone", "default": "dark", "choices": {"dark": {"name": "Dark"}, "light": {"name": "Light"}}}}
          }
        })json"));
        const DesktopTheme::Manifest classic = ParseOrDie(Json::parse(ShippedClassic()));
        f.host->SetPackages({classic, synced_pkg});
        CHECK(f.Apply("classic"));
        DesktopTheme::ThemeChoice last_applied = f.host->Current();
        DesktopTheme::AppearancePicker picker({
            .packages = {f.host->Packages(), {}},
            .current = f.host->Current(),
            .apply =
                [&](const DesktopTheme::ThemeChoice& c) -> std::optional<QString> {
                    last_applied = c;
                    return std::nullopt;
                },
        });
        auto* unified = picker.findChild<QComboBox*>(QStringLiteral("unifiedTheme"));
        auto* customize = picker.findChild<QCheckBox*>(QStringLiteral("customizeLayers"));
        CHECK(unified != nullptr && customize != nullptr && !customize->isChecked());
        const int synced_idx = unified->findData(QStringLiteral("synced"));
        CHECK(synced_idx >= 0);
        unified->setCurrentIndex(synced_idx);
        CHECK(last_applied.ui_id == "synced" && last_applied.library_id == "synced");
        auto* ui_tone = picker.findChild<QComboBox*>(QStringLiteral("interfaceOption:tone"));
        CHECK(ui_tone != nullptr);
        ui_tone->setCurrentIndex(ui_tone->findData(QStringLiteral("light")));
        CHECK(last_applied.ui_options.at("tone") == "light" &&
              last_applied.library_options.at("tone") == "light");
    }

    // 6. ActionsLookSheet reserves room for InstantPopup menu indicators, EmuAmp status bar stays
    // compact (Classic height, bounded shaderState chip), and fullscreen hides composition cleanly.
    {
        DesktopTheme::Look look;
        look.padding = 0;
        const DesktopTheme::LeafContext empty_ctx;
        const QString sheet = DesktopTheme::ActionsLookSheet(look, empty_ctx);
        CHECK(sheet.contains(QStringLiteral("QToolButton[popupMode=\"2\"] { padding-right: 16px; }")));
        CHECK(sheet.contains(QStringLiteral("QToolButton::menu-indicator")));

        const auto decode = +[](const std::filesystem::path& path, std::string& error) {
            return !DesktopTheme::ReadPackageImage(path, error).isNull();
        };
        auto loaded = DesktopTheme::LoadPackage(std::filesystem::path("dist/themes/emuamp"), decode);
        CHECK(std::holds_alternative<DesktopTheme::PackageEntry>(loaded));
        if (std::holds_alternative<DesktopTheme::PackageEntry>(loaded)) {
            auto entry = std::get<DesktopTheme::PackageEntry>(std::move(loaded));
            ThemeFixture f;
            auto packages = f.host->Packages();
            packages.push_back(entry.manifest);
            f.host->SetPackages(std::move(packages), {{"emuamp", entry.resources}});
            CHECK(f.Apply("emuamp"));
            f.base.window.resize(1280, 720);
            f.base.window.show();
            QApplication::processEvents();

            auto* status = f.host->HostWidget()->findChild<DesktopTheme::PanelWidget*>(QStringLiteral("status"));
            CHECK(status != nullptr);
            if (status != nullptr) {
                CHECK(status->height() > 0 && status->height() <= 30);
                QToolButton* quick_btn = nullptr;
                for (auto* btn : status->findChildren<QToolButton*>()) {
                    if (btn->property("themeSettingsMenu").toString() == QStringLiteral("quick")) {
                        quick_btn = btn;
                    }
                }
                CHECK(quick_btn != nullptr);
                if (quick_btn != nullptr) {
                    CHECK(quick_btn->popupMode() == QToolButton::InstantPopup);
                    CHECK(quick_btn->sizePolicy().horizontalPolicy() == QSizePolicy::Expanding);
                    CHECK(quick_btn->width() >= quick_btn->sizeHint().width());
                }
                DesktopTheme::StatusLeaf* shader_leaf = nullptr;
                for (auto* leaf : status->findChildren<DesktopTheme::StatusLeaf*>()) {
                    if (leaf->Field() == DesktopTheme::StatusField::ShaderState) {
                        shader_leaf = leaf;
                    }
                }
                CHECK(shader_leaf != nullptr && shader_leaf->width() > 0 && shader_leaf->width() <= 170);
            }

            f.before.hide();
            f.after.hide();
            f.base.hbox->setContentsMargins(0, 0, 0, 0);
            QWidget game;
            DesktopTheme::GameSurfaceHost surface(game, *f.base.hbox);
            const auto windowed_plan = DesktopTheme::PlanGameSurface({true, true, false, true});
            surface.Apply(windowed_plan, f.host->GameSlot(), f.host->HostWidget());
            game.show();
            QApplication::processEvents();
            const auto fullscreen_plan = DesktopTheme::PlanGameSurface({true, true, true, true});
            surface.Apply(fullscreen_plan, f.host->GameSlot(), f.host->HostWidget());
            f.base.hbox->activate();
            QApplication::processEvents();
            CHECK(f.host->HostWidget()->isHidden());
            CHECK(game.geometry().x() == 0 && game.width() == f.base.window.width());

            // EmuAmp idle metadata preview in the monitor panel + Vibecoded Magenta palette sync.
            auto* idle_meta = f.host->HostWidget()->findChild<QWidget*>(QStringLiteral("idle-meta"));
            auto* meta_title = f.host->HostWidget()->findChild<DesktopTheme::TextLeaf*>(QStringLiteral("meta-title"));
            CHECK(idle_meta != nullptr && meta_title != nullptr);
            if (idle_meta != nullptr && meta_title != nullptr) {
                f.host->SetGameRunning(false);
                QApplication::processEvents();
                CHECK(!idle_meta->isHidden());
                auto* lbl = meta_title->findChild<QLabel*>();
                CHECK(lbl != nullptr && !lbl->text().isEmpty());
                f.host->SetGameRunning(true);
                QApplication::processEvents();
                CHECK(idle_meta->isHidden());
                f.host->SetGameRunning(false);
            }
            auto vibecoded_pick = DesktopTheme::PickPackage(f.host->Current(), "emuamp", f.host->Packages());
            DesktopTheme::SyncSharedOption(vibecoded_pick.choice, "emuamp", "palette", "vibecoded",
                                           f.host->Packages());
            CHECK(vibecoded_pick.choice.ui_options.at("palette") == "vibecoded" &&
                  vibecoded_pick.choice.library_options.at("palette") == "vibecoded" &&
                  vibecoded_pick.choice.overlay_options.at("palette") == "vibecoded");
            CHECK(!f.host->Apply(vibecoded_pick.choice, f.base.window.size(), f.base.window.size())
                       .has_value());
        }
    }
}

void ExerciseTheme() {
    ExerciseCommandRegistry();
    ExerciseBuildHost();
    ExerciseBuildLibrary();
    ExerciseThemeSwap();
    ExerciseThemeFailure();
    ExerciseThemeVisibility();
    ExerciseThemeImages();
    ExerciseThemeStyle();
    ExerciseThemeWidgetStyle();
    ExerciseThemeGlass();
    ExerciseThemeStatusChips();
    ExerciseThemeBreakpoints();
    ExerciseThemeUnicodePaths();
    ExerciseThemeRebase();
    ExerciseControllerRouter();
    ExerciseThemePreview();
    ExerciseScaleFactor();
    ExerciseThemeTranslation();
    ExerciseReturnToFrontendFilter();
    ExerciseSearchKeyboard();
    ExerciseVariantMenuFailure();
    ExerciseReloadActiveVariant();
    ExerciseVisibleLegacyIcons();
    ExerciseMediaProviderAndRecovery();
    ExerciseMetadataSourceArt();
    ExerciseThemeLeaves();
    ExerciseNarrowLayout();
    ExerciseTextFormat();
    ExerciseLeafPackageArt();
    ExerciseTreeOrdinal();
    ExerciseRouterLabelLanguage();
    ExerciseThemedViews();
    ExerciseDepthCarousel();
    ExerciseCardGlowRoom();
    ExerciseCardArtCorners();
    ExerciseCardSize();
    ExercisePrimaryContrast();
    ExerciseHintsAndDecoration();
    ExerciseOptionMenu();
    ExerciseShippedPackages();
    ExerciseClassicColors();
    ExerciseColorsOnDarkSystem();
    ExerciseLegacyThemeMigration();
    ExerciseAppearancePicker();
    ExerciseAppearanceDialog();
    ExercisePanels();
    ExerciseStatusHost();
    ExerciseSkinLooks();
    ExerciseLauncherPieces();
    ExerciseStatusBarGate();
    ExerciseJoinedLayersPicker();
    ExerciseThemeSettings();
    ExerciseSettingOptions();
    ExerciseNativeSettingSync();
    ExerciseVSyncOffer();
    ExerciseNativeVSync();
    ExerciseThemeReviewFixes();
    CaptureThemePreview();
}
