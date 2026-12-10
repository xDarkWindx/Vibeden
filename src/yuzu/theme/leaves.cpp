// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/leaves.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QLinearGradient>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardItemModel>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidgetAction>

#include "common/logging.h"
#include "yuzu/game/game_list_projection.h"
#include "yuzu/theme/controller_router.h"
#include "yuzu/theme/look.h"
#include "yuzu/theme/media_provider.h"
#include "yuzu/theme/setting_registry.h"

namespace DesktopTheme {
namespace {

// What an enum control holds (8.22 items 3 and 5): the entry's options, then the current value as an
// item that cannot be picked when it is not one of them.
struct ShownOption {
    int value;
    QString text;
    bool enabled;
};

std::vector<ShownOption> ShownOptions(const SettingEntry& entry, int value) {
    std::vector<ShownOption> shown;
    shown.reserve(entry.options.size() + 1);
    for (const auto& option : entry.options) {
        shown.push_back({option.value, option.text, true});
    }
    if (!SettingRegistry::HasOption(entry, value)) {
        shown.push_back({value, SettingRegistry::OutsideText(entry, value), false});
    }
    return shown;
}

QString FieldText(const EntrySnapshot& entry, const std::string& field) {
    if (field == "gameCount") {
        // The library's count, with or without a selected game.
        return entry.shown_games == 1
                   ? QCoreApplication::translate("DesktopTheme", "1 game")
                   : QCoreApplication::translate("DesktopTheme", "%1 games").arg(entry.shown_games);
    }
    if (!entry.valid) {
        return {};
    }
    if (field == "platform") {
        switch (PlatformOfProgram(entry.program_id)) {
        case LibraryPlatform::Switch2:
            return QCoreApplication::translate("DesktopTheme", "Switch 2");
        case LibraryPlatform::Switch1:
            return QCoreApplication::translate("DesktopTheme", "Switch 1");
        case LibraryPlatform::All:
            break;
        }
        return {};
    }
    if (field == "title") {
        return entry.title;
    }
    if (field == "description") {
        return entry.description;
    }
    if (field == "playTime") {
        return entry.play_time_text;
    }
    if (field == "programId") {
        // ID zero is "no ID": the field collapses instead of showing sixteen zeros.
        return entry.program_id == 0
                   ? QString{}
                   : QStringLiteral("%1").arg(entry.program_id, 16, 16, QLatin1Char('0')).toUpper();
    }
    if (field == "fileType") {
        return entry.file_type;
    }
    if (field == "size") {
        return entry.size_text;
    }
    if (field == "ordinal") {
        return entry.ordinal > 0 ? QString::number(entry.ordinal) : QString{};
    }
    // The local metadata texts (8.16): empty when no enabled source had them, so the node collapses.
    if (field == "developer") {
        return entry.developer;
    }
    if (field == "publisher") {
        return entry.publisher;
    }
    if (field == "genre") {
        return entry.genre;
    }
    if (field == "releaseDate") {
        return entry.release_date;
    }
    if (field == "players") {
        return entry.players;
    }
    if (field == "rating") {
        return entry.rating;
    }
    // The reader accepts only the fields above; a new one must be added here and to the reader.
    return {};
}

int Offset(Align align, int space) {
    switch (align) {
    case Align::Start:
        return 0;
    case Align::End:
        return space;
    case Align::Center:
        break;
    }
    return space / 2;
}

// Wraps plain text across lines and appends an ellipsis on the last visible line when clipped vertically.
class ElidedLabel final : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent* event) override {
        const QString content = text();
        if (content.isEmpty() || !wordWrap()) {
            QLabel::paintEvent(event);
            return;
        }
        const QRect area = contentsRect();
        if (area.width() <= 0 || area.height() <= 0) {
            return;
        }
        QPainter painter(this);
        painter.setFont(font());
        painter.setPen(palette().color(foregroundRole()));
        const QFontMetrics metrics = painter.fontMetrics();
        const int line_h = std::max(1, metrics.lineSpacing());
        QTextLayout layout(content, font());
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(opt);
        layout.beginLayout();
        qreal y = area.top();
        while (true) {
            QTextLine line = layout.createLine();
            if (!line.isValid()) {
                break;
            }
            line.setLineWidth(area.width());
            const qreal next_y = y + line_h;
            if (next_y + line_h <= area.bottom() + 1) {
                line.draw(&painter, QPointF(area.left(), y));
                y = next_y;
            } else {
                const QString tail = content.mid(line.textStart());
                const QString elided = metrics.elidedText(tail, Qt::ElideRight, area.width());
                painter.drawText(QPointF(area.left(), y + metrics.ascent()), elided);
                break;
            }
        }
        layout.endLayout();
    }
};

} // namespace

