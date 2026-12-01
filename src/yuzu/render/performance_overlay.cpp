// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/perf_stats.h"
#include "performance_overlay.h"

#include "main_window.h"

#include "common/logging.h"
#include "common/policy.h"
#include "common/thread_budget.h"
#include "common/thread_budget_view.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <string>
#include <vector>

#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QProcessEnvironment>
#include <QScreen>
#include <QVBoxLayout>

namespace {

// The window the overlay sits over: the render window while it shows, else the main window, in global coordinates.
QRect AnchorArea(const QWidget* anchor, const QWidget* window) {
    const QWidget* area = anchor != nullptr && anchor->isVisible() ? anchor : window;
    return QRect(area->mapToGlobal(QPoint{0, 0}), area->size());
}

// The 1% low and the long frames against the project's goal (AGENTS.md 1: 1% low at least 25 FPS, frames above
// 40 ms near zero per minute): what the theme's good, warn and bad colors mean on the tail line.
OverlaySnapshot::Level TailLevel(const Common::OverlayFigures::Tail& tail) {
    if (tail.frames <= 0.0) {
        return OverlaySnapshot::Level::Plain;
    }
    if (tail.low_1pct_fps < 25.0) {
        return OverlaySnapshot::Level::Bad;
    }
    return tail.long_frames_per_minute >= 1.0 ? OverlaySnapshot::Level::Warn : OverlaySnapshot::Level::Good;
}

} // namespace

// TODO(crueter): Reset samples when user changes turbo, slow, etc.
PerformanceOverlay::PerformanceOverlay(MainWindow* parent, QWidget* anchor)
    : QWidget(parent), m_mainWindow{parent}, m_anchor{anchor} {
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlags(FloatingFlags());
    raise();

    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    m_view = new OverlayView(this);
    m_view->setToolTip(
        tr("The tail (frames above 40 ms per minute and the 1% low) is computed from the time of each presented frame "
           "of the last 60 s, collected only while this overlay is visible."));
    box->addWidget(m_view);
    connect(m_view, &OverlayView::SizeHintChanged, this, [this] { Placed(); });
    resize(m_view->sizeHint());
    m_gameStart = std::chrono::steady_clock::now();

    // pos/stats
    resetPosition();
    connect(parent, &MainWindow::positionChanged, this, [this] { resetPosition(); });
    connect(parent, &MainWindow::sizeChanged, this, [this] { resetPosition(); });
    connect(m_mainWindow, &MainWindow::statsUpdated, this, &PerformanceOverlay::updateStats);
}

PerformanceOverlay::~PerformanceOverlay() {
    // No thread rows without the overlay: the spin edges go back to one relaxed load.
    Common::ThreadBudget::SetWanted(false);
}

void PerformanceOverlay::SetTheme(const DesktopTheme::OverlaySettings& settings,
                                  std::vector<DesktopTheme::OverlayBlock> hidden,
                                  const DesktopTheme::OverlayPlayerPosition& position) {
    m_place = position.anchor.value_or(settings.anchor);
    m_margin = settings.margin;
    m_offset = QPoint(position.offset.x, position.offset.y);
    m_view->SetTheme(settings, std::move(hidden));
    Placed();
}

void PerformanceOverlay::Placed() {
    if (!isWindow()) {
        m_view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_view->setMinimumSize(0, 0);
        updateGeometry(); // embedded: the slot's layout drives the container size
        return;
    }
    m_view->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    resize(m_view->sizeHint());
    resetPosition();
}

