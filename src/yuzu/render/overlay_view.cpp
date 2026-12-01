// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/render/overlay_view.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

#include <QEvent>
#include <QResizeEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include "common/logging.h"

namespace {

using DesktopTheme::OverlayBlock;

// The look before the themes: the panel took the window color at this alpha, under the window text.
constexpr int DefaultBackgroundAlpha = 170;
// The panel width of one column at scale 1 (the old .ui form), two columns, and side-by-side graph.
constexpr int OneColumnWidth = 225;
constexpr int TwoColumnWidth = 300;
constexpr int WideColumnWidth = 460;
constexpr int GraphHeight = 100;
// The lowest graph a docked overlay keeps when it has to give up height (8.9 item 5).
constexpr int MinGraphHeight = 24;

int HexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::optional<QColor> Role(const DesktopTheme::OverlayStyle& style, std::string_view role) {
    const auto it = style.colors.find(role);
    if (it == style.colors.end()) {
        return std::nullopt;
    }
    return OverlayColor(it->second);
}

} // namespace

QColor OverlayColor(std::string_view hex) {
    // The manifest reader accepted the text already; an invalid color here is a defect, said once.
    if ((hex.size() != 7 && hex.size() != 9) || hex.front() != '#') {
        LOG_ERROR(Frontend, "Overlay color '{}' is not #RRGGBB or #RRGGBBAA", hex);
        return QColor(Qt::magenta);
    }
    int channels[4] = {0, 0, 0, 255};
    for (std::size_t i = 0; i < (hex.size() - 1) / 2; ++i) {
        const int high = HexValue(hex[1 + i * 2]);
        const int low = HexValue(hex[2 + i * 2]);
        if (high < 0 || low < 0) {
            LOG_ERROR(Frontend, "Overlay color '{}' is not hexadecimal", hex);
            return QColor(Qt::magenta);
        }
        channels[i] = high * 16 + low;
    }
    return QColor(channels[0], channels[1], channels[2], channels[3]);
}

OverlayColors ResolveOverlayColors(const DesktopTheme::OverlayStyle& style, const QPalette& palette) {
    OverlayColors out;
    if (style.background) {
        out.background = OverlayColor(*style.background);
    } else {
        out.background = palette.color(QPalette::Window);
        out.background.setAlpha(DefaultBackgroundAlpha);
    }
    out.text = Role(style, "text").value_or(palette.color(QPalette::WindowText));
    out.label = Role(style, "label").value_or(out.text);
    out.graph = Role(style, "graph").value_or(QColor(Qt::black));
    out.fps = Role(style, "fps").value_or(QColor(Qt::red));
    out.frametime = Role(style, "frametime").value_or(QColor(Qt::blue));
    out.good = Role(style, "good").value_or(out.text);
    out.warn = Role(style, "warn").value_or(out.text);
    out.bad = Role(style, "bad").value_or(out.text);
    if (style.border && style.border->width > 0) {
        out.border = OverlayColor(style.border->color);
        out.border_width = style.border->width;
    }
    if (style.glow && style.glow->radius > 0) {
        out.glow = OverlayColor(style.glow->color);
        out.glow_radius = style.glow->radius;
    }
    out.radius = style.radius.value_or(out.radius);
    out.padding = style.padding.value_or(out.padding);
    out.gap = style.gap.value_or(out.gap);
    return out;
}

OverlayView::OverlayView(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    UpdateFonts(settings.scale);
    colors = ResolveOverlayColors(settings.style, palette());
    Relayout();
}

OverlayView::~OverlayView() = default;

void OverlayView::SetTheme(const DesktopTheme::OverlaySettings& new_settings,
                           std::vector<OverlayBlock> new_hidden) {
    settings = new_settings;
    hidden = std::move(new_hidden);
    colors = ResolveOverlayColors(settings.style, palette());
    UpdateFonts(settings.scale);
    row_heights.clear();
    static_dirty = true;
    Relayout();
    update();
}

void OverlayView::SetSnapshot(std::shared_ptr<const OverlaySnapshot> new_snapshot) {
    snapshot = std::move(new_snapshot);
    // The text blocks may need more lines; the static layer is redrawn only when the layout moved.
    Relayout();
    update();
}

void OverlayView::ResetHeights() {
    row_heights.clear();
    Relayout();
}

QSize OverlayView::sizeHint() const {
    return needed;
}

