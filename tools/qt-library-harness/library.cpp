// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <vector>
#include <fmt/format.h>
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QStandardItemModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QThreadPool>
#include <QTimer>

#include "core/hle/service/am/applet_manager.h"
#include "frontend_common/metadata_scraper/metadata_writer.h"
#include "core/hle/service/filesystem/filesystem.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/library_metadata.h"
#include "qt_common/game_list/worker.h"
#include "yuzu/game/common.h"
#include "yuzu/game/game_grid.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/game_tree.h"
#include "yuzu/theme/media_provider.h"
#include "yuzu/main_window.h"
#include "yuzu/util/controller_navigation.h"

// The fixture replaces game scanning, controller input and the emulator. The Qt widgets, models,
// menu actions, and the code of the main window's boot connection and slot are production code.
struct Core::System::Impl {};
class Core::HID::HIDCore {};
Core::System::System() = default;
Core::System::~System() = default;
bool Core::System::IsPoweredOn() const { return false; }
Core::HID::HIDCore& Core::System::HIDCore() {
    static HID::HIDCore hid;
    return hid;
}
Service::FileSystem::FileSystemController& Core::System::GetFileSystemController() {
    std::abort();
}
void Service::FileSystem::FileSystemController::CreateFactories(FileSys::VfsFilesystem&, bool) {
    std::abort();
}
std::unique_ptr<Core::System> QtCommon::system;
std::shared_ptr<FileSys::RealVfsFilesystem> QtCommon::vfs;
[[noreturn]] void AssertFatalImpl() { std::abort(); }
Settings::Values Settings::values;
UISettings::Values UISettings::values;
std::vector<std::string> logged_warnings;
std::vector<std::string> logged_infos;
std::vector<std::string> logged_errors;
void Common::Log::FmtLogMessageImpl(Class, Level level, const char*, unsigned int, const char*,
                                    fmt::string_view format, const fmt::format_args& args) {
    if (level == Level::Warning) {
        logged_warnings.push_back(fmt::vformat(format, args));
    }
    if (level == Level::Info) {
        logged_infos.push_back(fmt::vformat(format, args));
    }
    if (level == Level::Error) {
        logged_errors.push_back(fmt::vformat(format, args));
    }
}
PlayTime::PlayTimeManager::PlayTimeManager() = default;
PlayTime::PlayTimeManager::~PlayTimeManager() = default;
std::string PlayTime::PlayTimeManager::GetReadablePlayTime(u64) {
    return "0m";
}
u64 PlayTime::PlayTimeManager::GetPlayTime(u64) const {
    return 0;
}
bool Common::SplitPath(const std::string& path, std::string* dir, std::string* fname,
                       std::string* ext) {
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.find_last_of('.');
    const auto name_start = slash == std::string::npos ? 0 : slash + 1;
    if (dir) {
        *dir = slash == std::string::npos ? "" : path.substr(0, name_start);
    }
    const auto name_end = (dot != std::string::npos && dot > name_start) ? dot : path.size();
    if (fname) {
        *fname = path.substr(name_start, name_end - name_start);
    }
    if (ext) {
        *ext = name_end < path.size() ? path.substr(name_end) : "";
    }
    return true;
}
void QtCommon::Game::ResetMetadata(bool) { std::abort(); }
void MainWindow::filterBarSetChecked(bool) { std::abort(); }
ControllerNavigation::ControllerNavigation(Core::HID::HIDCore&, QWidget* parent)
    : QObject(parent) {}
ControllerNavigation::~ControllerNavigation() = default;
void ControllerNavigation::UnloadController() {}
GameListWorker::GameListWorker(std::shared_ptr<FileSys::VfsFilesystem> fs,
                               FileSys::ManualContentProvider* content,
                               QVector<UISettings::GameDir>& dirs,
                               const PlayTime::PlayTimeManager& time, Core::System& core)
    : vfs(std::move(fs)), provider(content), game_dirs(dirs), play_time_manager(time), system(core) {
    setAutoDelete(false);
}
GameListWorker::~GameListWorker() = default;
void GameListWorker::run() {}
void GameListWorker::ProcessEvents(GameListModel*) { std::abort(); }

static int checks = 0;

void ExerciseProperties();
void ExerciseScrollPages();
void ExerciseScrollPageFit();
void ExerciseTheme();
void ExerciseValidateThemeCli();
void ExerciseOverlay();
void ExerciseGameSurface();
void ExerciseStatus();

void Check(bool passed, const char* expression, const char* file, int line) {
    ++checks;
    if (!passed) {
        std::fprintf(stderr, "%s:%d: %s\n", file, line, expression);
        std::exit(1);
    }
}
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

class BootReceiver : public QObject {
public:
    explicit BootReceiver(GameList* list);
    void BootGameFromList(const QString& filename, u64 program_id, StartGameType mode);
    static Service::AM::FrontendAppletParameters ApplicationAppletParameters();

    struct Call {
        QString path;
        u64 id;
        StartGameType mode;
    };
    std::vector<Call> calls;
    bool emulation_running = false;

private:
    void BootGame(const QString& filename, Service::AM::FrontendAppletParameters params,
                  StartGameType mode) {
        calls.push_back({filename, params.program_id, mode});
    }
    GameList* game_list;
};

#include "boot_slot.inc"

class LibraryVisibility : public QObject {
public:
    LibraryVisibility(GameList* list, GameListPlaceholder* placeholder);
    void OnGameListShowList(bool show);

private:
    QAction single_window_mode;
    struct {
        QAction* action_Single_Window_Mode;
    } options{&single_window_mode};
    decltype(options)* ui = &options;
    const bool emulation_running = false;
    // Production code hides the library surface; without a theme host that is the list itself.
    QWidget* LibrarySurface() const { return game_list; }
    GameList* game_list;
    GameListPlaceholder* game_list_placeholder;
};

#include "visibility.inc"

constexpr u64 first_program = 0x0100000000000000;
constexpr u64 second_program = 0x0100000000001000;

QList<QStandardItem*> Game(const QString& title, const QString& path, u64 program_id) {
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

u64 Program(const QModelIndex& index) {
    return index.data(GameListItemPath::ProgramIdRole).toULongLong();
}

QModelIndex Find(const QAbstractItemModel* model, u64 id, const QModelIndex& parent = {}) {
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const auto item = model->index(row, 0, parent);
        if (Program(item) == id) {
            return item;
        }
    }
    return {};
}

void Switch(GameList& list, Settings::GameListMode mode) {
    UISettings::values.game_list_mode.SetValue(mode);
    list.ResetViewMode();
    QApplication::processEvents();
}

void CheckBoot(const BootReceiver& boot, size_t count, const QString& path, u64 program_id,
               StartGameType mode) {
    CHECK(boot.calls.size() == count);
    CHECK(boot.calls.back().path == path);
    CHECK(boot.calls.back().id == program_id);
    CHECK(boot.calls.back().mode == mode);
}