void PerformanceOverlay::resetPosition() {
    if (!isWindow()) {
        return; // embedded in a theme slot: the layout places it, not the anchor
    }
    const QRect area = AnchorArea(m_anchor.data(), m_mainWindow);
    m_lastArea = area;
    // The anchor places the panel; the widget is larger by the glow on every side.
    const QRect panel = m_view->Panel();
    auto at = DesktopTheme::OverlayPosition(
        m_place, m_margin, DesktopTheme::OverlayRect{area.x(), area.y(), area.width(), area.height()},
        panel.width(), panel.height(), DesktopTheme::OverlayPoint{m_offset.x(), m_offset.y()});
    // A saved drag (or a smaller window since) never leaves the panel out of reach: a grip stays inside
    // the game and on the screen. Only the placement is clamped; the saved offset stays as it was.
    const auto clamp_to = [&](const QRect& bounds) {
        at = DesktopTheme::ClampOverlayPoint(at, panel.width(), panel.height(),
                                             {bounds.x(), bounds.y(), bounds.width(), bounds.height()});
    };
    clamp_to(area);
    if (const QScreen* on = QGuiApplication::screenAt(area.center())) {
        clamp_to(on->availableGeometry());
    }
    move(at.x - panel.x(), at.y - panel.y());
}

void PerformanceOverlay::clearSamples() {
    m_frametimeSamples.clear();
    m_fpsSamples.clear();
    m_tailSamples.clear();
    m_next = OverlaySnapshot{};
}

void PerformanceOverlay::showEvent(QShowEvent* event) {
    // Nothing is collected while hidden, so a shown overlay starts empty instead of with history.
    clearSamples();
    m_view->ResetHeights();
    // The thread rows too: the next Take only sets the baselines.
    Common::ThreadBudget::Reset();
    m_threadText = tr("threads: no data yet");
    m_threadLogAt = std::chrono::steady_clock::now();
    m_next.fps = {tr("0 fps"), tr("Min: 0"), tr("Avg: 0"), tr("Max: 0")};
    m_next.frametime = {tr("0 ms"), tr("Min: 0"), tr("Avg: 0"), tr("Max: 0")};
    updateContext();
    publish();
    resetPosition();
    QWidget::showEvent(event);
}

void PerformanceOverlay::setHostContext(int shadersBuilding, bool available, std::uint64_t used,
                                        std::uint64_t budget) {
    m_shadersBuilding = shadersBuilding;
    m_vramAvailable = available;
    m_vramUsed = used;
    m_vramBudget = budget;
}

void PerformanceOverlay::setFrameTimes(const std::vector<double>& frames_ms) {
    for (const double ms : frames_ms) {
        // A freeze is the point of the tail: every presented frame counts, whatever its length.
        if (ms > 0.0) {
            m_tailSamples.push_back(Common::OverlayFigures::FrameSample(ms));
        }
    }
    Common::OverlayFigures::Trim(m_tailSamples);
}

void PerformanceOverlay::setHostMetrics(const DesktopTheme::HostMetrics& metrics) {
    m_host = metrics;
}

bool PerformanceOverlay::wantsHostMetrics() const {
    using DesktopTheme::OverlayBlock;
    const auto& shown = m_view->Blocks();
    return std::ranges::any_of(shown, [](const OverlayView::Placed& placed) {
        return placed.block == OverlayBlock::Ram || placed.block == OverlayBlock::RamFree ||
               placed.block == OverlayBlock::Cpu;
    });
}

void PerformanceOverlay::publish() {
    m_view->SetSnapshot(std::make_shared<const OverlaySnapshot>(m_next));
}

