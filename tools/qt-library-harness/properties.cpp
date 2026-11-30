// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QGraphicsScene>
#include <QMessageBox>
#include <QPushButton>
#include <QTest>
#include <QTimer>

#include "ui_configure_per_game.h"
#include "yuzu/util/scroll_page.h"

void Check(bool passed, const char* expression, const char* file, int line);
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

// Exercise the production menu entry and metadata methods with a readable file, absent
// control metadata and no loader. The dialog widgets come from the production .ui.
using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

namespace FileSys {

struct File {
    std::string GetName() const { return "entry.nsp"; }
    size_t GetSize() const { return 128; }
    std::vector<u8> ReadAllBytes() const { return {}; }
};

using VirtualFile = std::shared_ptr<File>;
struct NACP {
    std::string GetVersionString() const { return {}; }
    std::string GetApplicationName() const { return {}; }
    std::string GetDeveloperName() const { return {}; }
};

struct PatchManager {
    PatchManager(u64, int, int) {}
    std::pair<std::unique_ptr<NACP>, VirtualFile> GetControlMetadata() const { return {}; }
};

} // namespace FileSys

namespace Core {

struct System {
    int GetFileSystemController() const { return 0; }
    int GetContentProvider() const { return 0; }
};

FileSys::VirtualFile GetGameFileFromPath(int, const std::string&) {
    return std::make_shared<FileSys::File>();
}

} // namespace Core

namespace QtCommon {

Core::System fixture_system;
Core::System* system = &fixture_system;
int vfs = 0;

QString ReadableByteSize(size_t size) {
    return QString::number(size);
}

} // namespace QtCommon

namespace Loader {

enum class ResultStatus { Success };
enum class FileType { Unknown };

struct UnavailableLoader {
    explicit operator bool() const { return false; }
    const UnavailableLoader* operator->() const {
        CHECK(false && "unavailable loader accessed");
        return this;
    }
    ResultStatus ReadProgramId(u64&) const { return ResultStatus::Success; }
    ResultStatus ReadTitle(std::string&) const { return ResultStatus::Success; }
    ResultStatus ReadControlData(FileSys::NACP&) const { return ResultStatus::Success; }
    ResultStatus ReadIcon(std::vector<u8>&) const { return ResultStatus::Success; }
    FileType GetFileType() const { return FileType::Unknown; }
};

UnavailableLoader GetLoader(Core::System&, const FileSys::VirtualFile&, u64 = 0) {
    return {};
}

std::string GetFileTypeString(FileType) {
    return "unknown";
}

} // namespace Loader

class PropertiesDialog : public QDialog {
public:
    explicit PropertiesDialog(u64 id) : title_id(id) {
        ui->setupUi(this);
        ui->icon_view->setScene(scene);
    }
    void LoadFromFile(FileSys::VirtualFile file_);

private:
    void LoadConfiguration();

    std::unique_ptr<Ui::ConfigurePerGame> ui = std::make_unique<Ui::ConfigurePerGame>();
    FileSys::VirtualFile file;
    u64 title_id;
    QGraphicsScene* scene = new QGraphicsScene(this);
    Core::System& system = QtCommon::fixture_system;
    struct Addons {
        void LoadFromFile(const FileSys::VirtualFile&) {}
    } addons;
    Addons* addons_tab = &addons;
};

class PropertiesWindow : public QWidget {
public:
    void OnGameListOpenPerGameProperties(const std::string& file, u64 program_id);
    int dialog_result = QDialog::Rejected;

private:
    void OpenPerGameConfiguration(u64 title_id, const std::string& file) {
        PropertiesDialog dialog(title_id);
        dialog.LoadFromFile(Core::GetGameFileFromPath(QtCommon::vfs, file));
        dialog_result = dialog.exec();
    }
};

#include "properties.inc"

} // namespace

void ExerciseProperties() {
    PropertiesWindow window;
    for (const auto id : {u64{0x0100000000001000}, u64{0}}) {
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = dynamic_cast<PropertiesDialog*>(QApplication::activeModalWidget());
            CHECK(dialog);
            const auto find_text = [dialog](const char* name) {
                auto* field = dialog->findChild<QLineEdit*>(QString::fromLatin1(name));
                CHECK(field);
                return field->text();
            };
            CHECK(find_text("display_title_id") ==
                  QStringLiteral("%1").arg(id, 16, 16, QLatin1Char{'0'}).toUpper());
            CHECK(find_text("display_filename") == QLatin1String("entry.nsp"));
            CHECK(find_text("display_format") == QLatin1String("unknown"));
            CHECK(find_text("display_size") == QLatin1String("128"));
            auto* icon = dialog->findChild<QGraphicsView*>(QStringLiteral("icon_view"));
            CHECK(icon && icon->scene()->items().empty());
            auto* box = dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
            CHECK(box && box->button(QDialogButtonBox::Ok)->isEnabled());
            QTest::mouseClick(box->button(QDialogButtonBox::Ok), Qt::LeftButton);
        });
        window.OnGameListOpenPerGameProperties("entry.nsp", id);
        CHECK(window.dialog_result == QDialog::Accepted);
    }
}

