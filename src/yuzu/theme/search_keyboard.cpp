// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/search_keyboard.h"

#include <QEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace DesktopTheme {

SearchKeyboard::SearchKeyboard(QLineEdit* target, QPointer<QWidget> return_focus,
                               QPointer<QWidget> fallback_focus, QWidget* parent)
    : QDialog(parent), target_edit(target), return_focus_widget(std::move(return_focus)),
      fallback_focus_widget(std::move(fallback_focus)) {
    setModal(true);
    setObjectName(QStringLiteral("searchKeyboard"));

    auto* root = new QVBoxLayout(this);
    preview_label = new QLabel(this);
    preview_label->setObjectName(QStringLiteral("searchKeyboardPreview"));
    preview_label->setFrameShape(QFrame::StyledPanel);
    preview_label->setMargin(6);
    root->addWidget(preview_label);

    auto* grid = new QGridLayout();
    const auto add_button = [&](const QString& label, const QString& obj_name, int row, int col,
                                auto&& on_click) {
        auto* btn = new QPushButton(label, this);
        btn->setObjectName(obj_name);
        btn->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
        btn->setFocusPolicy(Qt::StrongFocus);
        btn->installEventFilter(this);
        connect(btn, &QPushButton::clicked, this, std::forward<decltype(on_click)>(on_click));
        grid->addWidget(btn, row, col);
        grid_buttons.push_back(btn);
        return btn;
    };

    int index = 0;
    for (char ch = 'A'; ch <= 'Z'; ++ch, ++index) {
        const QString text = QString(QLatin1Char(ch));
        add_button(text, QStringLiteral("key_") + text, index / Columns, index % Columns,
                   [this, text] { AppendText(text); });
    }
    for (char ch = '0'; ch <= '9'; ++ch, ++index) {
        const QString text = QString(QLatin1Char(ch));
        add_button(text, QStringLiteral("key_") + text, index / Columns, index % Columns,
                   [this, text] { AppendText(text); });
    }

    const int action_row = (index + Columns - 1) / Columns;
    space_button = add_button(QString(), QStringLiteral("key_space"), action_row, 0,
                              [this] { AppendText(QStringLiteral(" ")); });
    backspace_button = add_button(QString(), QStringLiteral("key_backspace"), action_row, 1,
                                  [this] { Backspace(); });
    clear_button =
        add_button(QString(), QStringLiteral("key_clear"), action_row, 2, [this] { ClearText(); });
    done_button =
        add_button(QString(), QStringLiteral("key_done"), action_row, 3, [this] { accept(); });
    grid_rows = action_row + 1;

    root->addLayout(grid);

    if (target_edit) {
        connect(target_edit, &QLineEdit::textChanged, this, [this] { SyncPreview(); });
    }
    RetranslateUI();
    SyncPreview();
    if (!grid_buttons.empty()) {
        grid_buttons.front()->setFocus(Qt::OtherFocusReason);
    }
}

void SearchKeyboard::done(int result) {
    QDialog::done(result);
    const auto ret = return_focus_widget;
    const auto fb = fallback_focus_widget;
    QTimer::singleShot(0, parentWidget() ? static_cast<QObject*>(parentWidget()) : this,
                       [ret, fb] {
                           if (ret && ret->isVisible() && ret->isEnabled()) {
                               ret->setFocus(Qt::OtherFocusReason);
                           } else if (fb && fb->isVisible() && fb->isEnabled()) {
                               fb->setFocus(Qt::OtherFocusReason);
                           }
                       });
}

void SearchKeyboard::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }
    QDialog::changeEvent(event);
}

bool SearchKeyboard::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        switch (ke->key()) {
        case Qt::Key_Left:
            MoveGridFocus(0, -1);
            return true;
        case Qt::Key_Right:
            MoveGridFocus(0, 1);
            return true;
        case Qt::Key_Up:
            MoveGridFocus(-1, 0);
            return true;
        case Qt::Key_Down:
            MoveGridFocus(1, 0);
            return true;
        default:
            break;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void SearchKeyboard::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Left:
        MoveGridFocus(0, -1);
        return;
    case Qt::Key_Right:
        MoveGridFocus(0, 1);
        return;
    case Qt::Key_Up:
        MoveGridFocus(-1, 0);
        return;
    case Qt::Key_Down:
        MoveGridFocus(1, 0);
        return;
    default:
        QDialog::keyPressEvent(event);
        return;
    }
}

void SearchKeyboard::MoveGridFocus(int drow, int dcol) {
    if (grid_buttons.empty()) {
        return;
    }
    int cur = -1;
    for (int i = 0; i < static_cast<int>(grid_buttons.size()); ++i) {
        if (grid_buttons[i]->hasFocus()) {
            cur = i;
            break;
        }
    }
    if (cur < 0) {
        grid_buttons.front()->setFocus(Qt::OtherFocusReason);
        return;
    }
    const int count = static_cast<int>(grid_buttons.size());
    if (dcol != 0) {
        const int next = (cur + dcol + count) % count;
        grid_buttons[next]->setFocus(Qt::OtherFocusReason);
        return;
    }
    // Vertical movement by column with wrap-around across rows.
    const int row = cur / Columns;
    const int col = cur % Columns;
    int next_row = (row + drow + grid_rows) % grid_rows;
    int candidate = next_row * Columns + col;
    while (candidate >= count) {
        next_row = (next_row + drow + grid_rows) % grid_rows;
        candidate = next_row * Columns + col;
    }
    grid_buttons[candidate]->setFocus(Qt::OtherFocusReason);
}

void SearchKeyboard::RetranslateUI() {
    setWindowTitle(tr("Search"));
    space_button->setText(tr("Space"));
    backspace_button->setText(tr("Backspace"));
    clear_button->setText(tr("Clear"));
    done_button->setText(tr("Done"));
}

void SearchKeyboard::AppendText(const QString& text) {
    if (!target_edit) {
        return;
    }
    target_edit->setText(target_edit->text() + text);
    SyncPreview();
}

void SearchKeyboard::Backspace() {
    if (!target_edit) {
        return;
    }
    QString s = target_edit->text();
    if (!s.isEmpty()) {
        s.chop(1);
        target_edit->setText(s);
    }
    SyncPreview();
}

void SearchKeyboard::ClearText() {
    if (!target_edit) {
        return;
    }
    target_edit->clear();
    SyncPreview();
}

void SearchKeyboard::SyncPreview() {
    if (preview_label != nullptr) {
        preview_label->setText(target_edit ? target_edit->text() : QString());
    }
}

} // namespace DesktopTheme
