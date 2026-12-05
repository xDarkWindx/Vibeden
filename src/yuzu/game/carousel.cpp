// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>

#include <QEasingCurve>
#include <QPainter>
#include <QScrollBar>
#include <QVariantAnimation>

#include "qt_common/config/uisettings.h"
#include "yuzu/game/game_card.h"
#include "yuzu/game/carousel.h"

namespace {

QString StripSheet(bool transparent) {
    return transparent ? QStringLiteral("GameCarousel { border: none; background: transparent; }")
                       : QStringLiteral("GameCarousel { border: none; }");
}

} // namespace

GameCarousel::GameCarousel(QWidget* parent) : QListView{parent} {
    m_gameCard = new GameCard(this);
    setItemDelegate(m_gameCard);

    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);

    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);

    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // A strip is not a framed widget: the theme's art behind it must not end at a border, and the
    // application-wide rule of the theme's style for item views (a border and a fill) must not box it.
    setFrameShape(QFrame::NoFrame);
    setStyleSheet(StripSheet(false));

    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setContextMenuPolicy(Qt::CustomContextMenu);

    setSpacing(10);
    setWordWrap(true);
    setTextElideMode(Qt::ElideRight);
    setFlow(QListView::LeftToRight);
    setWrapping(false);

    motion = new QVariantAnimation(this);
    motion->setDuration(200);
    motion->setEasingCurve(QEasingCurve::OutCubic);
    connect(motion, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        position = value.toDouble();
        viewport()->update();
    });
}

void GameCarousel::SetModel(QAbstractItemModel* model) {
    QListView::setModel(model);
    ConnectModel(model);
    UpdateIconSize();
}

void GameCarousel::ConnectModel(QAbstractItemModel* model) {
    for (const auto& connection : model_connections) {
        disconnect(connection);
    }
    model_connections.clear();
    ClearCards();
    if (model == nullptr) {
        return;
    }
    // Rows that change entry without dataChanged: the projection resets on a filter or a rebuild,
    // and a sort reorders through layoutChanged.
    const auto clear = [this] { ClearCards(); };
    model_connections = {
        connect(model, &QAbstractItemModel::modelReset, this, clear),
        connect(model, &QAbstractItemModel::layoutChanged, this, clear),
        connect(model, &QAbstractItemModel::rowsMoved, this, clear),
    };
}

void GameCarousel::SetCardStyle(const CardStyle& style) {
    m_gameCard->SetStyle(style);
    ClearCards();
    setGridSize(QSize()); // the next UpdateIconSize sets the cell size again
    UpdateIconSize();
    viewport()->update();
}

void GameCarousel::UpdateIconSize() {
    const u32 icon_size = UISettings::values.game_icon_size.GetValue();

    int heightMargin = 0;
    int widthMargin = 80;

    // TODO(crueter): get rid of this nonsense
    if (UISettings::values.show_game_name) {
        switch (icon_size) {
        case 128:
            heightMargin = 65;
            break;
        case 0:
            widthMargin = 120;
            heightMargin = 120;
            break;
        case 64:
            heightMargin = 77;
            break;
        case 32:
        case 256:
            heightMargin = 81;
            break;
        }
    } else {
        widthMargin = 24;
        heightMargin = 24;
    }

    int min_item_width = icon_size + widthMargin;
    int min_item_height = icon_size + heightMargin;
    if (m_gameCard->Style().Themed()) {
        if (m_gameCard->Style().card_size == DesktopTheme::CardSizeFit) {
            // The card fills the strip's height (less the cell's margin); its art follows.
            m_gameCard->SetFitHeight(viewport()->height() - 16, font());
        }
        const QSize content = m_gameCard->ThemedContentSize(font());
        min_item_width = content.width() + 16;
        min_item_height = content.height() + 16;
    }
    const int grid_height = std::max(min_item_height, viewport()->height());

    QSize content(min_item_width, min_item_height);
    QSize grid_size(min_item_width, grid_height);
    if (content != content_size) {
        content_size = content;
        ClearCards();
    }
    if (gridSize() != grid_size) {
        setUpdatesEnabled(false);

        setGridSize(grid_size);
        m_gameCard->setSize(grid_size, content, 0, 0);

        setUpdatesEnabled(true);
    }
}