void PerformanceOverlay::updateStats(const Core::PerfStatsResults& results,
                                     const VideoCore::ShaderNotify& shaders) {
    if (!isVisible()) {
        return;
    }
    auto fps = results.average_game_fps;
    if (!std::isnan(fps)) {
        // don't sample measurements < 3 fps because they are probably outliers or freezes
        static constexpr double FPS_SAMPLE_THRESHOLD = 3.0;

        m_next.fps.value = tr("%1 fps").arg(std::round(fps), 0, 'f', 0);

        // sampling
        if (fps > FPS_SAMPLE_THRESHOLD) {
            m_fpsSamples.push_back(fps);
        }

        if (m_fpsSamples.size() > NUM_FPS_SAMPLES) {
            m_fpsSamples.pop_front();
        }

        // For the average only go back 10 samples max
        if (m_fpsSamples.size() >= 2) {
            const int back_search = std::min(size_t(10), m_fpsSamples.size() - 1);
            double sum = std::accumulate(m_fpsSamples.end() - back_search, m_fpsSamples.end(), 0.0);
            double avg = sum / back_search;

            m_next.fps.avg = tr("Avg: %1").arg(avg, 0, 'f', 0);
        }

        // The graph: the samples as they are, drawn by the view as one polyline.
        if (!m_fpsSamples.empty()) {
            auto [min_it, max_it] = std::minmax_element(m_fpsSamples.begin(), m_fpsSamples.end());
            m_next.fps.min = tr("Min: %1").arg(*min_it, 0, 'f', 0);
            m_next.fps.max = tr("Max: %1").arg(*max_it, 0, 'f', 0);
            m_next.graph.assign(m_fpsSamples.begin(), m_fpsSamples.end());
            m_next.graph_max = *max_it;
        }
    }

    auto ft = results.frametime;
    if (!std::isnan(ft)) {
        // don't sample measurements > 500 ms because they are probably outliers
        static constexpr double FT_SAMPLE_THRESHOLD = 500.0;

        double ft_ms = results.frametime * 1000.0;
        m_next.frametime.value = tr("%1 ms").arg(ft_ms, 0, 'f', 2);

        // sampling
        if (ft_ms <= FT_SAMPLE_THRESHOLD)
            m_frametimeSamples.push_back(ft_ms);

        if (m_frametimeSamples.size() > NUM_FRAMETIME_SAMPLES)
            m_frametimeSamples.pop_front();

        if (!m_frametimeSamples.empty()) {
            auto [min_it, max_it] =
                std::minmax_element(m_frametimeSamples.begin(), m_frametimeSamples.end());
            m_next.frametime.min = tr("Min: %1").arg(*min_it, 0, 'f', 1);
            m_next.frametime.max = tr("Max: %1").arg(*max_it, 0, 'f', 1);
        }

        // For the average only go back 10 samples max
        if (m_frametimeSamples.size() >= 2) {
            const int back_search = std::min(size_t(10), m_frametimeSamples.size() - 1);
            double sum = std::accumulate(m_frametimeSamples.end() - back_search,
                                         m_frametimeSamples.end(), 0.0);
            double avg = sum / back_search;

            m_next.frametime.avg = tr("Avg: %1").arg(avg, 0, 'f', 1);
        }
    }

    // Thread rows: CPU time of each GPU thread and guest core less the spin it stamped, per frame (1000 / the game's
    // fps over the stats interval: the time a frame takes on the wall, not results.frametime, the guest frame's own).
    const auto threads = Common::ThreadBudgetView::Make(Common::ThreadBudget::Take(), fps);
    m_threadText = QString::fromStdString(Common::ThreadBudgetView::Lines(threads));
    const auto now = std::chrono::steady_clock::now();
    if (now - m_threadLogAt >= std::chrono::seconds{10}) {
        m_threadLogAt = now;
        LOG_INFO(Frontend, "{}", Common::ThreadBudgetView::LogLine(threads));
    }

    updateContext();
    publish();
    // A detached render window may have moved or gone fullscreen: follow it at the stats rate.
    if (AnchorArea(m_anchor.data(), m_mainWindow) != m_lastArea) {
        resetPosition();
    }
}

namespace {
// The process environment as "NAME=value" strings, for Common::OverlayFigures::EnvironmentSwitches. Read once: the
// emulator reads its keys at start, so a later change would not be what ran.
const std::vector<std::string>& EnvironmentEntries() {
    static const std::vector<std::string> entries = [] {
        std::vector<std::string> list;
        for (const QString& entry : QProcessEnvironment::systemEnvironment().toStringList()) {
            list.push_back(entry.toStdString());
        }
        return list;
    }();
    return entries;
}
} // namespace