void OverlayView::UpdateFonts(double scale) {
    active_scale = scale;
    // The family the old form used; a package names another one, which Qt replaces when missing.
    QString family = QStringLiteral("Sans Serif");
    if (!settings.font.empty()) {
        family = QString::fromStdString(settings.font);
        static std::set<std::string> reported;
        if (!QFontDatabase::hasFamily(family) && reported.insert(settings.font).second) {
            LOG_WARNING(Frontend, "Overlay font '{}' is not installed; Qt uses a replacement",
                        settings.font);
        }
    }
    title_font = QFont(family);
    title_font.setPointSizeF(std::max(6.0, 12.0 * scale));
    title_font.setBold(true);
    value_font = QFont(family);
    value_font.setPointSizeF(std::max(6.0, 12.0 * scale));
    value_font.setWeight(QFont::DemiBold);
    small_font = QFont(family);
    small_font.setPointSizeF(std::max(5.5, 8.5 * scale));
    line_font = QFont(family);
    line_font.setPointSizeF(std::max(5.5, 8.0 * scale));
}

const OverlaySnapshot::Line* OverlayView::LineOf(OverlayBlock block) const {
    if (!snapshot) {
        return nullptr;
    }
    switch (block) {
    case OverlayBlock::Header:
        return &snapshot->header;
    case OverlayBlock::Threads:
        return &snapshot->threads;
    case OverlayBlock::Tail:
        return &snapshot->tail;
    case OverlayBlock::Settling:
        return &snapshot->settling;
    case OverlayBlock::Shaders:
        return &snapshot->shaders;
    case OverlayBlock::Vram:
        return &snapshot->vram;
    case OverlayBlock::Policies:
        return &snapshot->policies;
    case OverlayBlock::Stats:
        return &snapshot->stats;
    case OverlayBlock::Ram:
        return &snapshot->ram;
    case OverlayBlock::RamFree:
        return &snapshot->ram_free;
    case OverlayBlock::Cpu:
        return &snapshot->cpu;
    case OverlayBlock::VramFree:
        return &snapshot->vram_free;
    case OverlayBlock::Fps:
    case OverlayBlock::Frametime:
    case OverlayBlock::Graph:
        break;
    }
    return nullptr;
}

int OverlayView::BlockHeight(OverlayBlock block, int width, double scale) const {
    switch (block) {
    case OverlayBlock::Fps:
    case OverlayBlock::Frametime: {
        // The min/max/avg line wraps in a narrow cell instead of ending in "..." (8.9 item 5).
        const QString stats =
            snapshot ? FigureStats(block == OverlayBlock::Fps ? snapshot->fps : snapshot->frametime) : QString{};
        const int stats_height = std::max(
            QFontMetrics(small_font).height(),
            QFontMetrics(small_font)
                .boundingRect(QRect(0, 0, std::max(1, width), 100000), Qt::TextWordWrap | Qt::AlignLeft, stats)
                .height());
        return QFontMetrics(title_font).height() + stats_height + static_cast<int>(std::lround(2 * scale));
    }
    case OverlayBlock::Graph:
        return static_cast<int>(std::lround(GraphHeight * scale));
    default:
        break;
    }
    const QFontMetrics metrics(line_font);
    const auto* line = LineOf(block);
    const QString text = line != nullptr && !line->text.isEmpty() ? line->text : QStringLiteral("-");
    int height = metrics.boundingRect(QRect(0, 0, std::max(1, width), 100000),
                                      Qt::TextWordWrap | Qt::AlignLeft, text)
                     .height();
    if (block == OverlayBlock::Vram) {
        height += static_cast<int>(std::lround(6 * scale));
    }
    return std::max(height, metrics.height());
}

