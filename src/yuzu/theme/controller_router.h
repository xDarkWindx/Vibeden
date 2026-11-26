// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "yuzu/theme/pad.h"

class QWidget;

namespace DesktopTheme {

// Routes the menu buttons of a controller to the widget that has the focus, instead of always to the
// current collection view: a modal dialog or an open menu gets them, the library gets them otherwise.
// A held direction repeats (first step at once, then after 350 ms every 90 ms) and stops on release,
// on losing the focus, or when the game takes the input.
class ControllerRouter : public QObject {
    Q_OBJECT

public:
    static constexpr int FirstRepeatMs = 350;
    static constexpr int RepeatMs = 90;

    struct Env {
        // True while the game owns the input (running with captured buttons).
        std::function<bool()> game_owns_input;
        // Where the buttons go when nothing in the window has the focus: the collection's view.
        std::function<QWidget*()> fallback;
        // Focus regions in layout order, for L and R.
        std::function<QList<QWidget*>()> regions;
        std::function<void()> open_search;       // X
        std::function<void()> open_context_menu; // Y
        std::function<void()> open_filter_menu;  // minus
        std::function<void()> open_main_menu;    // plus
    };

    ControllerRouter(QWidget* window, Env env, QObject* parent = nullptr);

    // Called for every change of a menu button (ControllerNavigation::PadButtonChanged).
    void Press(PadButton button, bool pressed);

    // The widget the next key goes to: an open menu, a modal dialog's focus widget, the focused widget
    // of the window, or the fallback.
    [[nodiscard]] QWidget* Target() const;
    [[nodiscard]] bool Repeating() const {
        return repeat_timer.isActive();
    }
    void StopRepeat();

private:
    void Send(QWidget* target, int key);
    void Step(PadButton direction);
    void OnRepeat();
    void Confirm();
    void Back();
    void MoveRegion(int delta);
    [[nodiscard]] bool Blocked() const;

    QWidget* window;
    Env env;
    QTimer repeat_timer;
    PadButton repeating = PadButton::Count;
    QPointer<QWidget> repeat_window; // the window the repeating direction was sent to
    QPointer<QWidget> trigger; // where A was pressed, so B can give the focus back
};

} // namespace DesktopTheme