void PerformanceOverlay::updateContext() {
    namespace F = Common::OverlayFigures;
    // Only the count here: the whole list is the policies panel's (PoliciesOverlay), so a long profile does not push
    // this overlay off the window.
    // The environment switches (EDEN_* but EDEN_POLICY) are counted next to the policies: the panel lists them.
    const std::size_t env_count = F::EnvironmentSwitches(EnvironmentEntries()).size();
    QString policyText = tr("policies: %1").arg(
        QString::fromStdString(F::PolicySummary(F::SplitPolicies(Core::Policy::NonDefaultPolicies()))));
    if (env_count != 0) {
        policyText += tr(" | env: %1").arg(env_count);
    }
    const auto up = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - m_gameStart);
    const QString statsText = tr("stats: %1").arg(QString::fromStdString(VideoCommon::BackStats::SelectionDescription()));
    const QString upText = tr("up %1:%2")
                               .arg(up.count() / 60, 2, 10, QLatin1Char('0'))
                               .arg(up.count() % 60, 2, 10, QLatin1Char('0'));
    const QString shaderText = tr("shaders building: %1").arg(m_shadersBuilding);

    const F::Tail tail = F::ComputeTail(m_tailSamples);
    QString tailText;
    if (tail.frames <= 0.0) {
        tailText = tr("last 60 s: no data yet");
    } else {
        tailText = tr(">40 ms: %1/min | 1% low: %2 fps")
                       .arg(tail.long_frames_per_minute, 0, 'f', 1)
                       .arg(tail.low_1pct_fps, 0, 'f', 1);
        if (tail.frames < F::FULL_PERCENTILE_FRAMES) {
            tailText += tr(" (%1 frames)").arg(std::lround(tail.frames));
        }
    }

    const F::Settle settle = F::ComputeSettle(m_tailSamples);
    QString settleText;
    switch (settle.state) {
    case F::SettleState::Settled:
        settleText = tr("settled (halves differ %1%)").arg(settle.drift * 100.0, 0, 'f', 1);
        break;
    case F::SettleState::TooShort:
        settleText = tr("settling (%1 s of 60 s)").arg(settle.covered_seconds, 0, 'f', 0);
        break;
    case F::SettleState::Drifting:
        settleText = tr("settling (halves differ %1%)").arg(settle.drift * 100.0, 0, 'f', 1);
        break;
    }

    QString vramText = tr("vram: n/a");
    if (m_vramAvailable) {
        constexpr double MIB = 1024.0 * 1024.0;
        vramText = tr("vram: %1 / %2 MiB")
                       .arg(static_cast<double>(m_vramUsed) / MIB, 0, 'f', 0)
                       .arg(static_cast<double>(m_vramBudget) / MIB, 0, 'f', 0);
    }

    m_next.threads = {m_threadText};
    m_next.policies = {policyText};
    m_next.stats = {statsText};
    m_next.header = {upText};
    m_next.tail = {tailText, TailLevel(tail)};
    m_next.settling = {settleText, settle.state == F::SettleState::Settled ? OverlaySnapshot::Level::Good
                                                                           : OverlaySnapshot::Level::Warn};
    m_next.shaders = {shaderText};
    m_next.vram = {vramText};
    m_next.vram_fraction.reset();
    if (m_vramAvailable && m_vramBudget != 0) {
        const double fraction = static_cast<double>(m_vramUsed) / static_cast<double>(m_vramBudget);
        m_next.vram_fraction = fraction;
        // Video memory near the budget is where the driver starts to evict: warn at 75%, bad at 90%.
        m_next.vram.level = fraction >= 0.9    ? OverlaySnapshot::Level::Bad
                            : fraction >= 0.75 ? OverlaySnapshot::Level::Warn
                                               : OverlaySnapshot::Level::Good;
    }

    // Host figures (8.4 item 4): "n/a" where the platform or the call gave nothing.
    constexpr double MIB = 1024.0 * 1024.0;
    const auto mib = [](std::uint64_t bytes) { return static_cast<double>(bytes) / MIB; };
    m_next.vram_free = {tr("vram free: n/a")};
    if (m_vramAvailable && m_vramBudget != 0) {
        const std::uint64_t free = m_vramBudget > m_vramUsed ? m_vramBudget - m_vramUsed : 0;
        m_next.vram_free = {tr("vram free: %1 MiB").arg(mib(free), 0, 'f', 0), m_next.vram.level};
    }
    m_next.ram = {m_host.process_bytes ? tr("ram: %1 MiB").arg(mib(*m_host.process_bytes), 0, 'f', 0)
                                       : tr("ram: n/a")};
    m_next.ram_free = {tr("ram free: n/a")};
    if (m_host.free_bytes && m_host.total_bytes && *m_host.total_bytes != 0) {
        const double free = static_cast<double>(*m_host.free_bytes) / static_cast<double>(*m_host.total_bytes);
        // Little free memory is where the system starts paging the emulator out: warn under 20%, bad under 10%.
        m_next.ram_free = {tr("ram free: %1 / %2 MiB")
                               .arg(mib(*m_host.free_bytes), 0, 'f', 0)
                               .arg(mib(*m_host.total_bytes), 0, 'f', 0),
                           free < 0.1   ? OverlaySnapshot::Level::Bad
                           : free < 0.2 ? OverlaySnapshot::Level::Warn
                                        : OverlaySnapshot::Level::Good};
    }
    m_next.cpu = {m_host.cpu_percent ? tr("cpu: %1%").arg(*m_host.cpu_percent, 0, 'f', 1) : tr("cpu: n/a")};
}