void OverlayView::Relayout() {
    const bool has_graph =
        std::ranges::find(settings.blocks, OverlayBlock::Graph) != settings.blocks.end() &&
        std::ranges::find(hidden, OverlayBlock::Graph) == hidden.end();
    const bool docked = parentWidget() != nullptr && !parentWidget()->isWindow();

    // Docked inside a theme slot: behave as a responsive component filling the container's bounds,
    // reflowing into side-by-side / multi-column and scaling down if needed so nothing is clipped.
    if (docked && fit_width > 0 && fit_height > 0) {
        glow_margin = colors.glow ? std::min(colors.glow_radius, std::max(0, fit_height / 10)) : 0;
        const int width = std::max(80, fit_width - 2 * glow_margin);
        const int height = std::max(32, fit_height - 2 * glow_margin);
        const int pad = std::min(colors.padding, std::max(2, height / 14));
        const int gap = std::min(colors.gap, std::max(2, height / 18));
        const int inner_w = std::max(1, width - 2 * pad);
        const int avail_h = std::max(1, height - 2 * pad);

        std::vector<OverlayBlock> other_blocks;
        other_blocks.reserve(settings.blocks.size());
        for (const auto block : settings.blocks) {
            if (block != OverlayBlock::Graph &&
                std::ranges::find(hidden, block) == hidden.end()) {
                other_blocks.push_back(block);
            }
        }
        const bool use_side_graph =
            has_graph && (settings.graph_position != DesktopTheme::OverlayGraphPosition::Inline ||
                          (width >= 280 && fit_width > fit_height * 2));

        const int graph_w = !use_side_graph ? 0
                            : other_blocks.empty()
                                ? inner_w
                                : std::max(80, (inner_w - gap) * 44 / 100);
        const int metrics_w = !use_side_graph ? inner_w
                              : other_blocks.empty()
                                  ? 0
                                  : std::max(80, inner_w - gap - graph_w);

        const auto measure_rows = [&](const std::vector<DesktopTheme::OverlayRow>& layout_rows,
                                      int area_w, double scale, std::vector<int>& out_widths,
                                      std::vector<int>& out_heights) {
            out_widths.assign(layout_rows.size(), 0);
            out_heights.assign(layout_rows.size(), 0);
            int total_h = 0;
            for (std::size_t r = 0; r < layout_rows.size(); ++r) {
                const int count = static_cast<int>(layout_rows[r].cells.size());
                out_widths[r] = std::max(1, (area_w - gap * (count - 1)) / count);
                int h = 0;
                for (const auto block : layout_rows[r].cells) {
                    h = std::max(h, BlockHeight(block, out_widths[r], scale));
                }
                out_heights[r] = h;
                total_h += h + (r + 1 < layout_rows.size() ? gap : 0);
            }
            return total_h;
        };

        const std::vector<OverlayBlock>& flow_blocks =
            use_side_graph ? other_blocks : settings.blocks;
        const int min_cols = std::max(1, settings.columns);
        const int max_cols = std::clamp(metrics_w / 145, min_cols,
                                        std::max(min_cols, static_cast<int>(other_blocks.size())));

        double chosen_scale = settings.scale;
        if (std::abs(active_scale - chosen_scale) > 0.001) {
            UpdateFonts(chosen_scale);
        }
        std::vector<DesktopTheme::OverlayRow> best_rows;
        std::vector<int> cell_widths;
        std::vector<int> heights;
        int total_h = 0;
        for (int cols = min_cols; cols <= max_cols; ++cols) {
            best_rows = DesktopTheme::LayoutOverlayRows(flow_blocks, cols, hidden);
            total_h = measure_rows(best_rows, metrics_w, chosen_scale, cell_widths, heights);
            if (total_h <= avail_h) {
                break;
            }
        }
        // If inline graph still makes it overflow in a tall/narrow container, shrink or drop the graph.
        if (!use_side_graph && has_graph && total_h > avail_h) {
            const int excess = total_h - avail_h;
            for (std::size_t r = 0; r < best_rows.size(); ++r) {
                if (std::ranges::find(best_rows[r].cells, OverlayBlock::Graph) ==
                    best_rows[r].cells.end()) {
                    continue;
                }
                const int shrunk = heights[r] - excess;
                if (shrunk >= static_cast<int>(std::lround(MinGraphHeight * chosen_scale))) {
                    total_h -= (heights[r] - shrunk);
                    heights[r] = shrunk;
                } else {
                    total_h -= heights[r] + (best_rows.size() > 1 ? gap : 0);
                    heights[r] = -1;
                }
                break;
            }
        }
        // Last resort: scale fonts down proportionally so figures never clip vertically.
        if (total_h > avail_h && total_h > 0) {
            const double ratio = static_cast<double>(avail_h) / static_cast<double>(total_h);
            chosen_scale = std::max(0.55 * settings.scale, settings.scale * ratio * 0.96);
            UpdateFonts(chosen_scale);
            total_h = measure_rows(best_rows, metrics_w, chosen_scale, cell_widths, heights);
        }

        const bool graph_left = settings.graph_position != DesktopTheme::OverlayGraphPosition::Right;
        const int graph_x = glow_margin + pad + (graph_left ? 0 : metrics_w + gap);
        const int metrics_x = glow_margin + pad + (use_side_graph && graph_left ? graph_w + gap : 0);
        const int top_y = glow_margin + pad;

        std::vector<Placed> new_placed;
        if (use_side_graph) {
            new_placed.push_back(Placed{OverlayBlock::Graph, QRect(graph_x, top_y, graph_w, avail_h)});
        }
        int y = top_y + (total_h < avail_h ? (avail_h - total_h) / 2 : 0);
        bool first = true;
        for (std::size_t r = 0; r < best_rows.size(); ++r) {
            if (heights[r] < 0) {
                continue;
            }
            if (!first) {
                y += gap;
            }
            first = false;
            int x = metrics_x;
            for (const auto block : best_rows[r].cells) {
                new_placed.push_back(Placed{block, QRect(x, y, cell_widths[r], heights[r])});
                x += cell_widths[r] + gap;
            }
            y += heights[r];
        }
        rows = std::move(best_rows);
        const QRect new_panel(glow_margin, glow_margin, width, height);
        const bool moved =
            new_panel != panel ||
            !std::ranges::equal(new_placed, placed, [](const Placed& a, const Placed& b) {
                return a.block == b.block && a.rect == b.rect;
            });
        placed = std::move(new_placed);
        panel = new_panel;
        if (moved) {
            static_dirty = true;
        }
        return;
    }

    if (std::abs(active_scale - settings.scale) > 0.001) {
        UpdateFonts(settings.scale);
        static_dirty = true;
    }
    const bool side_graph =
        settings.graph_position != DesktopTheme::OverlayGraphPosition::Inline && has_graph;

    glow_margin = colors.glow ? colors.glow_radius : 0;

    if (side_graph) {
        std::vector<OverlayBlock> other_blocks;
        other_blocks.reserve(settings.blocks.size());
        for (const auto block : settings.blocks) {
            if (block != OverlayBlock::Graph) {
                other_blocks.push_back(block);
            }
        }
        const auto new_rows = DesktopTheme::LayoutOverlayRows(other_blocks, settings.columns, hidden);
        if (new_rows != rows) {
            rows = new_rows;
            row_heights.clear();
        }
        const int natural_width = static_cast<int>(std::lround(WideColumnWidth * settings.scale));
        const int width = natural_width;
        const int inner = std::max(1, width - 2 * colors.padding);
        const int graph_w = rows.empty() ? inner : std::max(80, (inner - colors.gap) * 46 / 100);
        const int metrics_w = rows.empty() ? 0 : std::max(80, inner - colors.gap - graph_w);

        row_heights.resize(rows.size(), 0);
        std::vector<int> cell_widths(rows.size(), 0);
        int metrics_h = 0;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto& cells = rows[r].cells;
            const int count = static_cast<int>(cells.size());
            cell_widths[r] = std::max(1, (metrics_w - colors.gap * (count - 1)) / count);
            int h = 0;
            for (const auto block : cells) {
                h = std::max(h, BlockHeight(block, cell_widths[r], settings.scale));
            }
            row_heights[r] = std::max(row_heights[r], h);
            metrics_h += row_heights[r] + (r + 1 < rows.size() ? colors.gap : 0);
        }
        const int min_graph_h = static_cast<int>(std::lround(MinGraphHeight * settings.scale));
        const int natural_content_h =
            std::max({metrics_h, min_graph_h, static_cast<int>(std::lround(64 * settings.scale))});
        const int content_h = natural_content_h;
        const bool graph_left = settings.graph_position == DesktopTheme::OverlayGraphPosition::Left;
        const int graph_x = glow_margin + colors.padding + (graph_left ? 0 : metrics_w + colors.gap);
        const int metrics_x = glow_margin + colors.padding + (graph_left ? graph_w + colors.gap : 0);
        const int top_y = glow_margin + colors.padding;

        std::vector<Placed> new_placed;
        new_placed.push_back(Placed{OverlayBlock::Graph, QRect(graph_x, top_y, graph_w, content_h)});
        int y = top_y;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            if (r > 0) {
                y += colors.gap;
            }
            int x = metrics_x;
            for (const auto block : rows[r].cells) {
                new_placed.push_back(Placed{block, QRect(x, y, cell_widths[r], row_heights[r])});
                x += cell_widths[r] + colors.gap;
            }
            y += row_heights[r];
        }
        const int panel_height = std::max(content_h, 0) + 2 * colors.padding;
        const QRect new_panel(glow_margin, glow_margin, width, panel_height);
        const QSize new_needed(natural_width + 2 * glow_margin,
                               natural_content_h + 2 * colors.padding + 2 * glow_margin);
        const bool moved = new_panel != panel ||
                           !std::ranges::equal(new_placed, placed, [](const Placed& a, const Placed& b) {
                               return a.block == b.block && a.rect == b.rect;
                           });
        placed = std::move(new_placed);
        panel = new_panel;
        if (moved) {
            static_dirty = true;
        }
        if (new_needed != needed) {
            needed = new_needed;
            updateGeometry();
            emit SizeHintChanged();
        }
        return;
    }

    const auto new_rows = DesktopTheme::LayoutOverlayRows(settings.blocks, settings.columns, hidden);
    if (new_rows != rows) {
        rows = new_rows;
        row_heights.clear();
    }
    const int width = static_cast<int>(
        std::lround((settings.columns >= 2 ? TwoColumnWidth : OneColumnWidth) * settings.scale));
    const int inner = std::max(1, width - 2 * colors.padding);
    row_heights.resize(rows.size(), 0);
    std::vector<int> cell_widths(rows.size(), 0);
    int natural = 0;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const auto& cells = rows[r].cells;
        const int count = static_cast<int>(cells.size());
        cell_widths[r] = (inner - colors.gap * (count - 1)) / count;
        int height = 0;
        for (const auto block : cells) {
            height = std::max(height, BlockHeight(block, cell_widths[r], settings.scale));
        }
        row_heights[r] = std::max(row_heights[r], height);
        natural += row_heights[r] + (r + 1 < rows.size() ? colors.gap : 0);
    }
    // Docked in a theme slot lower than the panel (8.9 item 5), the graph row gives up the difference,
    // and goes when less than a minimum graph would be left: the figures are never cut. The size hint
    // stays the natural one, so the fitted layout does not feed back into the slot's size.
    std::vector<int> heights = row_heights;
    const int natural_outer = natural + 2 * colors.padding + 2 * glow_margin;
    if (fit_height > 0 && fit_height < natural_outer) {
        const int excess = natural_outer - fit_height;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            if (std::ranges::find(rows[r].cells, OverlayBlock::Graph) == rows[r].cells.end()) {
                continue;
            }
            heights[r] -= excess;
            if (heights[r] < static_cast<int>(std::lround(MinGraphHeight * settings.scale))) {
                heights[r] = -1; // dropped with its gap
            }
            break;
        }
    }
    std::vector<Placed> new_placed;
    int y = glow_margin + colors.padding;
    bool first = true;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        if (heights[r] < 0) {
            continue;
        }
        if (!first) {
            y += colors.gap;
        }
        first = false;
        int x = glow_margin + colors.padding;
        for (const auto block : rows[r].cells) {
            new_placed.push_back(Placed{block, QRect(x, y, cell_widths[r], heights[r])});
            x += cell_widths[r] + colors.gap;
        }
        y += heights[r];
    }
    const int panel_height = y + colors.padding - glow_margin;
    const QRect new_panel(glow_margin, glow_margin, width, std::max(panel_height, 2 * colors.padding));
    const QSize new_needed(width + 2 * glow_margin,
                           std::max(natural + 2 * colors.padding, 2 * colors.padding) + 2 * glow_margin);
    const bool moved = new_panel != panel ||
                       !std::ranges::equal(new_placed, placed, [](const Placed& a, const Placed& b) {
                           return a.block == b.block && a.rect == b.rect;
                       });
    placed = std::move(new_placed);
    panel = new_panel;
    if (moved) {
        static_dirty = true;
    }
    if (new_needed != needed) {
        needed = new_needed;
        updateGeometry();
        emit SizeHintChanged();
    }
}