TextLeaf::TextLeaf(std::string field_, bool node_visible_, QWidget* parent)
    : SizedWidget(parent), field(std::move(field_)), node_visible(node_visible_) {
    // A row so an 8.18 icon can sit left of the text; with only the label it lays out as before.
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    label = field == "description" ? static_cast<QLabel*>(new ElidedLabel(this)) : new QLabel(this);
    label->setObjectName(QStringLiteral("themeText"));
    label->setWordWrap(field == "description" || field == "title");
    label->setTextFormat(Qt::PlainText);
    layout->addWidget(label);
    // Text over art is decoration: the click and the focus belong to what is under it.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setProperty("themeField", QString::fromStdString(field));
    setVisible(false); // shown by the first entry that has the field
}

void TextLeaf::ApplyLook(const QString& family, int point_size, std::optional<QColor> color,
                         std::optional<TextAlign> align, std::optional<Align> vertical) {
    // In the label's own sheet: the library layer's sheet names its font family for every widget
    // below its root (style_apply.cpp), and a widget's own sheet is the one that beats it; the color
    // goes there too, since a sheet change resets a palette set on the widget.
    QString sheet;
    if (!family.isEmpty()) {
        QString quoted = family;
        quoted.remove(QLatin1Char('"')).remove(QLatin1Char('\\'));
        sheet += QStringLiteral(" font-family: \"%1\";").arg(quoted);
    }
    if (point_size > 0) {
        sheet += QStringLiteral(" font-size: %1pt;").arg(point_size);
    }
    if (color) {
        sheet += QStringLiteral(" color: rgba(%1, %2, %3, %4);")
                     .arg(color->red())
                     .arg(color->green())
                     .arg(color->blue())
                     .arg(color->alpha());
    }
    if (!sheet.isEmpty()) {
        label->setStyleSheet(QStringLiteral("QLabel {%1 }").arg(sheet));
    }
    if (align || vertical) {
        const auto horizontal_align = align.value_or(TextAlign::Left);
        const Qt::Alignment horizontal = horizontal_align == TextAlign::Center ? Qt::AlignHCenter
                                         : horizontal_align == TextAlign::Right ? Qt::AlignRight
                                                                                : Qt::AlignLeft;
        const auto vertical_align = vertical.value_or(Align::Center);
        const Qt::Alignment in_box = vertical_align == Align::Start ? Qt::AlignTop
                                     : vertical_align == Align::End ? Qt::AlignBottom
                                                                    : Qt::AlignVCenter;
        label->setAlignment(horizontal | in_box);
    }
}

QString TextLeaf::Text() const {
    return label->text();
}

QString StarText(double value, int count, const std::array<QString, 3>& glyphs) {
    const bool halves = !glyphs[1].isEmpty();
    // In half steps: whole stars round to an even number of halves.
    const double scaled = std::clamp(value, 0.0, 1.0) * count * (halves ? 2.0 : 1.0);
    const long steps = std::lround(scaled);
    const long full = halves ? steps / 2 : steps;
    const bool half = halves && steps % 2 != 0;
    QString text;
    for (long i = 0; i < count; ++i) {
        text += i < full ? glyphs[0] : (i == full && half) ? glyphs[1] : glyphs[2];
    }
    return text;
}