void SelectContextAction(GameGrid& grid, const QPoint& position, const QString& label) {
    QTimer::singleShot(0, &grid, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        CHECK(menu);
        CHECK(Program(grid.currentIndex()) == first_program);
        for (auto* action : menu->actions()) {
            if (action->text() == label) {
                action->trigger();
                menu->close();
                return;
            }
        }
        CHECK(false);
    });
    emit grid.customContextMenuRequested(position);
}

void ExerciseLibrary() {
    QTemporaryFile package;
    CHECK(package.open());
    const auto path = package.fileName();
    Core::System system;
    PlayTime::PlayTimeManager time;
    UISettings::values.game_list_mode.SetValue(Settings::GameListMode::TreeView);
    UISettings::values.game_dirs = {{.path = "/games", .expanded = true}};
    UISettings::values.favorited_ids = {first_program};

    GameList list({}, nullptr, time, system);
    BootReceiver boot(&list);
    list.resize(1000, 440);
    list.show();
    auto* source = qobject_cast<GameListModel*>(list.GetModel());
    auto* tree = list.findChild<GameTree*>();
    auto* grid = list.findChild<GameGrid*>();
    auto* filter = list.findChild<QLineEdit*>();
    auto* projection = static_cast<GameListProjection*>(grid->model());
    QAbstractItemModelTester tester(projection, QAbstractItemModelTester::FailureReportingMode::Fatal);
    int scans = 0;
    QObject::connect(source, &GameListModel::PopulatingStarted, &list, [&] { ++scans; });
    const auto start_scan = [&] {
        list.PopulateAsync(UISettings::values.game_dirs);
        QThreadPool::globalInstance()->waitForDone();
    };
    const auto add_games = [&] {
        auto* folder = new GameListDir(UISettings::values.game_dirs[0]);
        source->AddDirEntry(folder);
        source->AddEntry(Game(QStringLiteral("Sample Alpha"), path, first_program), folder);
        source->AddEntry(Game(QStringLiteral("Sample Beta"), path, second_program), folder);
        source->AddEntry(Game(QStringLiteral("Unrelated"), path + QStringLiteral(".missing"), 0), folder);
        source->DonePopulating({});
        QApplication::processEvents();
        return folder;
    };

    start_scan();
    Switch(list, Settings::GameListMode::GridView);
    CHECK(!grid->isEnabled() && projection->rowCount() == 0);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(!tree->isEnabled() && scans == 1);
    auto* folder = add_games();
    CHECK(!list.IsEmpty() && projection->rowCount() == 3);
    const auto favorite = source->index(0, 0);
    tree->setCurrentIndex(Find(source, first_program, favorite));
    Switch(list, Settings::GameListMode::GridView);
    CHECK(Program(grid->currentIndex()) == first_program && projection->rowCount() == 3);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(tree->currentIndex().parent() == favorite);

    filter->setText(QStringLiteral("sample"));
    tree->setCurrentIndex(Find(source, first_program, folder->index()));
    Switch(list, Settings::GameListMode::GridView);
    CHECK(filter->text() == QLatin1String("sample") && projection->rowCount() == 2 && scans == 1);
    const auto first = [&] { return Find(projection, first_program); };
    const auto second = [&] { return Find(projection, second_program); };
    const auto second_pos = [&] { return grid->visualRect(second()).center(); };
    CHECK(projection->mapToSource(second().siblingAtColumn(3)).column() == 3);
    CHECK(grid->indexAt(second_pos()) == second());
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, second_pos());
    QTest::mouseDClick(grid->viewport(), Qt::LeftButton, {}, second_pos());
    CheckBoot(boot, 1, path, second_program, StartGameType::Normal);
    CHECK(Program(grid->currentIndex()) == second_program && filter->text() == QLatin1String("sample"));

    grid->setCurrentIndex(first());
    SelectContextAction(*grid, second_pos(), QStringLiteral("Start Game"));
    CheckBoot(boot, 2, path, second_program, StartGameType::Normal);
    grid->setCurrentIndex(first());
    SelectContextAction(*grid, second_pos(), QStringLiteral("Start Game without Custom Configuration"));
    CheckBoot(boot, 3, path, second_program, StartGameType::Global);

    QString properties_path;
    u64 properties_id = 0;
    QObject::connect(&list, &GameList::OpenPerGameGeneralRequested, &list,
                     [&](const std::string& path, u64 program_id) {
                         properties_path = QString::fromStdString(path);
                         properties_id = program_id;
                     });
    grid->setCurrentIndex(first());
    SelectContextAction(*grid, second_pos(), QStringLiteral("Configure Game"));
    CHECK(properties_path == path && properties_id == second_program);

    filter->setText(QStringLiteral("beta"));
    boot.emulation_running = true;
    QTest::keyClick(filter, Qt::Key_Return);
    CheckBoot(boot, 4, path, second_program, StartGameType::Normal);
    CHECK(filter->text().isEmpty());
    boot.emulation_running = false;
    list.RestoreAfterLaunch();
    CHECK(filter->text() == QLatin1String("beta") && Program(grid->currentIndex()) == second_program);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(filter->text() == QLatin1String("beta") && Program(tree->currentIndex()) == second_program && scans == 1);

    start_scan();
    Switch(list, Settings::GameListMode::GridView);
    Switch(list, Settings::GameListMode::TreeView);
    folder = add_games();
    CHECK(scans == 2 && filter->text() == QLatin1String("beta") && Program(tree->currentIndex()) == second_program);
    filter->setText(QStringLiteral("sample"));
    Switch(list, Settings::GameListMode::GridView);
    folder->removeRow(Find(source, second_program, folder->index()).row());
    CHECK(projection->rowCount() == 1 && Program(grid->currentIndex()) == first_program);

    filter->setText(QStringLiteral("unrelated"));
    QTest::keyClick(filter, Qt::Key_Return);
    CHECK(boot.calls.size() == 4);

    source->AddEntry(Game(QStringLiteral("Zero"), path, 0), folder);
    filter->setText(QStringLiteral("zero"));
    QTest::keyClick(filter, Qt::Key_Return);
    CheckBoot(boot, 5, path, 0, StartGameType::Normal);

    const auto copy_path = path + QStringLiteral(".copy");
    source->AddEntry(Game(QStringLiteral("Sample Alpha"), copy_path, first_program), folder);
    filter->setText(QStringLiteral("alpha"));
    CHECK(projection->rowCount() == 2);
    const auto copy = projection->index(1, 0);
    CHECK(Program(copy) == first_program && copy.data(GameListItemPath::FullPathRole) == copy_path);
    grid->setCurrentIndex(copy);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(tree->currentIndex().data(GameListItemPath::FullPathRole) == copy_path);
    Switch(list, Settings::GameListMode::GridView);
    CHECK(grid->currentIndex().data(GameListItemPath::FullPathRole) == copy_path);

    // Design 6: the library during a game. Suspend and resume are idempotent; the carousel jumps,
    // the provider refuses, icons are not prefetched, and one log line reports the activity.
    Switch(list, Settings::GameListMode::CarouselView);
    auto* carousel = list.findChild<GameCarousel*>();
    carousel->SetDepth({.neighbor_scale = 0.8}); // the depth strip animates its moves
    carousel->setCurrentIndex(carousel->model()->index(0, 0));
    CHECK(QTest::qWaitFor([&] { return carousel->Position() == 0.0; }));
    const auto library_lines = [] {
        return std::ranges::count_if(logged_infos, [](const std::string& line) {
            return line.starts_with("Library during game:");
        });
    };
    list.SuspendForGame();
    const auto requests_at_suspend = list.Media()->RequestCount();
    list.SuspendForGame();
    CHECK(list.IsSuspendedForGame() && list.Media()->IsSuspended());
    carousel->setCurrentIndex(carousel->model()->index(1, 0));
    CHECK(carousel->Position() == 1.0); // no animation in flight
    list.resize(1000, 460); // a viewport resize schedules the icons
    carousel->viewport()->repaint();
    QApplication::processEvents();
    CHECK(list.Media()->RequestCount() == requests_at_suspend); // no prefetch
    CHECK(list.ActivityDuringGame().paints >= 1 && list.ActivityDuringGame().media_requests == 0);
    int republished = 0;
    const auto republish = QObject::connect(&list, &GameList::SelectedEntryChanged, &list,
                                            [&] { ++republished; });
    list.ResumeAfterGame();
    list.ResumeAfterGame();
    QObject::disconnect(republish);
    CHECK(republished == 1); // the leaves ask again for what was refused
    CHECK(!list.IsSuspendedForGame() && !list.Media()->IsSuspended() && library_lines() == 1);
    carousel->setCurrentIndex(carousel->model()->index(0, 0));
    CHECK(carousel->Position() != 0.0); // animating again
    carousel->SetDepth({});
    Switch(list, Settings::GameListMode::GridView);

    start_scan();
    source->DonePopulating({});
    CHECK(list.IsEmpty() && projection->rowCount() == 0 && scans == 3);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(list.IsEmpty() && scans == 3 && filter->text() == QLatin1String("alpha"));
}

