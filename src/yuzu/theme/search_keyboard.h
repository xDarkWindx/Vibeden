// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <vector>

#include <QDialog>
#include <QPointer>

class QEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QWidget;

namespace DesktopTheme {

// Lightweight modal on-screen keyboard bound to the library search field (3d-B3).
class SearchKeyboard : public QDialog {
    Q_OBJECT

public:
    SearchKeyboard(QLineEdit* target, QPointer<QWidget> return_focus,
                   std::function<QWidget*()> fallback_provider,
                   std::function<void()> on_closed = {}, QWidget* parent = nullptr);

    void done(int result) override;

protected:
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void RetranslateUI();
    void MoveGridFocus(int drow, int dcol);
    void AppendText(const QString& text);
    void Backspace();
    void ClearText();
    void SyncPreview();

    static constexpr int Columns = 9;

    QPointer<QLineEdit> target_edit;
    QPointer<QWidget> return_focus_widget;
    std::function<QWidget*()> fallback_provider;
    std::function<void()> on_closed_cb;
    QLabel* preview_label = nullptr;
    QPushButton* space_button = nullptr;
    QPushButton* backspace_button = nullptr;
    QPushButton* clear_button = nullptr;
    QPushButton* done_button = nullptr;
    std::vector<QPushButton*> grid_buttons;
    int grid_rows = 0;
};

} // namespace DesktopTheme
