// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>

#include <QObject>
#include <QPointer>
#include <QWidget>

namespace DesktopTheme {

// A frameless top-level window's resize borders (`nativeFrame: false`): thin transparent strips on
// its edges and corners, above the content, that hand a press to the platform's own resize (so
// snapping and the system cursor feedback work). They hide while the window is maximized or full
// screen, and go with Remove (or with the window).
class FrameEdges final : public QObject {
public:
    explicit FrameEdges(QWidget* window, int thickness = 6);
    ~FrameEdges() override;

    // Makes `window` frameless or puts the system frame back; the window is shown again when it was
    // visible (a flag change hides it). Returns whether anything changed.
    static bool SetFrameless(QWidget* window, bool frameless);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void Place();

    QPointer<QWidget> window;
    int thickness;
    // left, top, right, bottom, top-left, top-right, bottom-left, bottom-right
    std::array<QWidget*, 8> strips{};
};

} // namespace DesktopTheme
