// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/controller_router.h"

#include <QAbstractButton>
#include <QApplication>
#include <QKeyEvent>
#include <QWidget>

namespace DesktopTheme {
namespace {

int KeyFor(PadButton button) {
    switch (button) {
    case PadButton::Up:
        return Qt::Key_Up;
    case PadButton::Down:
        return Qt::Key_Down;
    case PadButton::Left:
        return Qt::Key_Left;
    case PadButton::Right:
        return Qt::Key_Right;
    default:
        break;
    }
    return 0;
}

} // namespace

ControllerRouter::ControllerRouter(QWidget* window_, Env env_, QObject* parent)
    : QObject(parent), window(window_), env(std::move(env_)) {
    repeat_timer.setSingleShot(false);
    connect(&repeat_timer, &QTimer::timeout, this, &ControllerRouter::OnRepeat);
    // Losing the focus to another window ends a repeat.
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
        // The focus moving inside the window is navigation itself; leaving the window (or the
        // application) ends the repeat.
        if (!repeat_timer.isActive()) {
            return;
        }
        // No focus at all while the application window is still active is a transient state.
        const bool lost = now == nullptr ? QApplication::activeWindow() == nullptr
                                         : (!repeat_window || now->window() != repeat_window);
        if (lost) {
            StopRepeat();
        }
    });
}

bool ControllerRouter::Blocked() const {
    return BlockedFor(Target());
}

bool ControllerRouter::BlockedFor(QWidget* target) const {
    // The application is in the background: another program has the controller's attention.
    if (QApplication::activeWindow() == nullptr) {
        return true;
    }
    if (env.game_owns_input && env.game_owns_input()) {
        return true;
    }
    // A widget that is waiting for a controller button to map owns the controller. It may be a child
    // of the modal dialog (the input page marks itself, not the dialog), so look from the widget that
    // would get the key up to its top-level window, and at the modal dialog itself.
    const auto captures = [](const QWidget* widget) {
        for (; widget != nullptr; widget = widget->parentWidget()) {
            if (widget->property("capturesController").toBool()) {
                return true;
            }
        }
        return false;
    };
    if (captures(target)) {
        return true;
    }
    return false;
}

QWidget* ControllerRouter::Target() const {
    return TargetFor(QApplication::focusWidget());
}

QWidget* ControllerRouter::TargetFor(QWidget* focused) const {
    if (auto* popup = QApplication::activePopupWidget()) {
        return popup;
    }
    if (auto* modal = QApplication::activeModalWidget()) {
        return modal->focusWidget() != nullptr ? modal->focusWidget() : modal;
    }
    if (focused != nullptr && window != nullptr && window->isAncestorOf(focused)) {
        return focused;
    }
    if (focused != nullptr && window == nullptr) {
        return focused;
    }
    return env.fallback ? env.fallback() : window;
}

void ControllerRouter::Send(QWidget* target, int key) {
    if (target == nullptr) {
        return;
    }
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &press);
    QCoreApplication::sendEvent(target, &release);
}

void ControllerRouter::StopRepeat() {
    repeat_timer.stop();
    repeating = PadButton::Count;
}

void ControllerRouter::Step(PadButton direction) {
    Send(Target(), KeyFor(direction));
}

void ControllerRouter::OnRepeat() {
    if (repeating == PadButton::Count || Blocked()) {
        StopRepeat();
        return;
    }
    repeat_timer.setInterval(RepeatMs);
    Step(repeating);
}

void ControllerRouter::Press(PadButton button, bool pressed) {
    if (!pressed) {
        // Releasing the repeating direction ends the repeat; other releases need no action.
        if (button == repeating) {
            StopRepeat();
        }
        return;
    }
    if (Blocked()) {
        StopRepeat();
        return;
    }
    if (!Available(button, Target())) {
        return;
    }
    switch (button) {
    case PadButton::Up:
    case PadButton::Down:
    case PadButton::Left:
    case PadButton::Right:
        // The first step is immediate; the repeat starts after the first delay.
        Step(button);
        repeat_window = Target() != nullptr ? Target()->window() : nullptr;
        repeating = button;
        repeat_timer.start(FirstRepeatMs);
        break;
    case PadButton::A:
        Confirm();
        break;
    case PadButton::B:
        Back();
        break;
    case PadButton::X:
        env.open_search();
        break;
    case PadButton::Y:
        env.open_context_menu();
        break;
    case PadButton::L:
        MoveRegion(-1);
        break;
    case PadButton::R:
        MoveRegion(+1);
        break;
    case PadButton::Minus:
        env.open_filter_menu();
        break;
    case PadButton::Plus:
        env.open_main_menu();
        break;
    case PadButton::Count:
        break;
    }
}