void ExerciseEmptyFolder() {
    QTemporaryDir directory;
    CHECK(directory.isValid());
    Core::System system;
    PlayTime::PlayTimeManager time;
    UISettings::values.game_list_mode.SetValue(Settings::GameListMode::GridView);
    UISettings::values.game_dirs = {{.path = directory.path().toStdString(), .expanded = true}};
    UISettings::values.favorited_ids.clear();

    QWidget host;
    GameList list({}, nullptr, time, system);
    GameListPlaceholder placeholder;
    auto* layout = new QVBoxLayout(&host);
    layout->addWidget(&list);
    layout->addWidget(&placeholder);
    LibraryVisibility visibility(&list, &placeholder);
    host.show();

    auto* source = qobject_cast<GameListModel*>(list.GetModel());
    int scans = 0;
    QObject::connect(source, &GameListModel::PopulatingStarted, &list, [&] { ++scans; });
    list.PopulateAsync(UISettings::values.game_dirs);
    QThreadPool::globalInstance()->waitForDone();
    auto* folder = new GameListDir(UISettings::values.game_dirs[0]);
    source->AddDirEntry(folder);
    source->DonePopulating({});
    QApplication::processEvents();
    CHECK(placeholder.isVisible() && !list.isVisible());

    Switch(list, Settings::GameListMode::TreeView);
    auto* tree = list.findChild<GameTree*>();
    CHECK(tree->isVisible() && !placeholder.isVisible());
    const auto index = folder->index();
    CHECK(index.data(Qt::DisplayRole).toString() == directory.path());
    CHECK(tree->visualRect(index).isValid());
    CHECK(source->rowCount(index) == 0);
    Switch(list, Settings::GameListMode::CarouselView);
    CHECK(placeholder.isVisible() && !list.isVisible());

    int add_requests = 0;
    QObject::connect(&placeholder, &GameListPlaceholder::AddDirectory, &list, [&] { ++add_requests; });
    QTest::mouseDClick(&placeholder, Qt::LeftButton);
    CHECK(add_requests == 1);
    Switch(list, Settings::GameListMode::GridView);
    CHECK(placeholder.isVisible() && !list.isVisible() && scans == 1);

    source->AddEntry(Game(QStringLiteral("Alpha"), directory.filePath(QStringLiteral("alpha.nsp")), first_program), folder);
    CHECK(list.isVisible() && !placeholder.isVisible());
    list.findChild<QLineEdit*>()->setText(QStringLiteral("no matching title"));
    CHECK(list.isVisible() && !placeholder.isVisible());
    folder->removeRow(0);
    CHECK(placeholder.isVisible() && !list.isVisible() && scans == 1);
}

