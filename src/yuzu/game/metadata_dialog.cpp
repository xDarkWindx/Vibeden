// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/game/metadata_dialog.h"

#include <string>
#include <utility>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "qt_common/game_list/library_metadata.h"

namespace {

using QtCommon::GameList::MetadataDestination;

constexpr int preview_side = 96;

QString FromPath(const std::filesystem::path& path) {
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

} // namespace

MetadataDialog::MetadataDialog(std::string path_, u64 program_id_,
                               std::filesystem::path config_dir_,
                               std::filesystem::path media_dir_, QWidget* parent)
    : QDialog(parent), path{std::move(path_)}, program_id{program_id_},
      config_dir{std::move(config_dir_)}, media_dir{std::move(media_dir_)} {
    setWindowTitle(tr("Edit Metadata"));
    auto* form = new QFormLayout;

    // Only the destinations that apply to this entry are offered: a disabled row looks the same as
    // the others under the theme styles, so it read as a broken choice. Why one is missing goes in
    // the combo's tooltip, and with one destination left the combo just shows it.
    destination = new QComboBox(this);
    QStringList missing;
    const auto add_destination = [&](const QString& text, MetadataDestination value,
                                     const QString& unavailable) {
        if (QtCommon::GameList::LibraryMetadataPath(path, program_id, config_dir, value)) {
            destination->addItem(text, static_cast<int>(value));
        } else {
            missing.push_back(tr("%1: %2").arg(text, unavailable));
        }
    };
    add_destination(tr("This copy"), MetadataDestination::ThisCopy,
                    tr("only an extracted game (a listed \"main\" file) has a per-copy file."));
    add_destination(tr("All copies of this ID"), MetadataDestination::AllCopiesOfId,
                    tr("this entry has no program ID."));
    destination->setEnabled(destination->count() > 1);
    // Which files this entry can write, and why one is not offered (AGENTS 5.1).
    LOG_INFO(Frontend, "Edit Metadata: path '{}', program ID {:016X}, offered {}, not offered: {}", path,
             program_id, destination->count(),
             missing.isEmpty() ? std::string("none") : missing.join(QStringLiteral("; ")).toStdString());
    if (!missing.isEmpty()) {
        destination->setToolTip(tr("Not offered here:\n%1").arg(missing.join(QLatin1Char('\n'))));
    }
    form->addRow(tr("Save to:"), destination);

    title = new QLineEdit(this);
    form->addRow(tr("Title:"), title);
    description = new QPlainTextEdit(this);
    description->setTabChangesFocus(true);
    form->addRow(tr("Description:"), description);

    const auto add_image = [&](ImageField& field, const QString& label) {
        auto* row = new QHBoxLayout;
        field.preview = new QLabel(this);
        field.preview->setFixedSize(preview_side, preview_side);
        field.preview->setAlignment(Qt::AlignCenter);
        field.preview->setFrameShape(QFrame::StyledPanel);
        field.name = new QLabel(this);
        field.name->setWordWrap(true);
        auto* choose = new QPushButton(tr("Choose..."), this);
        auto* clear = new QPushButton(tr("Clear"), this);
        connect(choose, &QPushButton::clicked, this, [this, &field] { PickImage(field); });
        connect(clear, &QPushButton::clicked, this, [this, &field] { ShowImage(field, {}); });
        auto* buttons = new QVBoxLayout;
        buttons->addWidget(choose);
        buttons->addWidget(clear);
        buttons->addStretch();
        row->addWidget(field.preview);
        row->addWidget(field.name, 1);
        row->addLayout(buttons);
        form->addRow(label, row);
        return std::pair{choose, clear};
    };
    add_image(icon, tr("Icon:"));
    const auto [cover_choose, cover_clear] = add_image(cover, tr("Cover:"));
    if (program_id == 0) {
        // The cover lives in media/<ID>/, so an entry without an ID has nowhere to keep one.
        const QString why = tr("Covers are kept per program ID; this entry has none.");
        for (QWidget* widget : {static_cast<QWidget*>(cover_choose),
                                static_cast<QWidget*>(cover_clear),
                                static_cast<QWidget*>(cover.preview)}) {
            widget->setEnabled(false);
            widget->setToolTip(why);
        }
    }

    auto* box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &MetadataDialog::Save);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(box);

    // The per-copy file wins field by field, so it is the default where it applies.
    const bool copy_available = QtCommon::GameList::LibraryMetadataPath(
                                    path, program_id, config_dir, MetadataDestination::ThisCopy)
                                    .has_value();
    // The per-copy file is listed first when it applies.
    destination->setCurrentIndex(0);
    connect(destination, &QComboBox::currentIndexChanged, this, [this] { LoadDestination(); });
    LoadDestination();
    ShowImage(cover, QtCommon::GameList::FindLibraryCover(media_dir, program_id));
    box->button(QDialogButtonBox::Save)
        ->setEnabled(copy_available || program_id != 0);
}

void MetadataDialog::LoadDestination() {
    // Prefilled from what the chosen file holds now, not from the merged chain.
    const auto target = QtCommon::GameList::LibraryMetadataPath(
        path, program_id, config_dir,
        static_cast<MetadataDestination>(destination->currentData().toInt()));
    const auto stored = target ? QtCommon::GameList::ReadLibraryMetadata(FromPath(*target))
                               : QtCommon::GameList::LibraryMetadata{};
    title->setText(stored.title);
    description->setPlainText(stored.description);
    ShowImage(icon, stored.icon_path);
}

void MetadataDialog::PickImage(ImageField& field) {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Choose Image"), field.file.isEmpty() ? QString{} : QFileInfo(field.file).path(),
        tr("Images (*.png *.jpg *.jpeg)"));
    if (file.isEmpty()) {
        return;
    }
    if (!QtCommon::GameList::IsLibraryImage(file)) {
        QMessageBox::warning(this, tr("Edit Metadata"),
                             tr("The image must be a PNG or JPEG file up to 4096x4096 and 16 MiB."));
        return;
    }
    ShowImage(field, file);
}

void MetadataDialog::ShowImage(ImageField& field, const QString& file) {
    field.file = file;
    field.name->setText(file.isEmpty() ? tr("(none)") : QFileInfo(file).fileName());
    QPixmap pixmap;
    if (!file.isEmpty()) {
        QImageReader reader(file);
        reader.setScaledSize(reader.size().scaled(preview_side, preview_side, Qt::KeepAspectRatio));
        pixmap = QPixmap::fromImage(reader.read());
    }
    field.preview->setPixmap(pixmap);
}

void MetadataDialog::Save() {
    const auto target = QtCommon::GameList::LibraryMetadataPath(
        path, program_id, config_dir,
        static_cast<MetadataDestination>(destination->currentData().toInt()));
    if (!target) {
        QMessageBox::warning(this, tr("Edit Metadata"),
                             tr("This destination is not available for this entry."));
        return;
    }
    const QtCommon::GameList::LibraryMetadataEdit edit{title->text(), description->toPlainText(),
                                                       icon.file};
    auto problem = QtCommon::GameList::WriteLibraryMetadata(*target, edit);
    if (!problem && program_id != 0) {
        problem = QtCommon::GameList::WriteLibraryCover(media_dir, program_id, cover.file);
    }
    if (problem) {
        QMessageBox::warning(this, tr("Edit Metadata"), *problem);
        return;
    }
    accept();
}