QString DurationText(u64 seconds) {
    if (seconds == 0) {
        return {};
    }
    if (seconds >= 3600) {
        return QCoreApplication::translate("DesktopTheme", "%1h %2m")
            .arg(seconds / 3600)
            .arg(seconds / 60 % 60);
    }
    return QCoreApplication::translate("DesktopTheme", "%1m").arg(std::max<u64>(1, seconds / 60));
}

void TextLeaf::ApplyFormat(const Node& node) {
    stars = node.stars;
    duration = node.duration;
    suffix = QString::fromStdString(node.suffix);
    fallback = QString::fromStdString(node.fallback);
    literal = QString::fromStdString(node.literal);
    star_count = node.star_count;
    for (std::size_t i = 0; i < star_glyphs.size(); ++i) {
        star_glyphs[i] = QString::fromStdString(node.star_glyphs[i]);
    }
    prefix = QString::fromStdString(node.prefix);
}

void TextLeaf::SetIcon(const QImage& image) {
    if (image.isNull()) {
        return; // LookImage already noted the missing or undecodable file
    }
    if (icon_label == nullptr) {
        icon_label = new QLabel(this);
        icon_label->setObjectName(QStringLiteral("themeTextIcon"));
        icon_label->setAttribute(Qt::WA_TransparentForMouseEvents);
        static_cast<QHBoxLayout*>(layout())->insertWidget(0, icon_label, 0, Qt::AlignVCenter);
        static_cast<QHBoxLayout*>(layout())->setSpacing(6);
    }
    // The line height of the label's own font, its look's sheet included.
    label->ensurePolished();
    const int line = std::max(1, label->fontMetrics().height());
    const qreal ratio = devicePixelRatioF();
    QPixmap pixmap = QPixmap::fromImage(image.scaledToHeight(
        static_cast<int>(std::lround(line * ratio)), Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(ratio);
    icon_label->setPixmap(pixmap);
    icon_label->setFixedSize(pixmap.deviceIndependentSize().toSize());
}

void TextLeaf::Update(const EntrySnapshot& entry) {
    QString text;
    if (!literal.isEmpty()) {
        text = literal;
    } else if (stars) {
        // The number, never the "x/5" text: nothing is reparsed (8.18-B1).
        if (entry.valid && entry.rating_value) {
            text = StarText(*entry.rating_value, star_count, star_glyphs);
        }
    } else if (duration) {
        text = entry.valid ? DurationText(entry.play_seconds) : QString{};
    } else {
        text = FieldText(entry, field);
    }
    if (!text.isEmpty()) {
        text = prefix + text + suffix;
    } else if (entry.valid && !fallback.isEmpty()) {
        // A selected game without the field ("Not played yet"): the fallback, without prefix or suffix.
        text = fallback;
    }
    label->setText(text);
    // An empty field collapses with its spacing (a missing synopsis, an entry without an ID).
    setVisible(node_visible && !text.isEmpty());
}

ImageLeaf::ImageLeaf(const Node& node, const LeafContext& context_, QWidget* parent)
    : SizedWidget(parent), sources(node.sources), fit(node.fit), align(node.align),
      effects(node.effects), radius(node.radius), opacity(node.opacity),
      transition_ms(node.transition_ms), node_visible(node.visible), context(context_) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if (transition_ms > 0) {
        fade = new QVariantAnimation(this);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setDuration(transition_ms);
        connect(fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
        connect(fade, &QVariantAnimation::finished, this, [this] {
            previous = QPixmap();
            update();
        });
    }
}

void ImageLeaf::Clear() {
    if (context.media != nullptr) {
        context.media->CancelSlot(this, u"image");
    }
    if (fade != nullptr && !pixmap.isNull()) {
        // Kept until the next entry's art has faded in over it.
        previous = pixmap;
        fade->stop();
    } else if (fade == nullptr) {
        previous = QPixmap();
    }
    pixmap = QPixmap();
    accent.reset();
    requested_size = {};
    requested_dpr = 0;
    ApplyAccent();
    update();
}

void ImageLeaf::Update(const EntrySnapshot& next) {
    const bool same = entry.SameEntry(next);
    entry = next;
    if (!entry.valid) {
        Clear();
        return;
    }
    if (same && !pixmap.isNull()) {
        return; // only the texts or the position changed: the art is the same
    }
    if (!same) {
        // Never show one entry's art under another's title while the new decode runs.
        Clear();
    }
    Request();
}

void ImageLeaf::Request() {
    if (!entry.valid || context.media == nullptr) {
        return;
    }
    // A hidden leaf (a folded panel, a variant without art) asks for nothing; showing it asks. A leaf
    // it hid itself for want of art asks while its parent shows, at the size it had (a hidden widget
    // keeps its geometry).
    const bool showing = collapsed ? node_visible && parentWidget() != nullptr && parentWidget()->isVisible()
                                   : isVisible();
    const QSize box = size();
    if (!showing || box.isEmpty()) {
        return;
    }
    // A running game suspends the provider: ask nothing now, the library re-publishes the entry
    // when it resumes.
    if (context.media->IsSuspended()) {
        return;
    }
    const qreal dpr = devicePixelRatioF();
    // A new provider generation (suspend, new media root) dropped what was in flight: ask again.
    if (requested_size == box && requested_dpr == dpr &&
        requested_generation == context.media->Generation()) {
        return;
    }
    requested_size = box;
    requested_dpr = dpr;
    requested_generation = context.media->Generation();
    MediaRequest request;
    request.receiver = this;
    request.slot_id = QStringLiteral("image");
    request.program_id = entry.program_id;
    request.custom_icon_path = entry.icon_path;
    request.scraped_icon_path = entry.scraped_icon_path;
    request.encoded_icon_bytes = entry.icon_bytes;
    request.sources = sources;
    request.package_resources = context.resources;
    request.logical_width = box.width();
    request.logical_height = box.height();
    request.dpr = dpr;
    request.fit = fit;
    request.effects = effects;
    request.wants_accent = context.accent_from_cover;
    request.text_color = context.text;
    request.fallback_accent = context.accent;
    request.callback = [this](const MediaResult& result) {
        const bool replaced = result.pixmap.cacheKey() != pixmap.cacheKey();
        pixmap = result.pixmap;
        if (fade != nullptr && replaced && !previous.isNull()) {
            fade->stop();
            fade->start();
        }
        accent = result.accent;
        // None of the sources exists for this entry: no blank box where the art would be.
        SetCollapsed(pixmap.isNull());
        ApplyAccent();
        update();
    };
    ++requests;
    context.media->Request(std::move(request));
}

void ImageLeaf::SetCollapsed(bool collapse) {
    if (collapse == collapsed) {
        return;
    }
    collapsed = collapse;
    setVisible(!collapse && !suppressed && node_visible);
    emit PresenceChanged(!collapse);
}

void ImageLeaf::SetSuppressed(bool suppress) {
    suppressed = suppress;
    setVisible(!collapsed && !suppressed && node_visible);
}

void ImageLeaf::ApplyAccent() {
    if (!context.accent_from_cover) {
        return;
    }
    // The accent is local: the details panel that holds the image, else the image's own parent.
    QWidget* scope = parentWidget();
    for (QWidget* up = parentWidget(); up != nullptr; up = up->parentWidget()) {
        if (up->property("themeDetails").toBool()) {
            scope = up;
            break;
        }
    }
    if (scope == nullptr) {
        return;
    }
    const QColor color = accent.value_or(context.accent);
    QPalette palette = scope->palette();
    palette.setColor(QPalette::Highlight, color);
    palette.setColor(QPalette::Button, color);
    scope->setPalette(palette);
    scope->setProperty("themeAccent", color.isValid() ? color.name() : QString{});
}

void ImageLeaf::paintEvent(QPaintEvent*) {
    if (pixmap.isNull() && previous.isNull()) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const bool fading = fade != nullptr && fade->state() == QAbstractAnimation::Running;
    const double t = fading ? fade->currentValue().toDouble() : 1.0;
    if (!previous.isNull() && (fading || pixmap.isNull())) {
        painter.setOpacity(opacity * (1.0 - t));
        DrawArt(painter, previous);
    }
    if (!pixmap.isNull()) {
        painter.setOpacity(opacity * t);
        DrawArt(painter, pixmap);
    }
}

void ImageLeaf::DrawArt(QPainter& painter, const QPixmap& art) const {
    painter.save();
    const QSizeF logical = art.deviceIndependentSize();
    QSizeF target = logical;
    if (target.width() > width() || target.height() > height()) {
        target.scale(size(), Qt::KeepAspectRatio);
    }
    const int x = Offset(align[0], width() - static_cast<int>(std::lround(target.width())));
    const int y = Offset(align[1], height() - static_cast<int>(std::lround(target.height())));
    const QRectF drawn(QPointF(x, y), target);
    if (radius > 0) {
        // The corners of the picture as drawn (its fit, not the leaf's box).
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath corners;
        corners.addRoundedRect(drawn, radius, radius);
        painter.setClipPath(corners);
    }
    painter.drawPixmap(drawn, art, QRectF(QPointF(0, 0), art.size()));
    painter.restore();
}

GradientLeaf::GradientLeaf(const Node& node, QWidget* parent)
    : SizedWidget(parent), vertical(node.gradient_vertical), dither(node.dither) {
    for (const auto& [at, color] : node.gradient_stops) {
        stops.emplace_back(at, LookColor(color).value_or(QColor(Qt::transparent)));
    }
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GradientLeaf::paintEvent(QPaintEvent*) {
    const qreal ratio = devicePixelRatioF();
    const QSize pixels(std::max(1, static_cast<int>(std::ceil(width() * ratio))),
                       std::max(1, static_cast<int>(std::ceil(height() * ratio))));
    if (cache.size() != pixels || cache.devicePixelRatio() != ratio) {
        cache = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        cache.fill(Qt::transparent);
        QPainter fill(&cache);
        QLinearGradient ramp(0, 0, vertical ? 0 : pixels.width(), vertical ? pixels.height() : 0);
        for (const auto& [at, color] : stops) {
            ramp.setColorAt(at, color);
        }
        fill.fillRect(cache.rect(), ramp);
        fill.end();
        if (dither) {
            // One step of noise (+-1 of 255) per channel breaks the 8-bit bands of a wide dark ramp;
            // a fixed seed keeps the pattern still between repaints.
            std::uint32_t seed = 0x9e3779b9u;
            for (int y = 0; y < cache.height(); ++y) {
                auto* line = reinterpret_cast<QRgb*>(cache.scanLine(y));
                for (int x = 0; x < cache.width(); ++x) {
                    seed ^= seed << 13;
                    seed ^= seed >> 17;
                    seed ^= seed << 5;
                    const int alpha = qAlpha(line[x]);
                    if (alpha == 0) {
                        continue;
                    }
                    const int step = static_cast<int>(seed % 3) - 1;
                    const auto clamp = [alpha](int v) { return std::clamp(v, 0, alpha); };
                    line[x] = qRgba(clamp(qRed(line[x]) + step), clamp(qGreen(line[x]) + step),
                                    clamp(qBlue(line[x]) + step), alpha);
                }
            }
        }
        cache.setDevicePixelRatio(ratio);
    }
    QPainter painter(this);
    painter.drawImage(QPointF(0, 0), cache);
}

void ImageLeaf::resizeEvent(QResizeEvent* event) {
    SizedWidget::resizeEvent(event);
    if (!entry.valid || request_queued) {
        return;
    }
    // A drag resizes many times per frame: ask once, from the loop, for the size it ends on.
    request_queued = true;
    QTimer::singleShot(0, this, [this] {
        request_queued = false;
        Request();
    });
}

void ImageLeaf::showEvent(QShowEvent* event) {
    SizedWidget::showEvent(event);
    Request();
}

HintsBar::HintsBar(QWidget* parent) : SizedWidget(parent) {
    row = new QHBoxLayout(this);
    row->setContentsMargins(8, 4, 8, 4);
    row->setSpacing(16);
    row->addStretch(1);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // The focus moves between regions: the available actions move with it.
    connect(qApp, &QApplication::focusChanged, this, [this] { Schedule(); });
}

void HintsBar::SetRouter(ControllerRouter* router_) {
    if (router) {
        disconnect(router, nullptr, this, nullptr);
    }
    router = router_;
    if (router) {
        connect(router, &ControllerRouter::MappingChanged, this, [this] { Schedule(); });
    }
    Refresh();
}

void HintsBar::Schedule() {
    if (scheduled) {
        return;
    }
    scheduled = true;
    QTimer::singleShot(0, this, [this] {
        scheduled = false;
        Refresh();
    });
}

void HintsBar::Refresh() {
    ++refreshes;
    const auto hints = router ? router->ActiveHints(QApplication::focusWidget())
                              : std::vector<ControllerRouter::Hint>{};
    // Reuse the labels; only their count and texts change.
    while (labels.size() > hints.size()) {
        delete labels.back();
        labels.pop_back();
    }
    while (labels.size() < hints.size()) {
        auto* label = new QLabel(this);
        label->setObjectName(QStringLiteral("themeHint"));
        label->setTextFormat(Qt::PlainText);
        row->insertWidget(static_cast<int>(labels.size()), label);
        labels.push_back(label);
    }
    for (std::size_t i = 0; i < hints.size(); ++i) {
        labels[i]->setText(hints[i].button_label + QStringLiteral("  ") + hints[i].action);
    }
}

QStringList HintsBar::Texts() const {
    QStringList texts;
    for (const auto* label : labels) {
        texts.push_back(label->text());
    }
    return texts;
}

void HintsBar::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Schedule();
    }
    SizedWidget::changeEvent(event);
}

SettingLeaf::SettingLeaf(std::string key_, SettingRegistry& registry_, QWidget* parent)
    : SizedWidget(parent), key(std::move(key_)), registry(&registry_) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    label = new QLabel(this);
    layout->addWidget(label);
    const auto* entry = registry_.Find(key);
    if (entry != nullptr && FindSettingId(key)->type == SettingType::Enum) {
        combo = new QComboBox(this);
        combo->setObjectName(QStringLiteral("settingCombo"));
        layout->addWidget(combo, 1);
        // activated, not currentIndexChanged: only the player's pick, never a programmatic one.
        connect(combo, &QComboBox::activated, this, [this](int index) {
            if (registry && index >= 0) {
                registry->Write(key, combo->itemData(index).toInt());
            }
        });
    } else if (entry != nullptr) {
        slider = new QSlider(Qt::Horizontal, this);
        slider->setObjectName(QStringLiteral("settingSlider"));
        slider->setRange(entry->minimum, entry->maximum);
        slider->setSingleStep(entry->step);
        slider->setPageStep(entry->page_step);
        value_label = new QLabel(this);
        layout->addWidget(slider, 1);
        layout->addWidget(value_label);
        // Sync blocks the slider's signals, so this only runs for the player's drag, key or click. A
        // drag writes at each step, as the native slider does, and logs once when released.
        connect(slider, &QSlider::valueChanged, this, [this](int value) {
            if (registry) {
                registry->Write(key, value,
                                slider->isSliderDown() ? SettingRegistry::Trail::AtGestureEnd
                                                       : SettingRegistry::Trail::Now);
            }
        });
        connect(slider, &QSlider::sliderReleased, this, [this] {
            if (registry) {
                registry->EndGesture(key);
            }
        });
    }
    label->setBuddy(combo != nullptr ? static_cast<QWidget*>(combo) : slider);
    connect(&registry_, &SettingRegistry::Changed, this, [this](const QString& id) {
        if (id.toStdString() == key) {
            Sync();
        }
    });
    Sync();
}