bool GameCarousel::DepthMode() const {
    return depth.focus_anchor != 0.5 || depth.neighbor_scale < 1.0 || depth.overlap > 0.0 ||
           depth.tilt != 0.0 || depth.tilt_step != 0.0;
}

void GameCarousel::SetDepth(const Depth& next) {
    if (next == depth) {
        return;
    }
    depth = next;
    // The focused position replaces the scroll position, so the depth strip has no scrollbar to show
    // and nothing of its own to paint behind the cards: the theme's backdrop shows between and
    // around them (the flat strip keeps its scrollbar and the fill of the theme's item view rule).
    setHorizontalScrollBarPolicy(DepthMode() ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    setStyleSheet(StripSheet(DepthMode()));
    motion->stop();
    position = currentIndex().isValid() ? currentIndex().row() : 0.0;
    ClearCards();
    updateGeometries();
    viewport()->update();
}

void GameCarousel::SetReduceMotion(bool reduce) {
    reduce_motion = reduce;
    if (reduce && motion->state() == QAbstractAnimation::Running) {
        motion->stop();
        position = motion->endValue().toDouble();
        viewport()->update();
    }
}

void GameCarousel::SetSuspended(bool suspend) {
    suspended = suspend;
    if (suspend && motion->state() == QAbstractAnimation::Running) {
        motion->stop();
        position = motion->endValue().toDouble();
        viewport()->update();
    }
}

void GameCarousel::SettleOn(const QModelIndex& index) {
    if (!DepthMode() || !index.isValid()) {
        return;
    }
    motion->stop();
    position = index.row();
    viewport()->update();
}

void GameCarousel::MoveTo(double target) {
    if (reduce_motion || suspended || !isVisible()) {
        // Reduced motion, a running game or nothing on screen to animate: the final position at once.
        motion->stop();
        position = target;
        viewport()->update();
        return;
    }
    motion->stop();
    motion->setStartValue(position);
    motion->setEndValue(target);
    motion->start();
}

QSizeF GameCarousel::BaseSize() const {
    const QSize content = content_size.isEmpty() ? QSize(160, 200) : content_size;
    return {static_cast<double>(std::min(content.width(), std::max(1, viewport()->width()))),
            static_cast<double>(std::min(content.height(), std::max(1, viewport()->height())))};
}

double GameCarousel::CenterOffset(double distance) const {
    // Neighbour centres sit half the sum of their widths apart, minus `overlap` times the narrower
    // width; widths shrink by `neighborScale` per step. A fractional distance (an animation between
    // two entries) interpolates between the two whole steps around it.
    const double base = BaseSize().width();
    const double steps = std::abs(distance);
    const int whole = static_cast<int>(std::floor(steps));
    double offset = 0.0;
    double next = 0.0;
    for (int k = 1; k <= whole + 1; ++k) {
        const double previous_width = base * std::pow(depth.neighbor_scale, k - 1);
        const double width = base * std::pow(depth.neighbor_scale, k);
        const double step = (previous_width + width) / 2.0 - depth.overlap * std::min(previous_width, width);
        if (k <= whole) {
            offset += step;
        } else {
            next = step;
        }
    }
    offset += (steps - whole) * next;
    return distance < 0 ? -offset : offset;
}

GameCarousel::Geometry GameCarousel::ItemGeometry(int row) const {
    Geometry geometry;
    if (model() == nullptr || row < 0 || row >= model()->rowCount()) {
        return geometry;
    }
    geometry.distance = row - position;
    if (!DepthMode()) {
        const QRect rect = QListView::visualRect(model()->index(row, 0));
        geometry.visible = rect.isValid() && rect.intersects(viewport()->rect());
        geometry.local = QRectF(rect);
        return geometry;
    }
    const double distance = geometry.distance;
    // The active band: the configured neighbours on each side, plus the one entering while moving.
    if (std::abs(distance) >= depth.visible_neighbors + 1.0) {
        return geometry;
    }
    const QSizeF base = BaseSize();
    const double scale = std::pow(depth.neighbor_scale, std::abs(distance));
    const double center_x = depth.focus_anchor * viewport()->width() + CenterOffset(distance);
    const double center_y = viewport()->height() / 2.0;
    geometry.angle = std::clamp(depth.tilt + distance * depth.tilt_step, -MaxAngle, MaxAngle);
    QTransform transform;
    transform.translate(center_x, center_y);
    transform.rotate(geometry.angle, Qt::YAxis);
    transform.scale(scale, scale);
    if (!transform.isInvertible()) {
        return geometry; // never hit-tested nor painted: there would be no inverse to map a click
    }
    geometry.local = QRectF(-base.width() / 2.0, -base.height() / 2.0, base.width(), base.height());
    geometry.transform = transform;
    geometry.visible = transform.mapRect(geometry.local).intersects(QRectF(viewport()->rect()));
    return geometry;
}

std::vector<int> GameCarousel::PaintOrder() const {
    std::vector<int> rows;
    if (model() == nullptr) {
        return rows;
    }
    const int count = model()->rowCount();
    const int reach = DepthMode() ? depth.visible_neighbors + 1 : count;
    const int first = std::max(0, static_cast<int>(std::floor(position)) - reach);
    const int last = std::min(count - 1, static_cast<int>(std::ceil(position)) + reach);
    for (int row = first; row <= last; ++row) {
        if (ItemGeometry(row).visible) {
            rows.push_back(row);
        }
    }
    std::ranges::stable_sort(rows, [this](int a, int b) {
        const double da = std::abs(a - position);
        const double db = std::abs(b - position);
        return da != db ? da > db : a < b;
    });
    return rows;
}

QPoint GameCarousel::ProjectedCenter(const QModelIndex& index) const {
    if (!index.isValid()) {
        return {};
    }
    if (!DepthMode()) {
        return visualRect(index).center();
    }
    const auto geometry = ItemGeometry(index.row());
    return geometry.visible ? geometry.transform.map(geometry.local.center()).toPoint() : QPoint();
}

QModelIndex GameCarousel::indexAt(const QPoint& point) const {
    if (DepthMode()) {
        // The reverse of the painting order: the card on top wins where cards overlap.
        const auto order = PaintOrder();
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const auto geometry = ItemGeometry(*it);
            const QPointF local = geometry.transform.inverted().map(QPointF(point));
            if (geometry.local.contains(local)) {
                return model()->index(*it, 0);
            }
        }
        return {};
    }
    QModelIndex index = QListView::indexAt(point);
    if (!index.isValid())
        return {};
    if (m_gameCard && !m_gameCard->hitTest(point, index, this, visualRect(index)))
        return {};
    return index;
}