void ExercisePokopiaMetadata() {
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const QString exefs_dir = root.filePath(QStringLiteral("games/Extracted/updates/655360/exefs"));
    CHECK(QDir().mkpath(exefs_dir));
    const QString main_path = QDir(exefs_dir).filePath(QStringLiteral("main"));
    {
        QFile f(main_path);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("main");
    }

    constexpr u64 pokopia_id = 0x0400A3A01EE4C000ULL;
    const std::string main_utf8 = main_path.toStdString();
    const QString launch_path = QtCommon::GameList::FormatGameName(main_utf8);
    CHECK(launch_path == exefs_dir);

    const std::filesystem::path config_dir = root.filePath(QStringLiteral("config")).toStdString();
    const QString id_meta_dir =
        root.filePath(QStringLiteral("config/library-metadata/0400A3A01EE4C000"));
    CHECK(QDir().mkpath(id_meta_dir));

    // Baseline without overrides: loader title -> 16-hex ID -> folder name ("exefs")
    const auto empty_meta =
        QtCommon::GameList::FindLibraryMetadata(main_utf8, pokopia_id, config_dir);
    CHECK(empty_meta.title.isEmpty() && empty_meta.icon_path.isEmpty());
    CHECK(QtCommon::GameList::ResolveDisplayName(main_utf8, launch_path, empty_meta.title,
                                                   "Loader Title", pokopia_id) ==
          QStringLiteral("Loader Title"));
    CHECK(QtCommon::GameList::ResolveDisplayName(main_utf8, launch_path, empty_meta.title, " ",
                                                   pokopia_id) ==
          QStringLiteral("0400A3A01EE4C000"));
    CHECK(QtCommon::GameList::ResolveDisplayName(main_utf8, launch_path, empty_meta.title, "", 0) ==
          QStringLiteral("exefs"));

    // ID metadata + invalid icon fallback
    {
        QFile f(QDir(id_meta_dir).filePath(QStringLiteral("metadata.json")));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(R"({"title":"Pokopia By ID","icon":"bad.png"})");
    }
    {
        QFile f(QDir(id_meta_dir).filePath(QStringLiteral("bad.png")));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("not-a-png");
    }
    const auto by_id = QtCommon::GameList::FindLibraryMetadata(main_utf8, pokopia_id, config_dir);
    CHECK(by_id.title == QStringLiteral("Pokopia By ID") && by_id.icon_path.isEmpty());

    // Per-copy vibeden-game.json overrides title and supplies a valid PNG icon
    QImage valid_icon(16, 16, QImage::Format_ARGB32);
    valid_icon.fill(Qt::red);
    CHECK(valid_icon.save(QDir(exefs_dir).filePath(QStringLiteral("pokopia.png")), "PNG"));
    {
        QFile f(QDir(exefs_dir).filePath(QStringLiteral("vibeden-game.json")));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(R"({"title":"Pokémon Pokopia","icon":"pokopia.png"})");
    }
    const auto override_meta =
        QtCommon::GameList::FindLibraryMetadata(main_utf8, pokopia_id, config_dir);
    CHECK(override_meta.title == QStringLiteral("Pokémon Pokopia") &&
          override_meta.icon_path.endsWith(QStringLiteral("pokopia.png")));
    const QString custom_display = QtCommon::GameList::ResolveDisplayName(
        main_utf8, launch_path, override_meta.title, "Loader Title", pokopia_id);
    CHECK(custom_display == QStringLiteral("Pokémon Pokopia"));

    // Search by custom name or ID and compare boot path/ID before and after metadata override
    Core::System system;
    PlayTime::PlayTimeManager time;
    UISettings::values.game_list_mode.SetValue(Settings::GameListMode::GridView);
    UISettings::values.game_dirs = {{.path = root.path().toStdString(), .expanded = true}};
    UISettings::values.favorited_ids.clear();

    GameList list({}, nullptr, time, system);
    BootReceiver boot(&list);
    auto* source = qobject_cast<GameListModel*>(list.GetModel());
    auto* folder = new GameListDir(UISettings::values.game_dirs[0]);
    source->AddDirEntry(folder);

    const QString fallback_display =
        QtCommon::GameList::ResolveDisplayName(main_utf8, launch_path, QString(), "", pokopia_id);
    source->AddEntry(Game(fallback_display, launch_path, pokopia_id), folder);
    source->AddEntry(Game(QStringLiteral("exefs"), launch_path, 0), folder);
    source->DonePopulating({});

    auto* grid = list.findChild<GameGrid*>();
    auto* projection = dynamic_cast<GameListProjection*>(grid->model());
    auto* filter = list.findChild<QLineEdit*>();
    filter->setText(QStringLiteral("0400A3A01EE4C000"));
    CHECK(projection->rowCount() == 1);
    const QModelIndex before_idx = projection->index(0, 0);
    grid->setCurrentIndex(before_idx);
    QTest::keyClick(grid, Qt::Key_Return);
    CHECK(boot.calls.size() == 1 && boot.calls[0].path == main_path &&
          boot.calls[0].id == pokopia_id);

    // Replace title with custom override and verify search by custom name + identical boot target
    source->index(0, 0, folder->index());
    folder->child(0, 0)->setData(custom_display, GameListItemPath::TitleRole);
    filter->setText(QStringLiteral("pokopia"));
    CHECK(projection->rowCount() == 1);
    filter->setText(QStringLiteral("0400A3A0"));
    CHECK(projection->rowCount() == 1);
    grid->setCurrentIndex(projection->index(0, 0));
    QTest::keyClick(grid, Qt::Key_Return);
    CHECK(boot.calls.size() == 2 && boot.calls[1].path == boot.calls[0].path &&
          boot.calls[1].id == boot.calls[0].id);
}

// Filter helper over plain items, so the match never depends on the random temporary directory name.
bool FilterListsId(const QString& filter, u64 program_id) {
    QStandardItemModel model;
    auto* item = new QStandardItem(QStringLiteral("Title"));
    item->setData(QStringLiteral("/g/title"), GameListItemPath::FullPathRole);
    item->setData(QStringLiteral("Title"), GameListItemPath::TitleRole);
    item->setData(QVariant::fromValue<qulonglong>(program_id), GameListItemPath::ProgramIdRole);
    model.appendRow(item);
    return Yuzu::FilterMatches(filter, model.index(0, 0));
}

void ExerciseZeroId() {
    constexpr u64 id_with_zero_run = 0x0100000000001000ULL;
    // 2.3-B1 (a): a short numeric filter never lists the zero-ID entry, and lists the known ID.
    CHECK(!FilterListsId(QStringLiteral("0000"), 0));
    CHECK(FilterListsId(QStringLiteral("0000"), id_with_zero_run));
    CHECK(!FilterListsId(QStringLiteral("0000000000000000"), 0));

    // 2.3-B1 (b): library-metadata/0000000000000000 never reaches a zero-ID entry.
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const QString exefs_dir = root.filePath(QStringLiteral("games/Extracted/exefs"));
    CHECK(QDir().mkpath(exefs_dir));
    const QString main_path = QDir(exefs_dir).filePath(QStringLiteral("main"));
    {
        QFile f(main_path);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("main");
    }
    const QString zero_dir = root.filePath(QStringLiteral("config/library-metadata/0000000000000000"));
    CHECK(QDir().mkpath(zero_dir));
    {
        QFile f(QDir(zero_dir).filePath(QStringLiteral("metadata.json")));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(R"({"title":"Shared By Zero ID"})");
    }
    const std::filesystem::path config_dir = root.filePath(QStringLiteral("config")).toStdString();
    const auto zero = QtCommon::GameList::FindLibraryMetadata(main_path.toStdString(), 0, config_dir);
    CHECK(zero.title.isEmpty() && zero.icon_path.isEmpty());
    // A real ID still finds its own directory, so the zero guard is the only difference.
    const QString own_dir = root.filePath(QStringLiteral("config/library-metadata/0000000000000001"));
    CHECK(QDir().mkpath(own_dir));
    {
        QFile f(QDir(own_dir).filePath(QStringLiteral("metadata.json")));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(R"({"title":"Own ID"})");
    }
    const auto named =
        QtCommon::GameList::FindLibraryMetadata(main_path.toStdString(), 0x1, config_dir);
    CHECK(named.title == QStringLiteral("Own ID"));
}

void ExerciseIdFilterMinimum() {
    constexpr u64 pokopia_id = 0x0400A3A01EE4C000ULL;
    constexpr u64 id_with_digits = 0x0100000000001020ULL;
    // 2.3-D1: below four hexadecimal digits only title and file name match, never the ID.
    CHECK(!FilterListsId(QStringLiteral("2"), id_with_digits));
    CHECK(!FilterListsId(QStringLiteral("10"), id_with_digits));
    CHECK(!FilterListsId(QStringLiteral("400"), pokopia_id));
    CHECK(FilterListsId(QStringLiteral("4c000"), pokopia_id));
    CHECK(FilterListsId(QStringLiteral("400A"), pokopia_id));
    CHECK(FilterListsId(QStringLiteral("0400A3A01EE4C000"), pokopia_id));
    CHECK(!FilterListsId(QStringLiteral("0400A3A01EE4C000"), 0));
    // A filter with a non-hexadecimal character never matches an ID.
    CHECK(!FilterListsId(QStringLiteral("0400zzzz"), pokopia_id));
}

} // namespace