void PerformanceOverlay::paintEvent(QPaintEvent* event) {
    // The view paints the panel; this window stays transparent around it.
    QWidget::paintEvent(event);
}

void PerformanceOverlay::mousePressEvent(QMouseEvent* event) {
    // Embedded in a theme slot it does not move; only the floating overlay is dragged.
    if (event->button() == Qt::LeftButton && isWindow()) {
        m_dragPress = event->globalPosition().toPoint();
        m_dragOffset = m_offset;
        m_dragging = true;
    }
}

void PerformanceOverlay::mouseMoveEvent(QMouseEvent* event) {
    // The drag moves the panel away from its anchored place; the offset is what is kept.
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        m_offset = m_dragOffset + (event->globalPosition().toPoint() - m_dragPress);
        resetPosition();
    }
}

void PerformanceOverlay::mouseReleaseEvent(QMouseEvent* event) {
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        if (m_offset != m_dragOffset) {
            emit dragged(m_offset);
        }
    }
}

void PerformanceOverlay::closeEvent(QCloseEvent* event) {
    emit closed();
}

namespace {
// Gap between the policies panel and the game's top right corner, in pixels.
constexpr int POLICIES_EDGE = 10;
} // namespace

PoliciesOverlay::PoliciesOverlay(MainWindow* parent, QWidget* anchor)
    : QWidget(parent), m_mainWindow{parent}, m_anchor{anchor} {
    // A frameless tool window over the game like the performance overlay, but input passes through it and it never
    // takes the focus: a click or a key meant for the game reaches the game.
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowTransparentForInput |
                   Qt::WindowDoesNotAcceptFocus);
    setFocusPolicy(Qt::NoFocus);

    // The performance overlay's context lines: its .ui font at 8 points.
    QFont textFont(QStringLiteral("Sans Serif"));
    textFont.setPointSize(8);
    setFont(textFont);

    auto* box = new QVBoxLayout(this);
    m_title = new QLabel(this);
    m_title->setTextInteractionFlags(Qt::NoTextInteraction);
    box->addWidget(m_title);
    m_columnsLayout = new QHBoxLayout();
    m_columnsLayout->setSpacing(12);
    box->addLayout(m_columnsLayout);

    connect(parent, &MainWindow::positionChanged, this, [this] { resetPosition(); });
    connect(parent, &MainWindow::sizeChanged, this, [this] { resetPosition(); });
}

