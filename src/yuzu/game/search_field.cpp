// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/game_list.h"
#include "game/search_field.h"

#include <QAction>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QStyle>
#include <QToolButton>

// TODO: Remove GameList dependence?
GameListSearchField::KeyReleaseEater::KeyReleaseEater(GameList* gamelist_, QObject* parent)
    : QObject(parent), gamelist{gamelist_} {}

// EventFilter in order to process systemkeys while editing the searchfield
bool GameListSearchField::KeyReleaseEater::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() != QEvent::KeyRelease) {
        return QObject::eventFilter(obj, event);
    }

    const auto* key = static_cast<QKeyEvent*>(event);
    auto* search = gamelist->search_field;
    if (key->key() == Qt::Key_Escape && !search->filterText().isEmpty()) {
        search->clear();
        return true;
    }
    if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && search->visible == 1) {
        if (!key->isAutoRepeat()) {
            gamelist->ActivateSingleFilterResult();
        }
        return true;
    }
    return QObject::eventFilter(obj, event);
}

void GameListSearchField::setFilterResult(int visible_, int total_) {
    visible = visible_;
    total = total_;

    label_filter_result->setText(tr("%1 of %n result(s)", "", total).arg(visible));
}

QString GameListSearchField::filterText() const {
    return edit_filter->text();
}

void GameListSearchField::SetFilterText(const QString& text) {
    edit_filter->setText(text);
}

void GameListSearchField::clear() {
    edit_filter->clear();
}

void GameListSearchField::setFocus() {
    if (edit_filter->isVisible()) {
        edit_filter->setFocus();
    }
}

GameListSearchField::GameListSearchField(GameList* parent) : QWidget{parent} {
    auto* const key_release_eater = new KeyReleaseEater(parent, this);
    layout_filter = new QHBoxLayout;
    layout_filter->setContentsMargins(8, 8, 8, 8);
    label_filter = new QLabel;
    edit_filter = new QLineEdit;
    edit_filter->clear();
    edit_filter->installEventFilter(key_release_eater);
    edit_filter->setClearButtonEnabled(true);
    connect(edit_filter, &QLineEdit::textChanged, parent, &GameList::OnTextChanged);
    label_filter_result = new QLabel;
    button_filter_close = new QToolButton(this);
    button_filter_close->setText(QStringLiteral("X"));
    button_filter_close->setCursor(Qt::ArrowCursor);
    button_filter_close->setStyleSheet(
        QStringLiteral("QToolButton{ border: none; padding: 0px; color: "
                       "#000000; font-weight: bold; background: #F0F0F0; }"
                       "QToolButton:hover{ border: none; padding: 0px; color: "
                       "#EEEEEE; font-weight: bold; background: #E81123}"));
    connect(button_filter_close, &QToolButton::clicked, parent, &GameList::OnFilterCloseClicked);
    layout_filter->setSpacing(10);
    layout_filter->addWidget(label_filter);
    layout_filter->addWidget(edit_filter);
    layout_filter->addWidget(label_filter_result);
    layout_filter->addWidget(button_filter_close);
    setLayout(layout_filter);
    RetranslateUI();
}

void GameListSearchField::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QWidget::changeEvent(event);
}

void GameListSearchField::SetShortcutAction(QAction* action) {
    if (shortcut_action) {
        disconnect(shortcut_action, nullptr, this, nullptr);
    }
    shortcut_action = action;
    if (action != nullptr) {
        // The shortcut is user-configurable: follow it instead of copying it once.
        connect(action, &QAction::changed, this, &GameListSearchField::RetranslateUI);
    }
    RetranslateUI();
}

void GameListSearchField::RetranslateUI() {
    label_filter->setText(tr("Filter:"));
    const QString shortcut = shortcut_action
                                 ? shortcut_action->shortcut().toString(QKeySequence::NativeText)
                                 : QString{};
    if (themed) {
        edit_filter->setPlaceholderText(theme_placeholder.isEmpty() ? tr("Search") : theme_placeholder);
        if (shortcut_hint != nullptr) {
            // "Ctrl+F" as the key cap reads "Ctrl F".
            shortcut_hint->setText(QString(shortcut).replace(QLatin1Char('+'), QLatin1Char(' ')));
            shortcut_hint->setVisible(theme_hint && !shortcut.isEmpty());
            PlaceShortcutHint();
        }
        return;
    }
    edit_filter->setPlaceholderText(shortcut.isEmpty()
                                        ? tr("Enter pattern to filter")
                                        : tr("Enter pattern to filter (%1)").arg(shortcut));
}

void GameListSearchField::ApplyThemeLook(const QString& placeholder, const QIcon& icon,
                                         bool hint) {
    ResetThemeLook();
    themed = true;
    theme_placeholder = placeholder;
    theme_hint = hint;
    setProperty("themeSearch", true);
    edit_filter->setObjectName(QStringLiteral("themeSearchEdit"));
    label_filter->hide();
    label_filter_result->hide();
    button_filter_close->hide();
    layout_filter->setContentsMargins(0, 0, 0, 0);
    if (!icon.isNull()) {
        theme_icon = edit_filter->addAction(icon, QLineEdit::LeadingPosition);
    }
    if (hint) {
        shortcut_hint = new QLabel(edit_filter);
        shortcut_hint->setObjectName(QStringLiteral("themeSearchShortcut"));
        shortcut_hint->setAttribute(Qt::WA_TransparentForMouseEvents);
        shortcut_hint->setAlignment(Qt::AlignCenter);
        edit_filter->installEventFilter(this);
    }
    edit_filter->setClearButtonEnabled(!hint);
    // Re-polish so the theme's sheet rules for [themeSearch="true"] apply now.
    style()->unpolish(this);
    style()->polish(this);
    RetranslateUI();
}

void GameListSearchField::ResetThemeLook() {
    if (!themed) {
        return;
    }
    themed = false;
    setProperty("themeSearch", QVariant());
    edit_filter->setObjectName(QString{});
    if (theme_icon != nullptr) {
        edit_filter->removeAction(theme_icon);
        delete theme_icon;
        theme_icon = nullptr;
    }
    edit_filter->removeEventFilter(this);
    delete shortcut_hint;
    shortcut_hint = nullptr;
    edit_filter->setTextMargins(0, 0, 0, 0);
    edit_filter->setClearButtonEnabled(true);
    label_filter->show();
    label_filter_result->show();
    button_filter_close->show();
    layout_filter->setContentsMargins(8, 8, 8, 8);
    style()->unpolish(this);
    style()->polish(this);
    RetranslateUI();
}

void GameListSearchField::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    PlaceShortcutHint();
}

bool GameListSearchField::eventFilter(QObject* watched, QEvent* event) {
    if (watched == edit_filter && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        PlaceShortcutHint();
    }
    return QWidget::eventFilter(watched, event);
}

void GameListSearchField::PlaceShortcutHint() {
    if (shortcut_hint == nullptr) {
        return;
    }
    if (shortcut_hint->isHidden()) {
        edit_filter->setTextMargins(0, 0, 0, 0);
        return;
    }
    shortcut_hint->adjustSize();
    const QSize size = shortcut_hint->sizeHint();
    const int right = 6;
    shortcut_hint->setGeometry(edit_filter->width() - size.width() - right,
                               (edit_filter->height() - size.height()) / 2, size.width(), size.height());
    edit_filter->setTextMargins(0, 0, size.width() + right, 0);
}