bool WarnedAbout(const std::string& needle) {
    return std::ranges::any_of(logged_warnings, [&](const std::string& line) {
        return line.find(needle) != std::string::npos;
    });
}
void logged_warnings_cleared() { logged_warnings.clear(); }
bool ErroredAbout(const std::string& needle) {
    return std::ranges::any_of(logged_errors, [&](const std::string& line) {
        return line.find(needle) != std::string::npos;
    });
}
void logged_errors_cleared() { logged_errors.clear(); }

namespace {

void WriteText(const QString& path, const char* text) {
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(text);
}

void WritePng(const QString& path, QColor color) {
    QImage image(8, 8, QImage::Format_ARGB32);
    image.fill(color);
    CHECK(image.save(path, "PNG"));
}

// 2.3-D6: per-field precedence, wrongly typed fields and local icon containment.
void ExerciseMetadataChain() {
    constexpr u64 id = 0x0100ABCD00000000ULL;
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const QString exefs = root.filePath(QStringLiteral("game/exefs"));
    const QString by_id = root.filePath(QStringLiteral("config/library-metadata/0100ABCD00000000"));
    CHECK(QDir().mkpath(exefs) && QDir().mkpath(by_id));
    const std::string main_path = QDir(exefs).filePath(QStringLiteral("main")).toStdString();
    WriteText(QString::fromStdString(main_path), "main");
    const std::filesystem::path config_dir = root.filePath(QStringLiteral("config")).toStdString();
    const QString copy_json = QDir(exefs).filePath(QStringLiteral("vibeden-game.json"));
    const QString id_json = QDir(by_id).filePath(QStringLiteral("metadata.json"));
    const auto find = [&] { return QtCommon::GameList::FindLibraryMetadata(main_path, id, config_dir); };

    // The copy supplies only a title, the ID file supplies title and icon: field by field.
    WritePng(QDir(by_id).filePath(QStringLiteral("blue.png")), Qt::blue);
    WriteText(id_json, R"({"title":"ID Title","icon":"blue.png"})");
    WriteText(copy_json, R"({"title":"Copy Title"})");
    auto result = find();
    CHECK(result.title == QStringLiteral("Copy Title") &&
          result.icon_path.endsWith(QStringLiteral("blue.png")));

    // A valid copy icon wins over a valid ID icon.
    WritePng(QDir(exefs).filePath(QStringLiteral("red.png")), Qt::red);
    WriteText(copy_json, R"({"icon":"red.png"})");
    result = find();
    CHECK(result.title == QStringLiteral("ID Title") &&
          result.icon_path.endsWith(QStringLiteral("red.png")));

    // Wrongly typed fields are ignored with a warning naming the file and the field.
    logged_warnings.clear();
    WriteText(copy_json, R"({"title":123,"icon":["red.png"]})");
    result = find();
    CHECK(result.title == QStringLiteral("ID Title") &&
          result.icon_path.endsWith(QStringLiteral("blue.png")));
    // 8.16 item 1: one line per file, naming the file and every refused field.
    CHECK(WarnedAbout("vibeden-game.json: refused fields ['title' (must be text), 'icon' (must be text)]"));

    // A local icon that leaves its folder is refused: parent, absolute path and a symlink to outside.
    WritePng(root.filePath(QStringLiteral("game/outside.png")), Qt::green);
    CHECK(QFile::link(root.filePath(QStringLiteral("game/outside.png")),
                      QDir(exefs).filePath(QStringLiteral("link.png"))));
    for (const QString& icon : {QStringLiteral("../outside.png"),
                                root.filePath(QStringLiteral("game/outside.png")),
                                QStringLiteral("link.png")}) {
        logged_warnings.clear();
        WriteText(copy_json, QStringLiteral(R"({"icon":"%1"})").arg(icon).toUtf8().constData());
        result = find();
        CHECK(result.icon_path.endsWith(QStringLiteral("blue.png")));
        CHECK(WarnedAbout("Invalid library icon"));
    }

    // 2.3-D6: the decoder follows the extension; JPEG bytes under a .png name are not an icon.
    QImage jpeg(8, 8, QImage::Format_ARGB32);
    jpeg.fill(Qt::green);
    CHECK(jpeg.save(QDir(exefs).filePath(QStringLiteral("fake.png")), "JPEG"));
    logged_warnings.clear();
    WriteText(copy_json, R"({"icon":"fake.png"})");
    result = find();
    CHECK(result.icon_path.endsWith(QStringLiteral("blue.png")) &&
          WarnedAbout("Invalid library icon"));
}

std::size_t WarningsNaming(const std::string& needle) {
    return static_cast<std::size_t>(std::ranges::count_if(logged_warnings, [&](const std::string& line) {
        return line.find(needle) != std::string::npos;
    }));
}

// 8.16: the same game in the three sources with a different value per field; the text order picks
// each field from the first enabled source that has it, and a wrong field is refused alone.
void ExerciseMetadataSourceOrder() {
    using QtCommon::GameList::MetadataSource;
    using QtCommon::GameList::SourceOrderOrigin;
    constexpr u64 id = 0x0100ABCD00010000ULL;
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const QString exefs = root.filePath(QStringLiteral("game/exefs"));
    const QString by_id = root.filePath(QStringLiteral("config/library-metadata/0100ABCD00010000"));
    const QString scraped = by_id + QStringLiteral("/scraped");
    CHECK(QDir().mkpath(exefs) && QDir().mkpath(scraped));
    const std::string main_path = QDir(exefs).filePath(QStringLiteral("main")).toStdString();
    WriteText(QString::fromStdString(main_path), "main");
    const std::filesystem::path config_dir = root.filePath(QStringLiteral("config")).toStdString();
    const QString copy_json = QDir(exefs).filePath(QStringLiteral("vibeden-game.json"));
    const QString scraped_json = QDir(scraped).filePath(QStringLiteral("metadata.json"));
    CHECK(QtCommon::GameList::ScrapedMetadataPath(id, config_dir).has_value() &&
          !QtCommon::GameList::ScrapedMetadataPath(0, config_dir).has_value());

    WriteText(copy_json, R"({"title":"M","description":"M story","developer":"M dev",
        "publisher":"M pub","genre":"M genre","releaseDate":"2001","players":"1","rating":0.9})");
    WriteText(scraped_json, R"({"title":"S","description":"S story","developer":"S dev",
        "publisher":"S pub","genre":"S genre","releaseDate":"2003-03-03","players":"1-4","rating":0.5})");
    const QtCommon::GameList::PackageTexts package{QStringLiteral("P"), QStringLiteral("P dev")};
    const auto resolve = [&](const char* order_text) {
        const auto order = QtCommon::GameList::ParseMetadataSourceOrder(
            order_text, QtCommon::GameList::DefaultTextSourceOrder(), "text");
        return QtCommon::GameList::ResolveLibraryTexts(
            QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir), package,
            order.order);
    };

    // The three orders: each field from the first source that has it.
    auto texts = resolve("manual,package,scraper");
    CHECK(texts.values.title == QStringLiteral("M") && texts.values.developer == QStringLiteral("M dev") &&
          texts.values.publisher == QStringLiteral("M pub") && texts.values.genre == QStringLiteral("M genre") &&
          texts.values.release_date == QStringLiteral("2001") && texts.values.players == QStringLiteral("1") &&
          texts.values.rating == 0.9 && texts.values.description == QStringLiteral("M story"));
    CHECK(texts.title_source == MetadataSource::Manual && texts.description_source == MetadataSource::Manual);
    texts = resolve("package,scraper,manual");
    // The package has only a title and a developer: the rest comes from the next source.
    CHECK(texts.values.title == QStringLiteral("P") && texts.values.developer == QStringLiteral("P dev") &&
          texts.values.publisher == QStringLiteral("S pub") && texts.values.rating == 0.5 &&
          texts.values.description == QStringLiteral("S story"));
    CHECK(texts.title_source == MetadataSource::Package && texts.description_source == MetadataSource::Scraper);
    texts = resolve("scraper, manual, package");
    CHECK(texts.values.title == QStringLiteral("S") && texts.values.developer == QStringLiteral("S dev") &&
          texts.values.genre == QStringLiteral("S genre") && texts.values.release_date == QStringLiteral("2003-03-03") &&
          texts.values.players == QStringLiteral("1-4") && texts.title_source == MetadataSource::Scraper);

    // Taking the field out of the first source falls to the second.
    WriteText(copy_json, R"({"description":"M story","publisher":"M pub"})");
    texts = resolve("manual,package,scraper");
    CHECK(texts.values.title == QStringLiteral("P") && texts.values.developer == QStringLiteral("P dev") &&
          texts.values.publisher == QStringLiteral("M pub") && texts.values.genre == QStringLiteral("S genre") &&
          texts.values.rating == 0.5 && texts.title_source == MetadataSource::Package);

    // ROM/NUP publisher fallback: fills publisher only when manual and scraper have none.
    {
        const QtCommon::GameList::PackageTexts pkg_with_pub{
            QStringLiteral("P"), QStringLiteral("P dev"), QStringLiteral("P pub")};
        const auto no_pub_sources = QtCommon::GameList::LibraryMetadataSources{};
        const auto fallback_pub = QtCommon::GameList::ResolveLibraryTexts(
            no_pub_sources, pkg_with_pub, QtCommon::GameList::DefaultTextSourceOrder());
        CHECK(fallback_pub.values.publisher == QStringLiteral("P pub"));
        const auto with_pub = QtCommon::GameList::ResolveLibraryTexts(
            QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir), pkg_with_pub,
            QtCommon::GameList::DefaultTextSourceOrder());
        CHECK(with_pub.values.publisher == QStringLiteral("M pub"));
    }

    // A source left out is skipped, even when it has the field; "none" leaves only the chain end.
    texts = resolve("manual,scraper");
    CHECK(texts.values.title == QStringLiteral("S") && texts.values.developer == QStringLiteral("S dev"));
    texts = resolve("none");
    CHECK(texts.values.title.isEmpty() && !texts.title_source && !texts.values.rating);
    CHECK(QtCommon::GameList::ResolveDisplayName(main_path, QString::fromStdString(main_path),
                                                 texts.values.title, {}, id) ==
          QStringLiteral("0100ABCD00010000"));

    // An invalid order logs an error and gives the default; the origin says so.
    for (const char* bad : {"manual,bogus", "manual,manual", "", "manual,,package", "none,manual"}) {
        logged_errors.clear();
        const auto parsed = QtCommon::GameList::ParseMetadataSourceOrder(
            bad, QtCommon::GameList::DefaultTextSourceOrder(), "text");
        CHECK(parsed.order == QtCommon::GameList::DefaultTextSourceOrder() &&
              parsed.origin == SourceOrderOrigin::InvalidSetting);
        CHECK(ErroredAbout(fmt::format("Library metadata text order '{}' is invalid", bad)));
    }
    logged_errors.clear();
    const auto image_default = QtCommon::GameList::ParseMetadataSourceOrder(
        "manual,scraper,package", QtCommon::GameList::DefaultImageSourceOrder(), "image");
    const auto text_setting = QtCommon::GameList::ParseMetadataSourceOrder(
        "scraper", QtCommon::GameList::DefaultTextSourceOrder(), "text");
    CHECK(logged_errors.empty() && image_default.origin == SourceOrderOrigin::Default &&
          text_setting.origin == SourceOrderOrigin::Setting);
    CHECK(QtCommon::GameList::DescribeSourceOrders(text_setting, image_default) ==
          "Library metadata order: texts scraper (setting), images manual,scraper,package (default)");
    CHECK(QtCommon::GameList::FormatMetadataSourceOrder({}) == "none" &&
          QtCommon::GameList::FormatMetadataSourceOrder(QtCommon::GameList::DefaultTextSourceOrder()) ==
              "manual,package,scraper");

    // A new field of the wrong type or form is refused alone; the others of the file stay. One line
    // for the file names every refused field and unknown key.
    logged_warnings.clear();
    WriteText(scraped_json, R"({"title":"S","developer":5,"publisher":"S pub","releaseDate":"2023-02-29",
        "players":"one two three four five six seven","rating":1.5,"genre":["x"],"origin":"x","extra":1})");
    auto sources = QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir);
    CHECK(sources.scraper.title == QStringLiteral("S") && sources.scraper.publisher == QStringLiteral("S pub"));
    CHECK(sources.scraper.developer.isEmpty() && sources.scraper.release_date.isEmpty() &&
          sources.scraper.players.isEmpty() && !sources.scraper.rating && sources.scraper.genre.isEmpty());
    CHECK(sources.scraper.problem_files == 1 && sources.manual.problem_files == 0);
    CHECK(WarningsNaming("scraped/metadata.json") == 1);
    CHECK(WarnedAbout("'developer' (must be text)") && WarnedAbout("'releaseDate' (must be YYYY") &&
          WarnedAbout("'players' (must be text of at most 32 characters)") &&
          WarnedAbout("'rating' (must be a number from 0 to 1)") && WarnedAbout("'genre' (must be text)") &&
          WarnedAbout("unknown keys [extra, origin]"));
    // The valid forms of releaseDate and rating's ends.
    for (const char* date : {"2024", "2024-05", "2024-02-29"}) {
        WriteText(scraped_json, QStringLiteral(R"({"releaseDate":"%1","rating":0})").arg(QLatin1String(date))
                                    .toUtf8().constData());
        sources = QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir);
        CHECK(sources.scraper.release_date == QLatin1String(date) && sources.scraper.rating == 0.0 &&
              sources.scraper.problem_files == 0);
    }
    for (const char* date : {"24", "2024-13", "2024-5", "2024-05-1", "2024/05"}) {
        WriteText(scraped_json, QStringLiteral(R"({"releaseDate":"%1"})").arg(QLatin1String(date))
                                    .toUtf8().constData());
        CHECK(QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir)
                  .scraper.release_date.isEmpty());
    }

    // The copy wins over the ID file field by field for the new fields too.
    WriteText(QDir(by_id).filePath(QStringLiteral("metadata.json")),
              R"({"developer":"ID dev","genre":"ID genre","rating":0.2})");
    WriteText(copy_json, R"({"genre":"M genre"})");
    sources = QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir);
    CHECK(sources.manual.developer == QStringLiteral("ID dev") &&
          sources.manual.genre == QStringLiteral("M genre") && sources.manual.rating == 0.2);

    // Rating text: round(rating * 50) / 10, no ".0".
    CHECK(QtCommon::GameList::FormatLibraryRating(0.9) == QStringLiteral("4.5/5"));
    CHECK(QtCommon::GameList::FormatLibraryRating(1.0) == QStringLiteral("5/5"));
    CHECK(QtCommon::GameList::FormatLibraryRating(0.0) == QStringLiteral("0/5"));
    CHECK(QtCommon::GameList::FormatLibraryRating(0.62) == QStringLiteral("3.1/5"));

    // Item 6: the counter per field and source, the chain end and the files with a logged line.
    QtCommon::GameList::MetadataSourceTally tally;
    WriteText(scraped_json, R"({"title":"S","bogus":1})");
    sources = QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir);
    const auto& image_order = QtCommon::GameList::DefaultImageSourceOrder();
    tally.Add(QtCommon::GameList::ResolveLibraryTexts(sources, package, {MetadataSource::Scraper}),
              QtCommon::GameList::FirstIconSource(sources, true, image_order), sources);
    tally.Add(QtCommon::GameList::ResolveLibraryTexts(sources, package, {}),
              QtCommon::GameList::FirstIconSource(sources, false, image_order), sources);
    CHECK(tally.Summary() ==
          "Library metadata sources: title manual=0 package=0 scraper=1 end=1; description manual=0 "
          "package=0 scraper=0 end=2; icon manual=0 package=1 scraper=0 end=1; files with refused "
          "fields or unknown keys: 2");
    // The icon chain follows the image order: a scraped icon beats the NACP by default.
    WritePng(QDir(scraped).filePath(QStringLiteral("icon.png")), Qt::blue);
    WriteText(scraped_json, R"({"icon":"icon.png"})");
    sources = QtCommon::GameList::FindLibraryMetadataSources(main_path, id, config_dir);
    CHECK(sources.scraper.icon_path.endsWith(QStringLiteral("scraped/icon.png")));
    CHECK(QtCommon::GameList::FirstIconSource(sources, true, image_order) == MetadataSource::Scraper);
    CHECK(QtCommon::GameList::FirstIconSource(sources, true, {MetadataSource::Package}) ==
          MetadataSource::Package);
}

