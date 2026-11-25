// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QApplication>
#include <QGraphicsScene>
#include <QMessageBox>
#include <QPushButton>
#include <QTest>
#include <QTimer>

#include "ui_configure_per_game.h"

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