QRect GameCarousel::visualRect(const QModelIndex& index) const {
    if (!DepthMode() || !index.isValid()) {
        return QListView::visualRect(index);
    }
    const auto geometry = ItemGeometry(index.row());
    return geometry.visible ? geometry.transform.mapRect(geometry.local).toAlignedRect() : QRect();
}

void GameCarousel::scrollTo(const QModelIndex& index, ScrollHint hint) {
    if (!DepthMode()) {
        QListView::scrollTo(index, hint);
        return;
    }
    if (index.isValid()) {
        MoveTo(index.row());
    }
}

QModelIndex GameCarousel::moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) {
    if (!DepthMode()) {
        return QListView::moveCursor(action, modifiers);
    }
    if (model() == nullptr || model()->rowCount() == 0) {
        return {};
    }
    const int count = model()->rowCount();
    int row = currentIndex().isValid() ? currentIndex().row()
                                       : static_cast<int>(std::lround(position));
    const int page = std::max(1, depth.visible_neighbors);
    switch (action) {
    case MoveLeft:
    case MovePrevious:
        --row;
        break;
    case MoveRight:
    case MoveNext:
        ++row;
        break;
    case MoveHome:
        row = 0;
        break;
    case MoveEnd:
        row = count - 1;
        break;
    case MovePageUp:
        row -= page;
        break;
    case MovePageDown:
        row += page;
        break;
    case MoveUp:
    case MoveDown:
        break; // one row of entries: up and down stay
    }
    return model()->index(std::clamp(row, 0, count - 1), 0);
}

void GameCarousel::setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags flags) {
    if (!DepthMode()) {
        QListView::setSelection(rect, flags);
        return;
    }
    const auto index = indexAt(rect.center());
    if (index.isValid()) {
        selectionModel()->select(index, flags);
    } else if (flags & QItemSelectionModel::Clear) {
        selectionModel()->clearSelection();
    }
}

