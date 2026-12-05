// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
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

    // One action the controller can take right now and the button that takes it, as the hint bar
    // shows it. The directions are one hint.
    struct Hint {
        PadButton button;
        QString button_label;
        QString action;
    };
    // The actions Press would perform with the focus on `focus_widget` (an open popup or a modal
    // dialog still takes precedence, as for the buttons themselves). Empty while blocked.
    [[nodiscard]] std::vector<Hint> ActiveHints(QWidget* focus_widget) const;
    // The label of each button in the active mapping (full controller, Joy-Con held sideways, a
    // remapped layout); a change is announced so the hint bars follow it.
    void SetButtonLabels(std::array<QString, static_cast<std::size_t>(PadButton::Count)> labels);
    [[nodiscard]] QString ButtonLabel(PadButton button) const;

    // Called for every change of a menu button (ControllerNavigation::PadButtonChanged).
    void Press(PadButton button, bool pressed);

    // The widget the next key goes to: an open menu, a modal dialog's focus widget, the focused widget
    // of the window, or the fallback.
    [[nodiscard]] QWidget* Target() const;
    [[nodiscard]] bool Repeating() const {
        return repeat_timer.isActive();
    }
    void StopRepeat();

signals:
    void MappingChanged();

private:
    // Whether `button` does something with the buttons going to `target`: the one test Press and
    // ActiveHints share, so a hint never names an action the button would not perform.
    [[nodiscard]] bool Available(PadButton button, QWidget* target) const;
    [[nodiscard]] QWidget* TargetFor(QWidget* focused) const;
    [[nodiscard]] bool BlockedFor(QWidget* target) const;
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
    // The labels of the active mapping; empty means the full controller's, translated on every
    // read so a language change reaches the hint bars without a new router (4b-D9).
    std::optional<std::array<QString, static_cast<std::size_t>(PadButton::Count)>> labels;
};

} // namespace DesktopTheme