QColor OverlayView::LevelColor(OverlaySnapshot::Level level) const {
    switch (level) {
    case OverlaySnapshot::Level::Good:
        return colors.good;
    case OverlaySnapshot::Level::Warn:
        return colors.warn;
    case OverlaySnapshot::Level::Bad:
        return colors.bad;
    case OverlaySnapshot::Level::Plain:
        break;
    }
    return colors.text;
}

void OverlayView::RenderStatic(qreal dpr) {
    ++static_renders;
    static_layer = QPixmap(size() * dpr);
    static_layer.setDevicePixelRatio(dpr);
    static_layer.fill(Qt::transparent);
    QPainter painter(&static_layer);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF body = QRectF(panel).adjusted(0.5, 0.5, -0.5, -0.5);
    if (colors.glow && glow_margin > 0) {
        // Rings that fade outwards, drawn once here instead of a blur per frame.
        for (int i = glow_margin; i >= 1; --i) {
            QColor ring = *colors.glow;
            const double fade = 1.0 - static_cast<double>(i) / (glow_margin + 1);
            ring.setAlphaF(ring.alphaF() * fade * fade * 0.6);
            painter.setPen(QPen(ring, 2.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(body.adjusted(-i, -i, i, i), colors.radius + i, colors.radius + i);
        }
    }
    painter.setPen(colors.border ? QPen(*colors.border, colors.border_width) : QPen(Qt::NoPen));
    painter.setBrush(colors.background);
    painter.drawRoundedRect(body, colors.radius, colors.radius);
    for (const auto& [block, rect] : placed) {
        if (block == OverlayBlock::Fps || block == OverlayBlock::Frametime) {
            painter.setFont(title_font);
            painter.setPen(block == OverlayBlock::Fps ? colors.fps : colors.frametime);
            painter.drawText(rect, Qt::AlignLeft | Qt::AlignTop,
                             block == OverlayBlock::Fps ? tr("FPS") : tr("Frametime"));
        } else if (block == OverlayBlock::Graph) {
            painter.setPen(colors.border ? QPen(*colors.border, 1) : QPen(Qt::NoPen));
            painter.setBrush(colors.graph);
            painter.drawRect(rect);
        }
    }
    static_dirty = false;
}

void OverlayView::PaintFigure(QPainter& painter, const QRect& rect, const QString& label,
                              const OverlaySnapshot::Figure& figure) const {
    const QFontMetrics title(title_font);
    const int label_width = title.horizontalAdvance(label + QLatin1Char(' '));
    painter.setFont(value_font);
    painter.setPen(colors.text);
    painter.drawText(rect.adjusted(label_width, 0, 0, 0), Qt::AlignLeft | Qt::AlignTop, figure.value);
    painter.setFont(small_font);
    painter.setPen(colors.label);
    const QRect stats = rect.adjusted(0, title.height() + static_cast<int>(std::lround(2 * active_scale)),
                                      0, 0);
    painter.drawText(stats, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, FigureStats(figure));
}

QString OverlayView::FigureStats(const OverlaySnapshot::Figure& figure) {
    return QStringList{figure.min, figure.max, figure.avg}.join(QStringLiteral("  "));
}

void OverlayView::PaintGraph(QPainter& painter, const QRect& rect) const {
    const QFontMetrics metrics(line_font);
    const double top_value = std::max(1.0, snapshot->graph_max);
    const int axis = metrics.horizontalAdvance(QString::number(std::lround(top_value))) + 4;
    const QRectF plot = QRectF(rect).adjusted(axis + 2, 4, -4, -4);
    painter.setFont(line_font);
    QColor grid_color = colors.label;
    grid_color.setAlphaF(0.20);
    for (int tick = 0; tick <= 2; ++tick) {
        const double y = plot.bottom() - plot.height() * tick / 2.0;
        painter.setPen(grid_color);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(colors.label);
        painter.drawText(QRectF(rect.left() + 2, y - metrics.height() / 2.0, axis - 2, metrics.height()),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(std::lround(top_value * tick / 2.0)));
    }
    // Subtle vertical divisions for a telemetry-scope feel.
    grid_color.setAlphaF(0.11);
    painter.setPen(grid_color);
    for (int div = 1; div < 4; ++div) {
        const double x = plot.left() + plot.width() * div / 4.0;
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    }
    const auto& samples = snapshot->graph;
    if (samples.size() < 2) {
        return;
    }
    // The old chart's x range: at least 10 slots, filled from the left until it holds 120 samples.
    const double span = std::max<double>(9.0, static_cast<double>(samples.size() - 1));
    QPolygonF line;
    line.reserve(static_cast<qsizetype>(samples.size()));
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double value = std::clamp(samples[i] / top_value, 0.0, 1.0);
        line.append(QPointF(plot.left() + plot.width() * static_cast<double>(i) / span,
                            plot.bottom() - plot.height() * value));
    }
    // Translucent gradient fill under the waveform using the theme's FPS and frametime accents.
    QPainterPath fill_path;
    fill_path.moveTo(line.first().x(), plot.bottom());
    for (const QPointF& pt : line) {
        fill_path.lineTo(pt);
    }
    fill_path.lineTo(line.last().x(), plot.bottom());
    fill_path.closeSubpath();
    QLinearGradient fill_grad(plot.topLeft(), plot.bottomLeft());
    QColor top_fill = colors.fps;
    top_fill.setAlphaF(0.36);
    QColor mid_fill = colors.frametime;
    mid_fill.setAlphaF(0.16);
    QColor bot_fill = colors.graph;
    bot_fill.setAlphaF(0.02);
    fill_grad.setColorAt(0.0, top_fill);
    fill_grad.setColorAt(0.65, mid_fill);
    fill_grad.setColorAt(1.0, bot_fill);
    painter.fillPath(fill_path, fill_grad);

    // Soft glow halo behind the main waveform stroke.
    const double stroke = std::max(1.2, 1.9 * active_scale);
    QColor halo = colors.fps;
    halo.setAlphaF(0.28);
    painter.setPen(QPen(halo, stroke * 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(line);
    painter.setPen(QPen(colors.fps, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(line);
    // Live sample indicator dot.
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.fps);
    painter.drawEllipse(line.last(), stroke * 1.1, stroke * 1.1);
}

void OverlayView::paintEvent(QPaintEvent*) {
    const qreal dpr = devicePixelRatioF();
    if (static_dirty || static_layer.isNull() || static_layer.devicePixelRatio() != dpr ||
        static_layer.size() != size() * dpr) {
        RenderStatic(dpr);
    }
    QPainter painter(this);
    painter.drawPixmap(0, 0, static_layer);
    if (!snapshot) {
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    for (const auto& [block, rect] : placed) {
        switch (block) {
        case OverlayBlock::Fps:
            PaintFigure(painter, rect, tr("FPS"), snapshot->fps);
            break;
        case OverlayBlock::Frametime:
            PaintFigure(painter, rect, tr("Frametime"), snapshot->frametime);
            break;
        case OverlayBlock::Graph:
            PaintGraph(painter, rect);
            break;
        default: {
            const auto* line = LineOf(block);
            painter.setFont(line_font);
            painter.setPen(LevelColor(line->level));
            painter.drawText(rect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, line->text);
            if (block == OverlayBlock::Vram && snapshot->vram_fraction) {
                const double fraction = std::clamp(*snapshot->vram_fraction, 0.0, 1.0);
                const int bar = std::max(3, static_cast<int>(std::lround(5 * active_scale)));
                const QRectF track(rect.left(), rect.bottom() - bar + 1, rect.width(), bar);
                painter.setPen(Qt::NoPen);
                const int seg_step = 6;
                const int seg_w = 4;
                const int count = std::max(1, static_cast<int>(track.width()) / seg_step);
                const int lit = static_cast<int>(std::lround(fraction * count));
                QColor empty = colors.label;
                empty.setAlphaF(empty.alphaF() * 0.24);
                const QColor start_col = colors.frametime;
                const QColor end_col = LevelColor(line->level);
                for (int s = 0; s < count; ++s) {
                    const QRectF seg(track.left() + s * seg_step, track.top(), seg_w, bar);
                    if (s < lit) {
                        const double t = count > 1 ? static_cast<double>(s) / (count - 1) : 1.0;
                        QColor c(static_cast<int>(start_col.red() * (1.0 - t) + end_col.red() * t),
                                 static_cast<int>(start_col.green() * (1.0 - t) + end_col.green() * t),
                                 static_cast<int>(start_col.blue() * (1.0 - t) + end_col.blue() * t));
                        painter.setBrush(c);
                    } else {
                        painter.setBrush(empty);
                    }
                    painter.drawRect(seg);
                }
            }
            break;
        }
        }
    }
}

void OverlayView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    // A slot may give the panel a different width or height than its natural size; refit cleanly.
    if (width() != fit_width || height() != fit_height) {
        fit_width = width();
        fit_height = height();
        Relayout();
        update();
    }
}

void OverlayView::changeEvent(QEvent* event) {
    // The colors a package omits follow the window palette.
    if (event->type() == QEvent::PaletteChange) {
        colors = ResolveOverlayColors(settings.style, palette());
        static_dirty = true;
        update();
    }
    QWidget::changeEvent(event);
}