QRegion GameCarousel::visualRegionForSelection(const QItemSelection& selection) const {
    if (!DepthMode()) {
        return QListView::visualRegionForSelection(selection);
    }
    QRegion region;
    for (const auto& index : selection.indexes()) {
        region += visualRect(index);
    }
    return region;
}

void GameCarousel::updateGeometries() {
    QListView::updateGeometries();
    if (DepthMode()) {
        // The focused position replaces the scroll position: nothing to scroll.
        horizontalScrollBar()->setRange(0, 0);
        verticalScrollBar()->setRange(0, 0);
    }
}

int GameCarousel::horizontalOffset() const {
    return DepthMode() ? 0 : QListView::horizontalOffset();
}

void GameCarousel::dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right,
                               const QList<int>& roles) {
    // New art (or any change of an entry) invalidates its rendered card.
    for (int row = top_left.row(); row <= bottom_right.row(); ++row) {
        if (const auto it = cards.find(row); it != cards.end()) {
            cache_bytes -= it->second.pixmap.width() * it->second.pixmap.height() * 4LL;
            cards.erase(it);
        }
    }
    QListView::dataChanged(top_left, bottom_right, roles);
}

void GameCarousel::rowsInserted(const QModelIndex& parent, int start, int end) {
    ClearCards(); // every row after `start` now holds another entry
    QListView::rowsInserted(parent, start, end);
}

void GameCarousel::rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) {
    ClearCards();
    QListView::rowsAboutToBeRemoved(parent, start, end);
}

void GameCarousel::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange ||
        event->type() == QEvent::FontChange) {
        ClearCards();
    }
    QListView::changeEvent(event);
}

void GameCarousel::ClearCards() {
    cards.clear();
    cache_bytes = 0;
}

QPixmap GameCarousel::CardPixmap(int row, QSize size, bool selected) const {
    const qreal dpr = devicePixelRatioF();
    const QSize physical(std::max(1, qRound(size.width() * dpr)),
                         std::max(1, qRound(size.height() * dpr)));
    if (const auto it = cards.find(row);
        it != cards.end() && it->second.selected == selected && it->second.pixmap.size() == physical &&
        it->second.pixmap.devicePixelRatio() == dpr) {
        return it->second.pixmap;
    }
    ++card_renders;
    QPixmap pixmap(physical);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    {
        QPainter painter(&pixmap);
        QStyleOptionViewItem option;
        initViewItemOption(&option);
        option.rect = QRect(QPoint(0, 0), size);
        option.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
        if (selected) {
            option.state |= QStyle::State_Selected;
        }
        itemDelegate()->paint(&painter, option, model()->index(row, 0));
    }
    const qint64 bytes = static_cast<qint64>(physical.width()) * physical.height() * 4;
    if (const auto it = cards.find(row); it != cards.end()) {
        cache_bytes -= it->second.pixmap.width() * it->second.pixmap.height() * 4LL;
        cards.erase(it);
    }
    if (cache_bytes + bytes <= MaxCacheBytes) {
        cards.emplace(row, CachedCard{pixmap, selected});
        cache_bytes += bytes;
    }
    return pixmap;
}

void GameCarousel::paintEvent(QPaintEvent* event) {
    if (!DepthMode()) {
        QListView::paintEvent(event);
        return;
    }
    const auto order = PaintOrder();
    // The cache holds the active band only: entries that left it are dropped.
    for (auto it = cards.begin(); it != cards.end();) {
        if (std::ranges::find(order, it->first) == order.end()) {
            cache_bytes -= it->second.pixmap.width() * it->second.pixmap.height() * 4LL;
            it = cards.erase(it);
        } else {
            ++it;
        }
    }
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (const int row : order) {
        const auto geometry = ItemGeometry(row);
        const bool selected = selectionModel() != nullptr &&
                              selectionModel()->isSelected(model()->index(row, 0));
        const QPixmap card = CardPixmap(row, geometry.local.size().toSize(), selected);
        painter.setTransform(geometry.transform);
        painter.drawPixmap(geometry.local, card, QRectF(QPointF(0, 0), QSizeF(card.size())));
    }
}
