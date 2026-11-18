// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>
#include <cstdlib>
#include <vector>
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryFile>
#include <QTest>
#include <QThreadPool>
#include <QTimer>

#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/filesystem/filesystem.h"
#include "qt_common/game_list/game_list_p.h"
#include "qt_common/game_list/worker.h"
#include "yuzu/game/game_grid.h"
#include "yuzu/game/game_list.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/game/game_tree.h"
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
void Common::Log::FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char*,
                                    fmt::string_view, const fmt::format_args&) {}
PlayTime::PlayTimeManager::PlayTimeManager() = default;
PlayTime::PlayTimeManager::~PlayTimeManager() = default;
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

namespace {

int checks = 0;

void Check(bool passed, const char* expression, int line) {
    ++checks;
    if (!passed) {
        std::fprintf(stderr, "library.cpp:%d: %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(condition) Check((condition), #condition, __LINE__)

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
        source->AddEntry(Game("Sample Alpha", path, first_program), folder);
        source->AddEntry(Game("Sample Beta", path, second_program), folder);
        source->AddEntry(Game("Unrelated", path + ".missing", 0), folder);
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

    filter->setText("sample");
    tree->setCurrentIndex(Find(source, first_program, folder->index()));
    Switch(list, Settings::GameListMode::GridView);
    CHECK(filter->text() == "sample" && projection->rowCount() == 2 && scans == 1);
    const auto first = [&] { return Find(projection, first_program); };
    const auto second = [&] { return Find(projection, second_program); };
    const auto second_pos = [&] { return grid->visualRect(second()).center(); };
    CHECK(projection->mapToSource(second().siblingAtColumn(3)).column() == 3);
    CHECK(grid->indexAt(second_pos()) == second());
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, second_pos());
    QTest::mouseDClick(grid->viewport(), Qt::LeftButton, {}, second_pos());
    CheckBoot(boot, 1, path, second_program, StartGameType::Normal);
    CHECK(Program(grid->currentIndex()) == second_program && filter->text() == "sample");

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

    filter->setText("beta");
    boot.emulation_running = true;
    QTest::keyClick(filter, Qt::Key_Return);
    CheckBoot(boot, 4, path, second_program, StartGameType::Normal);
    CHECK(filter->text().isEmpty());
    boot.emulation_running = false;
    list.RestoreAfterLaunch();
    CHECK(filter->text() == "beta" && Program(grid->currentIndex()) == second_program);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(filter->text() == "beta" && Program(tree->currentIndex()) == second_program && scans == 1);

    start_scan();
    Switch(list, Settings::GameListMode::GridView);
    Switch(list, Settings::GameListMode::TreeView);
    folder = add_games();
    CHECK(scans == 2 && filter->text() == "beta" && Program(tree->currentIndex()) == second_program);
    filter->setText("sample");
    Switch(list, Settings::GameListMode::GridView);
    folder->removeRow(Find(source, second_program, folder->index()).row());
    CHECK(projection->rowCount() == 1 && Program(grid->currentIndex()) == first_program);

    filter->setText("unrelated");
    QTest::keyClick(filter, Qt::Key_Return);
    CHECK(boot.calls.size() == 4);

    source->AddEntry(Game("Zero", path, 0), folder);
    filter->setText("zero");
    QTest::keyClick(filter, Qt::Key_Return);
    CheckBoot(boot, 5, path, 0, StartGameType::Normal);

    const auto copy_path = path + ".copy";
    source->AddEntry(Game("Sample Alpha", copy_path, first_program), folder);
    filter->setText("alpha");
    CHECK(projection->rowCount() == 2);
    const auto copy = projection->index(1, 0);
    CHECK(Program(copy) == first_program && copy.data(GameListItemPath::FullPathRole) == copy_path);
    grid->setCurrentIndex(copy);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(tree->currentIndex().data(GameListItemPath::FullPathRole) == copy_path);
    Switch(list, Settings::GameListMode::GridView);
    CHECK(grid->currentIndex().data(GameListItemPath::FullPathRole) == copy_path);

    start_scan();
    source->DonePopulating({});
    CHECK(list.IsEmpty() && projection->rowCount() == 0 && scans == 3);
    Switch(list, Settings::GameListMode::TreeView);
    CHECK(list.IsEmpty() && scans == 3 && filter->text() == "alpha");
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    ExerciseLibrary();
    std::printf("Qt library: 1 case / %d assertions passed\n", checks);
}
