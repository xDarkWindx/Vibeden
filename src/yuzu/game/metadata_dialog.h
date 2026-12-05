// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <string>

#include <QDialog>

#include "common/common_types.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;

// Edit Metadata... of the game list: title, description, icon and cover of one entry, written to
// the per-copy or per-ID file that QtCommon::GameList::FindLibraryMetadata reads.
class MetadataDialog : public QDialog {
    Q_OBJECT

public:
    MetadataDialog(std::string path, u64 program_id, std::filesystem::path config_dir,
                   std::filesystem::path media_dir, QWidget* parent = nullptr);

private:
    // One image field: the chosen file, its preview and the buttons that pick or clear it.
    struct ImageField {
        QString file;
        QLabel* preview = nullptr;
        QLabel* name = nullptr;
    };

    void LoadDestination();
    void PickImage(ImageField& field);
    void ShowImage(ImageField& field, const QString& file);
    void Save();

    std::string path;
    u64 program_id;
    std::filesystem::path config_dir;
    std::filesystem::path media_dir;

    QComboBox* destination = nullptr;
    QLineEdit* title = nullptr;
    QPlainTextEdit* description = nullptr;
    ImageField icon;
    ImageField cover;
};