SettingLeaf::~SettingLeaf() {
    if (registry) {
        registry->EndGesture(key);
    }
}

void SettingLeaf::ApplyLook(const QFont& font, std::optional<QColor> color) {
    // On each label: under an application style sheet a parent's font does not reach its children.
    for (QLabel* text : {label, value_label}) {
        if (text == nullptr) {
            continue;
        }
        text->setFont(font);
        if (color) {
            QPalette colors = text->palette();
            colors.setColor(QPalette::WindowText, *color);
            text->setPalette(colors);
        }
    }
}

void SettingLeaf::Sync() {
    const auto* entry = registry ? registry->Find(key) : nullptr;
    if (entry == nullptr) {
        return;
    }
    label->setText(SettingRegistry::ScopedLabel(*entry));
    setToolTip(entry->available ? QString{} : entry->reason);
    const int value = entry->read();
    if (combo != nullptr) {
        const QSignalBlocker blocker(combo);
        const auto shown = ShownOptions(*entry, value);
        bool same = combo->count() == static_cast<int>(shown.size());
        for (int i = 0; same && i < combo->count(); ++i) {
            const auto& option = shown[static_cast<std::size_t>(i)];
            same = combo->itemData(i).toInt() == option.value && combo->itemText(i) == option.text;
        }
        // Rebuilt only on a new list: the player's pick reaches here through Changed while the combo
        // is still emitting activated.
        if (!same) {
            combo->clear();
            auto* items = qobject_cast<QStandardItemModel*>(combo->model());
            for (const auto& option : shown) {
                combo->addItem(option.text, option.value);
                if (option.enabled) {
                    continue;
                }
                if (items != nullptr) {
                    items->item(combo->count() - 1)->setEnabled(false);
                } else {
                    LOG_ERROR(Frontend, "Theme setting '{}': the combo cannot turn off an item", key);
                }
            }
        }
        combo->setCurrentIndex(combo->findData(value));
        combo->setEnabled(entry->available);
    }
    if (slider != nullptr) {
        const QSignalBlocker blocker(slider);
        slider->setValue(value);
        slider->setEnabled(entry->available);
        value_label->setText(QString::number(value));
    }
}