bool Failed(const std::optional<QString>& problem) {
    return problem.has_value();
}

// 5d: the editor's writer round-trips through the reader, keeps unknown fields, removes empty ones,
// leaves the old file on refusal and has no shared destination or cover for program ID zero.
void ExerciseMetadataWrite() {
    using QtCommon::GameList::LibraryMetadataEdit;
    using QtCommon::GameList::MetadataDestination;
    constexpr u64 id = 0x0100ABCD00000000ULL;
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const QDir root(temp.path());
    const QString exefs = root.filePath(QStringLiteral("game/exefs"));
    CHECK(QDir().mkpath(exefs));
    const std::string main_path = QDir(exefs).filePath(QStringLiteral("main")).toStdString();
    WriteText(QString::fromStdString(main_path), "main");
    const std::filesystem::path config_dir = root.filePath(QStringLiteral("config")).toStdString();
    const std::filesystem::path media_dir = root.filePath(QStringLiteral("media")).toStdString();
    const auto path_of = [&](u64 program_id, MetadataDestination destination) {
        return QtCommon::GameList::LibraryMetadataPath(main_path, program_id, config_dir,
                                                       destination);
    };
    const auto find = [&] { return QtCommon::GameList::FindLibraryMetadata(main_path, id, config_dir); };
    const auto read_object = [](const std::filesystem::path& path) {
        QFile f(QString::fromStdString(path.string()));
        CHECK(f.open(QIODevice::ReadOnly));
        return QJsonDocument::fromJson(f.readAll()).object();
    };

    // ID zero: no shared destination and no cover; the copy destination stays.
    CHECK(!path_of(0, MetadataDestination::AllCopiesOfId));
    CHECK(path_of(0, MetadataDestination::ThisCopy).has_value());
    CHECK(Failed(QtCommon::GameList::WriteLibraryCover(media_dir, 0, {})));
    CHECK(!QtCommon::GameList::LibraryMetadataPath("/library/game.nsp", id, config_dir,
                                                   MetadataDestination::ThisCopy));

    // Round trip through the reader: the icon is copied next to the JSON and referenced by name.
    const auto shared = *path_of(id, MetadataDestination::AllCopiesOfId);
    CHECK(shared.parent_path().filename() == "0100ABCD00000000");
    const QString outside_icon = root.filePath(QStringLiteral("picked.png"));
    WritePng(outside_icon, Qt::blue);
    CHECK(!Failed(QtCommon::GameList::WriteLibraryMetadata(
        shared, LibraryMetadataEdit{QStringLiteral(" Shared "), QStringLiteral("Story"), outside_icon})));
    auto result = find();
    CHECK(result.title == QStringLiteral("Shared") && result.description == QStringLiteral("Story") &&
          result.icon_path.endsWith(QStringLiteral("0100ABCD00000000/icon.png")));

    // Unknown fields stay; an empty field is removed; an icon already in the folder is kept by name.
    auto object = read_object(shared);
    object.insert(QStringLiteral("developer"), QStringLiteral("Someone"));
    WriteText(QString::fromStdString(shared.string()), QJsonDocument(object).toJson().constData());
    CHECK(!Failed(QtCommon::GameList::WriteLibraryMetadata(
        shared, LibraryMetadataEdit{{}, QStringLiteral("Story"), result.icon_path})));
    object = read_object(shared);
    CHECK(object.value(QStringLiteral("developer")).toString() == QStringLiteral("Someone"));
    CHECK(!object.contains(QStringLiteral("title")) &&
          object.value(QStringLiteral("icon")).toString() == QStringLiteral("icon.png"));
    CHECK(!Failed(QtCommon::GameList::WriteLibraryMetadata(shared, LibraryMetadataEdit{})));
    object = read_object(shared);
    CHECK(!object.contains(QStringLiteral("icon")) && !object.contains(QStringLiteral("description")) &&
          object.contains(QStringLiteral("developer")));

    // This copy overrides the shared title, field by field.
    const auto copy = *path_of(id, MetadataDestination::ThisCopy);
    CHECK(!Failed(QtCommon::GameList::WriteLibraryMetadata(
        copy, LibraryMetadataEdit{QStringLiteral("Copy"), {}, {}})));
    CHECK(find().title == QStringLiteral("Copy"));

    // Refusals leave the target as it was and no temporary file behind: a file that is not a JSON
    // object, an invalid icon (JPEG bytes under .png), and a target that is a folder.
    const QString copy_json = QString::fromStdString(copy.string());
    WriteText(copy_json, "not json");
    CHECK(Failed(QtCommon::GameList::WriteLibraryMetadata(copy, LibraryMetadataEdit{QStringLiteral("X"), {}, {}})));
    QFile kept(copy_json);
    CHECK(kept.open(QIODevice::ReadOnly) && kept.readAll() == QByteArray("not json"));
    QImage jpeg(8, 8, QImage::Format_ARGB32);
    jpeg.fill(Qt::green);
    const QString fake = root.filePath(QStringLiteral("fake.png"));
    CHECK(jpeg.save(fake, "JPEG"));
    CHECK(Failed(QtCommon::GameList::WriteLibraryMetadata(shared, LibraryMetadataEdit{{}, {}, fake})));
    const QString folder_target = root.filePath(QStringLiteral("blocked/metadata.json"));
    CHECK(QDir().mkpath(folder_target));
    CHECK(Failed(QtCommon::GameList::WriteLibraryMetadata(folder_target.toStdString(),
                                                   LibraryMetadataEdit{QStringLiteral("X"), {}, {}})));
    CHECK(QDir(root.filePath(QStringLiteral("blocked"))).entryList(QDir::Files | QDir::Hidden).isEmpty());
    CHECK(QDir(exefs).entryList(QDir::Files | QDir::Hidden).size() == 2); // main, vibeden-game.json

    // Cover: PNG, then a JPEG replaces it (the PNG would shadow it), then empty removes it.
    CHECK(!Failed(QtCommon::GameList::WriteLibraryCover(media_dir, id, outside_icon)));
    CHECK(QtCommon::GameList::FindLibraryCover(media_dir, id).endsWith(QStringLiteral("cover.png")));
    const QString real_jpeg = root.filePath(QStringLiteral("cover.jpeg"));
    CHECK(jpeg.save(real_jpeg, "JPEG"));
    CHECK(!Failed(QtCommon::GameList::WriteLibraryCover(media_dir, id, real_jpeg)));
    CHECK(QtCommon::GameList::FindLibraryCover(media_dir, id).endsWith(QStringLiteral("cover.jpg")));
    CHECK(Failed(QtCommon::GameList::WriteLibraryCover(media_dir, id, fake)));
    CHECK(!Failed(QtCommon::GameList::WriteLibraryCover(media_dir, id, {})));
    CHECK(QtCommon::GameList::FindLibraryCover(media_dir, id).isEmpty());
}