void PoliciesOverlay::showEvent(QShowEvent* event) {
    updatePolicies();
    QWidget::showEvent(event);
}

void PoliciesOverlay::updatePolicies() {
    namespace F = Common::OverlayFigures;
    F::PolicyList list = F::SplitPolicies(Core::Policy::NonDefaultPolicies());
    // The EDEN_* environment switches go under the policies (user, 2026-11-28): experiment keys are not policies, and a
    // screenshot has to show them too.
    const std::vector<std::string> env = F::EnvironmentSwitches(EnvironmentEntries());
    const bool no_policies = list.entries.empty();
    list.entries.insert(list.entries.end(), env.begin(), env.end());
    // With nothing to list the panel stays empty and unpainted (8.9 item 6): "policies: default" alone repeats the
    // performance overlay's policies line, and as a box apart from a docked overlay it looked stray over the game.
    m_empty = list.entries.empty();
    m_title->setVisible(!m_empty);
    m_title->setText(list.entries.empty() ? tr("policies: default")
                     : no_policies          ? tr("policies: default; environment")
                     : env.empty()          ? tr("policies")
                                            : tr("policies; environment"));

    // Lines that fit in the game's height under the title: more columns instead of a cut list.
    const QWidget* area = !m_anchor.isNull() && m_anchor->isVisible() ? m_anchor.data() : m_mainWindow;
    const int line = std::max(1, QFontMetrics(font()).lineSpacing());
    const QMargins margins = layout()->contentsMargins();
    const int room = area->height() - 2 * POLICIES_EDGE - margins.top() - margins.bottom() - line -
                     layout()->spacing();
    const std::vector<std::string> columns =
        F::PolicyColumns(list.entries, static_cast<std::size_t>(std::max(1, room / line)));
    if (columns != m_shownColumns) {
        while (m_columns.size() < columns.size()) {
            auto* label = new QLabel(this);
            label->setTextInteractionFlags(Qt::NoTextInteraction);
            label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            label->setPalette(m_title->palette());
            m_columnsLayout->addWidget(label, 0, Qt::AlignTop);
            m_columns.push_back(label);
        }
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            m_columns[i]->setText(i < columns.size() ? QString::fromStdString(columns[i]) : QString{});
            m_columns[i]->setVisible(i < columns.size());
        }
        m_shownColumns = columns;
    }
    // resize, not adjustSize: adjustSize caps a window at 2/3 of the screen, which would cut a fullscreen list.
    resize(sizeHint());
    resetPosition();
}

void PoliciesOverlay::resetPosition() {
    const QWidget* area = !m_anchor.isNull() && m_anchor->isVisible() ? m_anchor.data() : m_mainWindow;
    const QPoint topRight = area->mapToGlobal(QPoint{area->width(), 0});
    move(topRight.x() - width() - POLICIES_EDGE, topRight.y() + POLICIES_EDGE);
}

void PoliciesOverlay::SetStyle(const DesktopTheme::OverlayStyle& style) {
    m_style = style;
    // The labels take the theme's text color; a style without one keeps the window text.
    const OverlayColors colors = ResolveOverlayColors(m_style, QWidget::palette());
    QPalette text = palette();
    text.setColor(QPalette::WindowText, colors.text);
    for (QLabel* label : findChildren<QLabel*>()) {
        label->setPalette(text);
    }
    update();
}

void PoliciesOverlay::paintEvent(QPaintEvent* event) {
    if (m_empty) {
        return;
    }
    // The look of the active overlay theme (8.2 item 4): its background, border and radius, no glow.
    const OverlayColors colors = ResolveOverlayColors(m_style, palette());
    QPainter painter(this);

    painter.setRenderHint(QPainter::Antialiasing);

    painter.setBrush(colors.background);
    painter.setPen(colors.border ? QPen(*colors.border, colors.border_width) : QPen(Qt::NoPen));

    const QRectF body = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.drawRoundedRect(body, colors.radius, colors.radius);
}
