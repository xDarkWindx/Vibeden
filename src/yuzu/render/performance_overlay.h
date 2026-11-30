// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include <QPointer>
#include <QWidget>

#include "common/overlay_figures.h"
#include "yuzu/render/overlay_view.h"
#include "yuzu/theme/host_metrics.h"
#include "yuzu/theme/overlay.h"

namespace VideoCore {
class ShaderNotify;
}
namespace Core {
struct PerfStatsResults;
}

class QHBoxLayout;
class QLabel;
class MainWindow;
class OverlayView;

class PerformanceOverlay : public QWidget {
    Q_OBJECT

public:
    /// `anchor`: the widget the game renders into; the overlay theme's anchor places the panel in it (in the main
    /// window when it is null or hidden).
    explicit PerformanceOverlay(MainWindow* parent, QWidget* anchor);
    ~PerformanceOverlay();

    /// The window flags of the floating overlay; an `overlay` slot of the theme embeds it instead (6b).
    static Qt::WindowFlags FloatingFlags() {
        return Qt::FramelessWindowHint | Qt::Tool;
    }
    /// After DesktopTheme::PlaceOverlay moved it: in a slot the layout places it, floating it goes back to its
    /// anchor.
    void Placed();

    /// The active overlay theme (desenho-tecnico-ui-temas.md 8.2): its blocks less the ones the player hid, and the
    /// player's anchor and offset for this package. The overlay keeps measuring the same figures whatever it shows.
    void SetTheme(const DesktopTheme::OverlaySettings& settings, std::vector<DesktopTheme::OverlayBlock> hidden,
                  const DesktopTheme::OverlayPlayerPosition& position);

    /// Values the status bar already reads, pushed by the main window at the stats rate only while the overlay is visible:
    /// shaders building now, and video memory used and its budget in bytes (`available` false, no budget extension or
    /// another renderer, shows "n/a").
    void setHostContext(int shadersBuilding, bool available, std::uint64_t used, std::uint64_t budget);
    /// The time in ms of each frame presented since the last call (Core::PerfStats::GameFrameCapture), pushed by the
    /// main window before each stats update while the overlay is visible: the samples of the tail and of "settled".
    void setFrameTimes(const std::vector<double>& frames_ms);
    /// The host figures of the ram, ramFree and cpu blocks (8.4 item 4), sampled by the main window at the stats rate
    /// only while a block or a status leaf shows them.
    void setHostMetrics(const DesktopTheme::HostMetrics& metrics);
    /// Whether a shown block needs the host figures (the window samples nothing otherwise).
    [[nodiscard]] bool wantsHostMetrics() const;

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void resetPosition();
    void clearSamples();
    void updateContext();
    void updateStats(const Core::PerfStatsResults& results, const VideoCore::ShaderNotify& shaders);
    void publish();

    MainWindow* m_mainWindow = nullptr;
    QPointer<QWidget> m_anchor;
    OverlayView* m_view = nullptr;
    DesktopTheme::OverlayAnchor m_place{DesktopTheme::OverlayAnchor::TopLeft};
    int m_margin = 10;
    // The player's drag, relative to the anchored position.
    QPoint m_offset;
    QRect m_lastArea;
    // The snapshot being filled at this stats update (texts and figures), published once at its end.
    OverlaySnapshot m_next;

    // frametime
    const size_t NUM_FRAMETIME_SAMPLES = 300;
    std::deque<double> m_frametimeSamples;

    // fps
    const size_t NUM_FPS_SAMPLES = 120;
    std::deque<double> m_fpsSamples;

    // Capture context (docs/performance-roadmap.md 0): samples of the last 60 s, kept only while visible.
    std::deque<Common::OverlayFigures::Sample> m_tailSamples;
    std::chrono::steady_clock::time_point m_gameStart;
    int m_shadersBuilding = 0;
    bool m_vramAvailable = false;
    std::uint64_t m_vramUsed = 0;
    std::uint64_t m_vramBudget = 0;
    DesktopTheme::HostMetrics m_host;
    // Thread rows (common/thread_budget_view.h): taken at the stats rate while visible; logged every ~10 s.
    QString m_threadText;
    std::chrono::steady_clock::time_point m_threadLogAt;

    // drag: where the press was, and the offset then
    QPoint m_dragPress;
    QPoint m_dragOffset;
    bool m_dragging = false;

signals:
    void closed();
    /// The player dropped the panel: its offset from the anchored position, to save for the active package.
    void dragged(QPoint offset);
};

/// The policies panel, at the top right of the game: every non-default policy, one per line, so a screenshot carries
/// the whole profile (the performance overlay only says how many). It adds columns instead of cutting when the game is
/// too short for the list. Its own View action, independent of the performance overlay; it takes neither the mouse nor
/// the focus, and is not dragged. With every policy at its default it shows and paints nothing.
class PoliciesOverlay : public QWidget {
    Q_OBJECT

public:
    /// `anchor`: the widget the game renders into; its top right corner places the panel (the main window when null).
    explicit PoliciesOverlay(MainWindow* parent, QWidget* anchor);

    /// Takes the policies text again and follows the anchor: called on show and by the main window at the stats rate
    /// while visible, which also catches a detached render window that moved or went fullscreen.
    void updatePolicies();
    /// The look of the active overlay theme: background, border, radius and text color.
    void SetStyle(const DesktopTheme::OverlayStyle& style);

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void resetPosition();

    MainWindow* m_mainWindow = nullptr;
    QPointer<QWidget> m_anchor;
    QLabel* m_title = nullptr;
    QHBoxLayout* m_columnsLayout = nullptr;
    std::vector<QLabel*> m_columns;
    std::vector<std::string> m_shownColumns;
    DesktopTheme::OverlayStyle m_style;
    bool m_empty = false; // nothing non-default to list: no title, nothing painted
};