// 8.24: what the scraper writes is read by the 8.16 chain. "source" is accepted without a warning,
// a description cut to the 16 KiB limit is still read, and the manual field still wins.
void ExerciseScrapedWriterChain() {
    using QtCommon::GameList::MetadataSource;
    constexpr u64 id = 0x0100ABCD00020000ULL;
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const std::filesystem::path config_dir =
        QDir(temp.path()).filePath(QStringLiteral("config")).toStdString();
    MetadataScraper::ScrapedFields fields;
    fields.title = "S";
    fields.description = std::string(20000, 'x') + "\xC3\xA9";
    fields.publisher = "S pub";
    fields.release_date = "2026-03-02";
    fields.rating = 0.8;
    fields.source = {{"title", "screenscraper"}, {"description", "screenscraper"},
                     {"publisher", "thegamesdb"}, {"rating", "screenscraper"}};
    std::string error;
    const auto json = MetadataScraper::BuildMetadataJson(fields, error);
    CHECK(json.has_value() && json->trim_note.has_value());
    CHECK(!MetadataScraper::WriteScrapedGame(config_dir, id, json->bytes, {}).error);
    WriteText(QString::fromStdString(
                  (config_dir / "library-metadata" / "0100ABCD00020000" / "metadata.json").string()),
              R"({"title":"M"})");

    const auto warnings = logged_warnings.size();
    const auto sources = QtCommon::GameList::FindLibraryMetadataSources("", id, config_dir);
    CHECK(logged_warnings.size() == warnings && sources.scraper.problem_files == 0);
    CHECK(sources.scraper.title == QStringLiteral("S") && sources.scraper.rating == 0.8 &&
          sources.scraper.release_date == QStringLiteral("2026-03-02") &&
          sources.scraper.description.size() > 16000);
    const QtCommon::GameList::PackageTexts package{QStringLiteral("P"), QStringLiteral("P dev")};
    const auto texts = QtCommon::GameList::ResolveLibraryTexts(
        sources, package, QtCommon::GameList::DefaultTextSourceOrder());
    CHECK(texts.values.title == QStringLiteral("M") && texts.title_source == MetadataSource::Manual);
    CHECK(texts.values.publisher == QStringLiteral("S pub") &&
          texts.description_source == MetadataSource::Scraper);
}

