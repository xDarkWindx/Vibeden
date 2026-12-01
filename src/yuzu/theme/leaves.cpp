// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/leaves.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidgetAction>

#include "yuzu/theme/controller_router.h"
#include "yuzu/theme/media_provider.h"
#include "yuzu/theme/setting_registry.h"

namespace DesktopTheme {
namespace {

QString FieldText(const EntrySnapshot& entry, const std::string& field) {
    if (!entry.valid) {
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

} // namespace

TextLeaf::TextLeaf(std::string field_, bool node_visible_, QWidget* parent)
    : SizedWidget(parent), field(std::move(field_)), node_visible(node_visible_) {
    // A row so an 8.18 icon can sit left of the text; with only the label it lays out as before.
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    label = new QLabel(this);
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

void TextLeaf::ApplyFormat(const Node& node) {
    stars = node.stars;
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
    if (stars) {
        // The number, never the "x/5" text: nothing is reparsed (8.18-B1).
        if (entry.valid && entry.rating_value) {
            text = StarText(*entry.rating_value, star_count, star_glyphs);
        }
    } else {
        text = FieldText(entry, field);
    }
    if (!text.isEmpty() && !prefix.isEmpty()) {
        text.prepend(prefix);
    }
    label->setText(text);
    // An empty field collapses with its spacing (a missing synopsis, an entry without an ID).
    setVisible(node_visible && !text.isEmpty());
}

ImageLeaf::ImageLeaf(const Node& node, const LeafContext& context_, QWidget* parent)
    : SizedWidget(parent), sources(node.sources), fit(node.fit), align(node.align),
      effects(node.effects), radius(node.radius), node_visible(node.visible), context(context_) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ImageLeaf::Clear() {
    if (context.media != nullptr) {
        context.media->CancelSlot(this, u"image");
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
        pixmap = result.pixmap;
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
    setVisible(!collapse && node_visible);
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
    if (pixmap.isNull()) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSizeF logical = pixmap.deviceIndependentSize();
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
    painter.drawPixmap(drawn, pixmap, QRectF(QPointF(0, 0), pixmap.size()));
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
        for (const auto& option : entry->options) {
            combo->addItem(option.text, option.value);
        }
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
        // Sync blocks the slider's signals, so this only runs for the player's drag, key or click.
        connect(slider, &QSlider::valueChanged, this, [this](int value) {
            if (registry) {
                registry->Write(key, value);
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
    const int value = entry->read();
    if (combo != nullptr) {
        const QSignalBlocker blocker(combo);
        combo->setCurrentIndex(combo->findData(value));
    }
    if (slider != nullptr) {
        const QSignalBlocker blocker(slider);
        slider->setValue(value);
        value_label->setText(QString::number(value));
    }
}

void FillSettingsMenu(QMenu& menu, const std::vector<std::string>& keys, SettingRegistry& registry) {
    // Each refresh reads the values and the scope again; run when the menu opens and on a change.
    std::vector<std::function<void()>> refreshes;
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
            for (const auto& option : entry->options) {
                auto* action = submenu->addAction(option.text);
                action->setCheckable(true);
                action->setData(option.value);
                group->addAction(action);
                // triggered comes only from the player's pick; setChecked below does not emit it.
                QObject::connect(action, &QAction::triggered, action,
                                 [registry = QPointer<SettingRegistry>(&registry), key, value = option.value] {
                                     if (registry) {
                                         registry->Write(key, value);
                                     }
                                 });
            }
            refreshes.push_back([submenu, entry] {
                submenu->setTitle(SettingRegistry::ScopedLabel(*entry));
                const int value = entry->read();
                for (auto* action : submenu->actions()) {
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
        QObject::connect(slider, &QSlider::valueChanged, slider,
                         [registry = QPointer<SettingRegistry>(&registry), key, value_text](int value) {
                             value_text->setText(QString::number(value));
                             if (registry) {
                                 registry->Write(key, value);
                             }
                         });
        refreshes.push_back([text, slider, value_text, entry] {
            text->setText(SettingRegistry::ScopedLabel(*entry));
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
}

} // namespace DesktopTheme
