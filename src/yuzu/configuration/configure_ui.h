// SPDX-FileCopyrightText: 2016 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>
#include <QWidget>
#include "common/settings_enums.h"
#include "yuzu/theme/appearance_picker.h"

namespace Core {
class System;
}

namespace Ui {
class ConfigureUi;
}

class QListWidget;

class ConfigureUi : public QWidget {
    Q_OBJECT

public:
    // The theme catalog, the applied choice and the way to apply a new one (MainWindow's ThemeHost).
    explicit ConfigureUi(Core::System& system_, DesktopTheme::AppearancePicker::Context theme,
                         QWidget* parent = nullptr);
    ~ConfigureUi() override;

    void ApplyConfiguration();

    void UpdateScreenshotInfo(Settings::AspectRatio ratio,
                              Settings::ResolutionSetup resolution_info);

private slots:
    void OnLanguageChanged(int index);

signals:
    void LanguageChanged(const QString& locale);

private:
    void RequestGameListUpdate();

    void SetConfiguration();

    void changeEvent(QEvent*) override;
    void RetranslateUI();

    void InitializeLanguageComboBox();
    void InitializeIconSizeComboBox();
    void InitializeRowComboBoxes();

    void UpdateFirstRowComboBox(bool init = false);
    void UpdateSecondRowComboBox(bool init = false);

    void UpdateWidthText();

    // The two metadata source lists (8.16): checked items in their order form the setting.
    void FillSourceOrderList(QListWidget* list, const std::string& setting, bool images);
    [[nodiscard]] static std::string SourceOrderText(const QListWidget* list);

    std::unique_ptr<Ui::ConfigureUi> ui;
    DesktopTheme::AppearancePicker* appearance = nullptr;

    Settings::AspectRatio ratio;
    Settings::ResolutionSetup resolution_setting;
    Core::System& system;
};