bool FilterListsPath(const QString& filter, const QString& path, const QString& title) {
    QStandardItemModel model;
    auto* item = new QStandardItem(title);
    item->setData(path, GameListItemPath::FullPathRole);
    item->setData(title, GameListItemPath::TitleRole);
    item->setData(QVariant::fromValue<qulonglong>(0), GameListItemPath::ProgramIdRole);
    model.appendRow(item);
    return Yuzu::FilterMatches(filter, model.index(0, 0));
}

// 2.5-D1: the file name is the last path component, not the whole path.
void ExerciseFilterUsesFileName() {
    const QString path = QStringLiteral("/library/zeldafolder/game.nsp");
    CHECK(!FilterListsPath(QStringLiteral("zeldafolder"), path, QStringLiteral("Other Title")));
    CHECK(FilterListsPath(QStringLiteral("game"), path, QStringLiteral("Other Title")));
    CHECK(FilterListsPath(QStringLiteral("other"), path, QStringLiteral("Other Title")));
    const QString windows = QStringLiteral("C:\\library\\zeldafolder\\game.nsp");
    CHECK(!FilterListsPath(QStringLiteral("zeldafolder"), windows, QStringLiteral("Other Title")));
    CHECK(FilterListsPath(QStringLiteral("game"), windows, QStringLiteral("Other Title")));
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    ExerciseLibrary();
    ExerciseEmptyFolder();
    ExerciseProperties();
    ExerciseScrollPages();
    ExerciseScrollPageFit();
    ExercisePokopiaMetadata();
    ExerciseZeroId();
    ExerciseIdFilterMinimum();
    ExerciseMetadataChain();
    ExerciseMetadataWrite();
    ExerciseMetadataSourceOrder();
    ExerciseScrapedWriterChain();
    ExerciseFilterUsesFileName();
    ExerciseTheme();
    ExerciseValidateThemeCli();
    ExerciseOverlay();
    ExerciseGameSurface();
    ExerciseStatus();
    std::printf("Qt library: 18 cases / %d assertions passed\n", checks);
}