bool ControllerRouter::Available(PadButton button, QWidget* target) const {
    const bool free = QApplication::activeModalWidget() == nullptr &&
                      QApplication::activePopupWidget() == nullptr;
    switch (button) {
    case PadButton::Up:
    case PadButton::Down:
    case PadButton::Left:
    case PadButton::Right:
    case PadButton::B:
        return true;
    case PadButton::A:
        return target != nullptr;
    case PadButton::X:
        return free && static_cast<bool>(env.open_search);
    case PadButton::Y:
        return free && static_cast<bool>(env.open_context_menu);
    case PadButton::L:
    case PadButton::R:
        // Regions are the library's, not a dialog's; an open menu takes no region move either.
        return QApplication::activeModalWidget() == nullptr && static_cast<bool>(env.regions);
    case PadButton::Minus:
        return free && static_cast<bool>(env.open_filter_menu);
    case PadButton::Plus:
        return free && static_cast<bool>(env.open_main_menu);
    case PadButton::Count:
        break;
    }
    return false;
}

std::vector<ControllerRouter::Hint> ControllerRouter::ActiveHints(QWidget* focus_widget) const {
    std::vector<Hint> hints;
    QWidget* target = TargetFor(focus_widget);
    if (BlockedFor(target)) {
        return hints;
    }
    const std::pair<PadButton, QString> actions[] = {
        {PadButton::Up, tr("Navigate")},         {PadButton::A, tr("Confirm")},
        {PadButton::B, tr("Back")},              {PadButton::X, tr("Search")},
        {PadButton::Y, tr("Options")},           {PadButton::L, tr("Previous region")},
        {PadButton::R, tr("Next region")},       {PadButton::Minus, tr("Filters")},
        {PadButton::Plus, tr("Menu")},
    };
    for (const auto& [button, action] : actions) {
        if (Available(button, target)) {
            hints.push_back({button, ButtonLabel(button), action});
        }
    }
    return hints;
}

void ControllerRouter::SetButtonLabels(
    std::array<QString, static_cast<std::size_t>(PadButton::Count)> next) {
    if (labels == next) {
        return;
    }
    labels = std::move(next);
    emit MappingChanged();
}

QString ControllerRouter::ButtonLabel(PadButton button) const {
    if (button == PadButton::Count) {
        return {};
    }
    if (labels) {
        return (*labels)[static_cast<std::size_t>(button)];
    }
    // The labels of a full controller; ControllerNavigation maps the other styles to these buttons.
    const std::array<QString, static_cast<std::size_t>(PadButton::Count)> full{
        tr("D-pad"), tr("D-pad"), tr("D-pad"), tr("D-pad"), QStringLiteral("A"),
        QStringLiteral("B"), QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("L"),
        QStringLiteral("R"), QStringLiteral("\u2212"), QStringLiteral("+")};
    return full[static_cast<std::size_t>(button)];
}

void ControllerRouter::Confirm() {
    QWidget* target = Target();
    if (target == nullptr) {
        return;
    }
    // The widget that confirms is where B returns to, whatever opens from it.
    trigger = target;
    if (auto* button = qobject_cast<QAbstractButton*>(target)) {
        button->click();
        return;
    }
    Send(target, Qt::Key_Return);
}

void ControllerRouter::Back() {
    const bool modal_active = QApplication::activeModalWidget() != nullptr;
    QWidget* target = Target();
    Send(target, Qt::Key_Escape);
    if (modal_active) {
        return;
    }
    // After the menu or dialog is gone the focus goes back to the control that opened it.
    QTimer::singleShot(0, this, [this] {
        if (trigger && trigger->isVisible() && trigger->isEnabled() &&
            QApplication::activePopupWidget() == nullptr &&
            QApplication::activeModalWidget() == nullptr) {
            trigger->setFocus(Qt::OtherFocusReason);
        }
    });
}

void ControllerRouter::MoveRegion(int delta) {
    if (!env.regions) {
        return;
    }
    const QList<QWidget*> regions = env.regions();
    if (regions.isEmpty()) {
        return;
    }
    QWidget* focused = QApplication::focusWidget();
    int index = -1;
    for (int i = 0; i < regions.size(); ++i) {
        if (focused != nullptr && (regions[i] == focused || regions[i]->isAncestorOf(focused))) {
            index = i;
            break;
        }
    }
    const int count = static_cast<int>(regions.size());
    const int next = index < 0 ? (delta > 0 ? 0 : count - 1) : (index + delta + count) % count;
    regions[next]->setFocus(Qt::OtherFocusReason);
}

} // namespace DesktopTheme
