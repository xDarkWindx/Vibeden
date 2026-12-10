// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointer>
#include <QWidget>

class GameList;
class QAction;
class QHBoxLayout;
class QTreeView;
class QLabel;
class QLineEdit;
class QToolButton;

class GameListSearchField : public QWidget {
    Q_OBJECT

public:
    explicit GameListSearchField(GameList* parent = nullptr);

    QString filterText() const;
    void SetFilterText(const QString& text);
    void setFilterResult(int visible_, int total_);

    void clear();
    void setFocus();
    // Shows the shortcut of `action` next to the placeholder, following later changes of it.
    void SetShortcutAction(QAction* action);
    // A theme's search node: its placeholder (empty keeps the program's), a package icon inside the
    // field on the left, and the shortcut as a key cap on the right instead of in the placeholder.
    // The "Filter:" label, the result count and the close button give way to the field. Reset puts
    // the program's own field back.
    void ApplyThemeLook(const QString& placeholder, const QIcon& icon, bool shortcut_hint);
    void ResetThemeLook();

private:
    void changeEvent(QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    // The key cap sits inside the edit: it follows the edit's own resizes.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void PlaceShortcutHint();
    void RetranslateUI();

    class KeyReleaseEater : public QObject {
    public:
        explicit KeyReleaseEater(GameList* gamelist_, QObject* parent = nullptr);

    private:
        GameList* gamelist = nullptr;

    protected:
        // EventFilter in order to process systemkeys while editing the searchfield
        bool eventFilter(QObject* obj, QEvent* event) override;
    };
    int visible = 0;
    int total = 0;
    QPointer<QAction> shortcut_action;

    QHBoxLayout* layout_filter = nullptr;
    QTreeView* tree_view = nullptr;
    QLabel* label_filter = nullptr;
    QLineEdit* edit_filter = nullptr;
    QLabel* label_filter_result = nullptr;
    QToolButton* button_filter_close = nullptr;
    // Theme look (ApplyThemeLook).
    bool themed = false;
    QString theme_placeholder;
    bool theme_hint = false;
    QAction* theme_icon = nullptr;
    QLabel* shortcut_hint = nullptr;
};