void FillSettingsMenu(QMenu& menu, const std::vector<std::string>& keys, SettingRegistry& registry) {
    // Each refresh reads the values, the scope, the options and the availability again; run when the
    // menu opens and on a change.
    std::vector<std::function<void()>> refreshes;
    std::vector<std::string> ranges;
    menu.setToolTipsVisible(true); // an unavailable item says why
    for (const auto& key : keys) {
        const auto* entry = registry.Find(key);
        if (entry == nullptr) {
            continue;
        }
        if (FindSettingId(key)->type == SettingType::Enum) {
            auto* submenu = menu.addMenu(entry->label);
            submenu->setObjectName(QString::fromStdString(key));
            auto* group = new QActionGroup(submenu);
            group->setExclusive(true);
            refreshes.push_back([submenu, group, entry, key, target = QPointer<SettingRegistry>(&registry)] {
                submenu->setTitle(SettingRegistry::ScopedLabel(*entry));
                submenu->setEnabled(entry->available);
                submenu->menuAction()->setToolTip(entry->available ? QString{} : entry->reason);
                const int value = entry->read();
                const auto shown = ShownOptions(*entry, value);
                auto actions = submenu->actions();
                bool same = actions.size() == static_cast<qsizetype>(shown.size());
                for (qsizetype i = 0; same && i < actions.size(); ++i) {
                    const auto& option = shown[static_cast<std::size_t>(i)];
                    same = actions[i]->data().toInt() == option.value && actions[i]->text() == option.text;
                }
                if (!same) {
                    // Deleted later: the pick that led here may still be running in one of them.
                    for (auto* old : actions) {
                        group->removeAction(old);
                        submenu->removeAction(old);
                        old->deleteLater();
                    }
                    for (const auto& option : shown) {
                        auto* action = submenu->addAction(option.text);
                        action->setCheckable(true);
                        action->setData(option.value);
                        action->setEnabled(option.enabled);
                        group->addAction(action);
                        if (!option.enabled) {
                            continue; // the value this device lacks: shown, never written
                        }
                        // triggered comes only from the player's pick; setChecked below does not emit it.
                        QObject::connect(action, &QAction::triggered, action, [target, key, picked = option.value] {
                            if (target) {
                                target->Write(key, picked);
                            }
                        });
                    }
                    actions = submenu->actions();
                }
                for (auto* action : actions) {
                    const QSignalBlocker blocker(action);
                    action->setChecked(action->data().toInt() == value);
                }
            });
            continue;
        }
        auto* holder = new QWidget(&menu);
        auto* row = new QHBoxLayout(holder);
        auto* text = new QLabel(holder);
        auto* slider = new QSlider(Qt::Horizontal, holder);
        slider->setObjectName(QString::fromStdString(key));
        slider->setRange(entry->minimum, entry->maximum);
        slider->setSingleStep(entry->step);
        slider->setPageStep(entry->page_step);
        slider->setMinimumWidth(120);
        auto* value_text = new QLabel(holder);
        row->addWidget(text);
        row->addWidget(slider, 1);
        row->addWidget(value_text);
        auto* action = new QWidgetAction(&menu);
        action->setDefaultWidget(holder);
        menu.addAction(action);
        // Each step writes, as the native slider does; the trail line waits for the release or the
        // menu closing, with the final value.
        QObject::connect(slider, &QSlider::valueChanged, slider,
                         [target = QPointer<SettingRegistry>(&registry), key, value_text](int value) {
                             value_text->setText(QString::number(value));
                             if (target) {
                                 target->Write(key, value, SettingRegistry::Trail::AtGestureEnd);
                             }
                         });
        QObject::connect(slider, &QSlider::sliderReleased, slider,
                         [target = QPointer<SettingRegistry>(&registry), key] {
                             if (target) {
                                 target->EndGesture(key);
                             }
                         });
        ranges.push_back(key);
        refreshes.push_back([holder, text, slider, value_text, entry] {
            text->setText(SettingRegistry::ScopedLabel(*entry));
            holder->setEnabled(entry->available);
            holder->setToolTip(entry->available ? QString{} : entry->reason);
            const int value = entry->read();
            const QSignalBlocker blocker(slider);
            slider->setValue(value);
            value_text->setText(QString::number(value));
        });
    }
    const auto refresh_all = [refreshes] {
        for (const auto& refresh : refreshes) {
            refresh();
        }
    };
    refresh_all();
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, refresh_all);
    QObject::connect(&registry, &SettingRegistry::Changed, &menu, refresh_all);
    QObject::connect(&menu, &QMenu::aboutToHide, &menu,
                     [target = QPointer<SettingRegistry>(&registry), ranges] {
                         for (const auto& key : ranges) {
                             if (target) {
                                 target->EndGesture(key);
                             }
                         }
                     });
}

} // namespace DesktopTheme