// Configure and Properties wrap each settings page in Util::ScrollPage: a dialog holding pages
// taller than a 1280x720 logical screen (4K at 300%) must still shrink to fit it.
void ExerciseScrollPages() {
    QDialog dialog;
    auto* const layout = new QVBoxLayout(&dialog);
    auto* const tabs = new QTabWidget;
    layout->addWidget(tabs);
    std::vector<std::unique_ptr<QWidget>> pages;
    for (int index = 0; index < 2; ++index) {
        auto page = std::make_unique<QWidget>();
        page->setAccessibleName(QStringLiteral("Page %1").arg(index));
        auto* const rows = new QVBoxLayout(page.get());
        for (int row = 0; row < 60; ++row) {
            rows->addWidget(new QCheckBox(QStringLiteral("Option %1").arg(row)));
        }
        pages.push_back(std::move(page));
    }
    CHECK(pages[0]->minimumSizeHint().height() > 720);
    for (const auto& page : pages) {
        tabs->addTab(Util::ScrollPage(page.get()), page->accessibleName());
    }
    CHECK(dialog.minimumSizeHint().height() < 720);
    CHECK(dialog.minimumSizeHint().width() < 1280);
    // The selector re-adds the same pages: the wrapper is reused, not stacked.
    auto* const first = tabs->widget(0);
    tabs->clear();
    tabs->addTab(Util::ScrollPage(pages[0].get()), pages[0]->accessibleName());
    CHECK(tabs->widget(0) == first);
    CHECK(tabs->count() == 1);

    dialog.resize(5000, 5000);
    Util::ClampToScreen(&dialog, nullptr);
    const QRect available = dialog.screen()->availableGeometry();
    CHECK(dialog.width() <= available.width());
    CHECK(dialog.height() <= available.height());
    // Pages owned elsewhere die first, as with the dialogs' unique_ptr tabs.
    pages.clear();
    CHECK(qobject_cast<QScrollArea*>(first)->widget() == nullptr);
}

namespace {

struct FitResult {
    bool scrollbar_visible = false;
    int viewport_height = 0;
    bool frame_on_screen = false;
    bool has_frame = false;
    bool capped = false;
    bool stays_capped = false;
    bool hint_below_cap = false;
};

// Opens a clamped dialog whose only page keeps `page_height` as its minimum height, and reads the
// scrollbar right after show with no further resize.
FitResult ShowClampedDialog(int page_height) {
    QDialog dialog;
    auto* const layout = new QVBoxLayout(&dialog);
    auto* const tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto page = std::make_unique<QWidget>();
    page->setAccessibleName(QStringLiteral("Tall page"));
    page->setMinimumHeight(page_height);
    auto* const area = Util::ScrollPage(page.get());
    tabs->addTab(area, page->accessibleName());
    // Like the dialogs: sized and clamped while hidden, then shown.
    dialog.resize(900, 5000);
    Util::ClampToScreen(&dialog, nullptr);
    dialog.show();
    QApplication::processEvents();
    FitResult result;
    result.scrollbar_visible = area->verticalScrollBar()->isVisible();
    result.viewport_height = area->viewport()->height();
    const QRect available = dialog.screen()->availableGeometry();
    const QRect frame = dialog.frameGeometry();
    result.has_frame = frame.height() > dialog.height();
    result.frame_on_screen = frame.top() >= available.top() && frame.bottom() <= available.bottom();
    // The cap is a hard maximumSize: the frame included, it fits the available area, and neither
    // a later resize nor adjustSize() can take the window past it.
    const QSize cap = dialog.maximumSize();
    result.capped = cap.width() + (frame.width() - dialog.width()) <= available.width() &&
                    cap.height() + (frame.height() - dialog.height()) <= available.height();
    result.hint_below_cap = dialog.minimumSizeHint().height() <= cap.height() &&
                            dialog.minimumSizeHint().width() <= cap.width();
    dialog.resize(5000, 5000);
    dialog.adjustSize();
    result.stays_capped = dialog.size().height() <= cap.height() && dialog.size().width() <= cap.width();
    return result;
}

} // namespace

// The title bar exists only once the native window does, so a dialog clamped while hidden used to
// keep the whole screen as its height: its bottom fell below the screen and the scroll area, sized
// for a viewport reaching down there, showed no scrollbar until the user resized the dialog.
// The offscreen platform draws a frame once the window exists, which reproduces the geometry; the
// Windows symptom itself (no scrollbar) was reported at 300% on a 4K screen and is not run here.
void ExerciseScrollPageFit() {
    const FitResult tall = ShowClampedDialog(5000);
    CHECK(tall.has_frame);
    CHECK(tall.frame_on_screen);
    CHECK(tall.scrollbar_visible);
    CHECK(tall.capped);
    CHECK(tall.stays_capped);
    CHECK(tall.hint_below_cap);
    // The Properties dialog's own layout (info box, icon) must fit a 720-logical-pixel screen too.
    QDialog properties;
    Ui::ConfigurePerGame properties_ui;
    properties_ui.setupUi(&properties);
    CHECK(properties.minimumSizeHint().height() < 690);
    // A page one pixel taller than the viewport that fits the screen needs a scrollbar; a viewport
    // that reaches below the screen is taller than that page and shows none.
    const FitResult borderline = ShowClampedDialog(tall.viewport_height + 1);
    CHECK(borderline.frame_on_screen);
    CHECK(borderline.scrollbar_visible);
}
