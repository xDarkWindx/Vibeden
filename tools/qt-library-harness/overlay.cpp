// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The overlay layer (desenho-tecnico-ui-temas.md 8.2): block rows and the two columns, the anchor
// position math, the player's hidden blocks and positions, the OverlayView layout from data, its
// static layer drawn once per layout, the five built-in presets and the picker's overlay row.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>

#include "yuzu/render/overlay_view.h"
#include "yuzu/theme/appearance_picker.h"
#include "yuzu/theme/catalog.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/overlay.h"
#include "yuzu/theme/path_util.h"

void Check(bool passed, const char* expression, const char* file, int line);
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

using DesktopTheme::OverlayAnchor;
using DesktopTheme::OverlayBlock;
using DesktopTheme::OverlayPoint;
using DesktopTheme::OverlayRow;
using Blocks = std::vector<OverlayBlock>;

void ExerciseRows() {
    const Blocks declared{OverlayBlock::Graph, OverlayBlock::Frametime, OverlayBlock::Vram,
                          OverlayBlock::Fps, OverlayBlock::Tail};
    // One column: the declared order, one block per row.
    const auto one = DesktopTheme::LayoutOverlayRows(declared, 1, {});
    CHECK(one.size() == 5 && one[0] == OverlayRow{{OverlayBlock::Graph}} &&
          one[1] == OverlayRow{{OverlayBlock::Frametime}} && one[3] == OverlayRow{{OverlayBlock::Fps}});
    // Two columns: frame time and FPS share the row of the first of them, in the declared order.
    const auto two = DesktopTheme::LayoutOverlayRows(declared, 2, {});
    CHECK(two.size() == 4 && two[0] == OverlayRow{{OverlayBlock::Graph}} &&
          (two[1] == OverlayRow{{OverlayBlock::Frametime, OverlayBlock::Fps}}) &&
          two[2] == OverlayRow{{OverlayBlock::Vram}} && two[3] == OverlayRow{{OverlayBlock::Tail}});
    // The player's hidden blocks go; with FPS hidden, frame time stands alone even with two columns.
    const auto hidden = DesktopTheme::LayoutOverlayRows(declared, 2, {OverlayBlock::Fps, OverlayBlock::Vram});
    CHECK(hidden.size() == 3 && hidden[1] == OverlayRow{{OverlayBlock::Frametime}} &&
          hidden[2] == OverlayRow{{OverlayBlock::Tail}});
    // A hidden block the package does not declare changes nothing.
    CHECK(DesktopTheme::LayoutOverlayRows(declared, 1, {OverlayBlock::Header}) == one);
}

void ExercisePosition() {
    const DesktopTheme::OverlayRect area{100, 200, 800, 600};
    const auto at = [&](OverlayAnchor anchor, OverlayPoint offset = {}) {
        return DesktopTheme::OverlayPosition(anchor, 10, area, 200, 100, offset);
    };
    CHECK(at(OverlayAnchor::TopLeft) == (OverlayPoint{110, 210}));
    CHECK(at(OverlayAnchor::Top) == (OverlayPoint{400, 210}));
    CHECK(at(OverlayAnchor::TopRight) == (OverlayPoint{690, 210}));
    CHECK(at(OverlayAnchor::Left) == (OverlayPoint{110, 450}));
    CHECK(at(OverlayAnchor::Right) == (OverlayPoint{690, 450}));
    CHECK(at(OverlayAnchor::BottomLeft) == (OverlayPoint{110, 690}));
    CHECK(at(OverlayAnchor::Bottom) == (OverlayPoint{400, 690}));
    CHECK(at(OverlayAnchor::BottomRight) == (OverlayPoint{690, 690}));
    // The drag is an offset from the anchored place, on any anchor.
    CHECK(at(OverlayAnchor::BottomRight, {-30, 12}) == (OverlayPoint{660, 702}));
    CHECK(at(OverlayAnchor::Top, {5, -7}) == (OverlayPoint{405, 203}));

    // 6b item 4: a placement keeps a 48 px grip of the panel inside, whatever the saved offset.
    using DesktopTheme::ClampOverlayPoint;
    CHECK(ClampOverlayPoint({110, 210}, 200, 100, area) == (OverlayPoint{110, 210}));
    CHECK(ClampOverlayPoint({5000, 5000}, 200, 100, area) == (OverlayPoint{852, 752}));
    CHECK(ClampOverlayPoint({-5000, -5000}, 200, 100, area) == (OverlayPoint{-52, 148}));
    // Exactly at the limit on each side stays put; one pixel past is pulled back.
    CHECK(ClampOverlayPoint({852, 148}, 200, 100, area) == (OverlayPoint{852, 148}));
    CHECK(ClampOverlayPoint({853, 147}, 200, 100, area) == (OverlayPoint{852, 148}));
    // A panel smaller than the grip keeps all of itself inside.
    CHECK(ClampOverlayPoint({-100, 900}, 30, 20, area) == (OverlayPoint{100, 780}));
    // A big offset from the far anchor is clamped the same way (the drag a smaller window left behind).
    CHECK(ClampOverlayPoint(at(OverlayAnchor::BottomRight, {900, 900}), 200, 100, area) ==
          (OverlayPoint{852, 752}));
    // An area narrower than the grip: the panel still lies over all of it.
    CHECK(ClampOverlayPoint({500, 210}, 200, 100, {100, 200, 20, 600}) == (OverlayPoint{72, 210}));
}

void ExercisePlayerSettings() {
    std::vector<std::string> problems;
    DesktopTheme::OverlayHiddenBlocks hidden{
        {"overlay-padrao", {OverlayBlock::Graph, OverlayBlock::Threads}},
        {"neon", {OverlayBlock::Vram}},
        {"flat", {}},
    };
    const std::string text = DesktopTheme::FormatOverlayHiddenBlocks(hidden);
    CHECK(text == "neon=vram|overlay-padrao=graph+threads");
    // No quote, backslash or double slash: the ini layer leaves it as it is.
    CHECK(text.find_first_of("\"\\") == std::string::npos && text.find("//") == std::string::npos);
    hidden.erase("flat");
    CHECK(DesktopTheme::ParseOverlayHiddenBlocks(text, problems) == hidden && problems.empty());
    const auto partial = DesktopTheme::ParseOverlayHiddenBlocks(
        "neon=vram|bad=clock|Neon=fps|neon=fps|flat=fps+fps|x|vidro=", problems);
    CHECK(partial.size() == 2 && partial.at("neon") == Blocks{OverlayBlock::Vram} &&
          partial.at("vidro").empty() && problems.size() == 5);

    problems.clear();
    DesktopTheme::OverlayPositions positions{
        {"neon", {OverlayAnchor::TopRight, {12, -30}}},
        {"vidro", {std::nullopt, {0, 40}}},
        {"flat", {}},
    };
    const std::string saved = DesktopTheme::FormatOverlayPositions(positions);
    CHECK(saved == "neon=topRight,12,-30|vidro=,0,40");
    positions.erase("flat");
    CHECK(DesktopTheme::ParseOverlayPositions(saved, problems) == positions && problems.empty());
    const auto kept = DesktopTheme::ParseOverlayPositions(
        "neon=top,1,2|a=middle,0,0|b=,x,0|c=,1|d=,99999,0|neon=left,0,0", problems);
    CHECK(kept.size() == 1 && kept.at("neon").anchor == OverlayAnchor::Top &&
          kept.at("neon").offset == (OverlayPoint{1, 2}) && problems.size() == 5);
}

DesktopTheme::OverlaySettings Settings(Blocks blocks, int columns) {
    DesktopTheme::OverlaySettings settings;
    settings.blocks = std::move(blocks);
    settings.columns = columns;
    return settings;
}

std::shared_ptr<const OverlaySnapshot> Snapshot(const QString& threads) {
    auto snapshot = std::make_shared<OverlaySnapshot>();
    snapshot->fps = {QStringLiteral("60 fps"), QStringLiteral("Min: 58"), QStringLiteral("Avg: 60"),
                     QStringLiteral("Max: 61")};
    snapshot->frametime = {QStringLiteral("16.67 ms"), QStringLiteral("Min: 16.1"),
                           QStringLiteral("Avg: 16.7"), QStringLiteral("Max: 17.0")};
    snapshot->graph = {58.0, 60.0, 61.0, 59.0};
    snapshot->graph_max = 61.0;
    snapshot->threads = {threads};
    snapshot->tail = {QStringLiteral(">40 ms: 0.0/min | 1% low: 57.0 fps"), OverlaySnapshot::Level::Good};
    snapshot->vram = {QStringLiteral("vram: 900 / 1000 MiB"), OverlaySnapshot::Level::Bad};
    snapshot->vram_fraction = 0.9;
    return snapshot;
}

void ExerciseView() {
    CHECK(OverlayColor("#11223344") == QColor(0x11, 0x22, 0x33, 0x44));
    CHECK(OverlayColor("#112233") == QColor(0x11, 0x22, 0x33, 0xff));

    OverlayView view;
    view.SetTheme(Settings({OverlayBlock::Graph, OverlayBlock::Fps, OverlayBlock::Threads,
                            OverlayBlock::Frametime},
                           1),
                  {});
    const auto order = [&] {
        Blocks out;
        for (const auto& placed : view.Blocks()) {
            out.push_back(placed.block);
        }
        return out;
    };
    // The blocks come out in the package's order, stacked top to bottom inside the panel.
    CHECK((order() == Blocks{OverlayBlock::Graph, OverlayBlock::Fps, OverlayBlock::Threads,
                             OverlayBlock::Frametime}));
    for (std::size_t i = 1; i < view.Blocks().size(); ++i) {
        CHECK(view.Blocks()[i].rect.top() > view.Blocks()[i - 1].rect.bottom());
    }
    CHECK(view.Panel().contains(view.Blocks().front().rect) && view.Panel().contains(view.Blocks().back().rect));

    // Two columns: FPS and frame time side by side, the same height and half the width each.
    view.SetTheme(Settings({OverlayBlock::Fps, OverlayBlock::Frametime, OverlayBlock::Graph}, 2), {});
    CHECK(view.Blocks().size() == 3);
    const QRect fps = view.Blocks()[0].rect;
    const QRect frametime = view.Blocks()[1].rect;
    CHECK(view.Blocks()[0].block == OverlayBlock::Fps && view.Blocks()[1].block == OverlayBlock::Frametime);
    CHECK(fps.top() == frametime.top() && fps.height() == frametime.height() && frametime.left() > fps.right());
    CHECK(fps.width() * 2 < view.Blocks()[2].rect.width() + 1 && view.Blocks()[2].rect.top() > fps.bottom());

    // The player's hidden blocks are left out of the layout.
    view.SetTheme(Settings({OverlayBlock::Fps, OverlayBlock::Frametime, OverlayBlock::Graph}, 2),
                  {OverlayBlock::Graph});
    CHECK((order() == Blocks{OverlayBlock::Fps, OverlayBlock::Frametime}));

    // The glow widens the widget around the panel; the scale widens the panel.
    auto glowing = Settings({OverlayBlock::Fps}, 1);
    glowing.style.glow = DesktopTheme::OverlayGlow{"#00ffffaa", 12};
    view.SetTheme(glowing, {});
    CHECK(view.Panel().topLeft() == QPoint(12, 12) && view.sizeHint().width() == view.Panel().width() + 24);
    auto scaled = Settings({OverlayBlock::Fps}, 1);
    view.SetTheme(scaled, {});
    const int plain_width = view.Panel().width();
    scaled.scale = 1.5;
    view.SetTheme(scaled, {});
    CHECK(view.Panel().width() > plain_width);

    // The static layer (panel, labels) is drawn once per layout: snapshots that keep the layout
    // repaint only the figures; a longer text that needs more lines moves the layout once.
    view.SetTheme(Settings({OverlayBlock::Fps, OverlayBlock::Graph, OverlayBlock::Threads}, 1), {});
    view.resize(view.sizeHint());
    view.SetSnapshot(Snapshot(QStringLiteral("front 1.0 ms")));
    view.resize(view.sizeHint());
    (void)view.grab();
    const int renders = view.StaticRenders();
    for (int i = 0; i < 3; ++i) {
        view.SetSnapshot(Snapshot(QStringLiteral("front %1.0 ms").arg(i + 2)));
        (void)view.grab();
    }
    CHECK(view.StaticRenders() == renders);
    const int short_height = view.sizeHint().height();
    view.SetSnapshot(Snapshot(QStringLiteral("front 1.0 ms | back 2.0 ms | render 3.0 ms\nworker 4.0 ms | "
                                             "fence 0.5 ms | game 7.0 ms\nlimit: none")));
    view.resize(view.sizeHint());
    (void)view.grab();
    CHECK(view.sizeHint().height() > short_height && view.StaticRenders() == renders + 1);
    // Heights only grow while shown: a shorter text keeps the size, so the panel does not jitter.
    const int tall = view.sizeHint().height();
    view.SetSnapshot(Snapshot(QStringLiteral("front 1.0 ms")));
    CHECK(view.sizeHint().height() == tall);
    view.ResetHeights();
    CHECK(view.sizeHint().height() < tall);

    // 8.9 item 5: a slot lower than the panel shortens the graph, then drops it; the figures stay whole
    // and the size hint stays the natural one.
    OverlayView docked;
    docked.SetTheme(Settings({OverlayBlock::Fps, OverlayBlock::Frametime, OverlayBlock::Graph}, 2), {});
    const QSize natural = docked.sizeHint();
    const auto graph_of = [&]() -> const OverlayView::Placed* {
        for (const auto& placed : docked.Blocks()) {
            if (placed.block == OverlayBlock::Graph) {
                return &placed;
            }
        }
        return nullptr;
    };
    docked.resize(natural);
    docked.show(); // a hidden widget gets its resize events only when shown
    const int full_graph = graph_of() ? graph_of()->rect.height() : 0;
    docked.resize(natural.width(), natural.height() - 40);
    CHECK(graph_of() && graph_of()->rect.height() == full_graph - 40 &&
          graph_of()->rect.bottom() < docked.height() && docked.sizeHint() == natural);
    docked.resize(natural.width(), natural.height() - full_graph);
    CHECK(graph_of() == nullptr && docked.Blocks().size() == 2 &&
          docked.Blocks()[0].rect.bottom() < docked.height() && docked.Panel().bottom() < docked.height());
    docked.resize(natural);
    CHECK(graph_of() && graph_of()->rect.height() == full_graph);

    // The min/max/avg line wraps in a narrow cell instead of being cut: the figure block grows a line.
    const int one_line = docked.Blocks()[0].rect.height();
    auto wide = std::make_shared<OverlaySnapshot>(*Snapshot(QStringLiteral("threads")));
    wide->fps = {QStringLiteral("60 fps"), QStringLiteral("Min: 58.000000"), QStringLiteral("Avg: 60.000000"),
                 QStringLiteral("Max: 61.000000")};
    docked.SetSnapshot(wide);
    CHECK(docked.Blocks()[0].block == OverlayBlock::Fps && docked.Blocks()[0].rect.height() > one_line);

    // Side-by-side graphPosition (left and right): graph sits beside the metric stack at full height.
    auto side = Settings({OverlayBlock::Graph, OverlayBlock::Fps, OverlayBlock::Frametime, OverlayBlock::Ram}, 1);
    side.graph_position = DesktopTheme::OverlayGraphPosition::Left;
    OverlayView wide_view;
    wide_view.SetTheme(side, {});
    CHECK(wide_view.Blocks().size() == 4);
    const QRect graph_left = wide_view.Blocks()[0].rect;
    const QRect fps_right = wide_view.Blocks()[1].rect;
    const QRect ram_right = wide_view.Blocks()[3].rect;
    CHECK(wide_view.Blocks()[0].block == OverlayBlock::Graph && fps_right.left() > graph_left.right());
    CHECK(graph_left.top() == fps_right.top() && graph_left.bottom() >= ram_right.bottom());

    side.graph_position = DesktopTheme::OverlayGraphPosition::Right;
    wide_view.SetTheme(side, {});
    const QRect graph_right = wide_view.Blocks()[0].rect;
    const QRect fps_left = wide_view.Blocks()[1].rect;
    CHECK(wide_view.Blocks()[0].block == OverlayBlock::Graph && graph_right.left() > fps_left.right());

    // Docked inside a wide, shallow slot (like EmuAmp's monitor panel): a tall inline glowing overlay
    // obeys the container bounds, reflows horizontally, and clips zero blocks.
    QWidget slot_window;
    auto* slot_box = new QVBoxLayout(&slot_window);
    slot_box->setContentsMargins(0, 0, 0, 0);
    auto* slot_holder = new QWidget(&slot_window);
    auto* holder_box = new QVBoxLayout(slot_holder);
    holder_box->setContentsMargins(0, 0, 0, 0);
    auto* embedded = new OverlayView(slot_holder);
    auto neon_like = Settings({OverlayBlock::Fps, OverlayBlock::Frametime, OverlayBlock::Graph,
                               OverlayBlock::Ram},
                              1);
    neon_like.style.glow = DesktopTheme::OverlayGlow{"#00f5ff", 16};
    embedded->SetTheme(neon_like, {});
    embedded->SetSnapshot(Snapshot(QStringLiteral("ram")));
    holder_box->addWidget(embedded);
    slot_box->addWidget(slot_holder);
    slot_window.resize(520, 80);
    slot_window.show();
    QApplication::processEvents();
    CHECK(embedded->Panel().width() >= 460 && embedded->Panel().bottom() < embedded->height());
    CHECK(embedded->Blocks().size() == 4);
    for (const auto& b : embedded->Blocks()) {
        CHECK(b.rect.bottom() <= embedded->Panel().bottom());
    }
}

void ExercisePresets() {
    std::vector<DesktopTheme::BuiltinSource> builtins;
    for (const auto id : DesktopTheme::BuiltinIds) {
        QFile file(QStringLiteral(":/themes/%1/theme.json").arg(QString::fromUtf8(id.data(), id.size())));
        CHECK(file.open(QIODevice::ReadOnly));
        builtins.push_back({std::string(id), file.readAll().toStdString()});
    }
    QTemporaryDir themes;
    // The production decoder and the shipped packages of dist/themes/ (EmuAmp, with
    // art, fonts and an overlay layer): the catalog the app builds.
    const auto catalog = DesktopTheme::BuildCatalog(
        builtins, DesktopTheme::PathFromUtf8(themes.path().toStdString()), "dist/themes",
        +[](const std::filesystem::path& path, std::string& error) {
            return !DesktopTheme::ReadPackageImage(path, error).isNull();
        });
    CHECK(!catalog.builtin_error && catalog.problems.empty() && catalog.warnings.empty());
    const std::vector<std::string> overlays{"overlay-padrao", "neon", "flat", "compacto", "vidro"};
    for (const auto& id : overlays) {
        DesktopTheme::ThemeChoice choice;
        choice.overlay_id = id;
        const auto resolved = DesktopTheme::ResolveOverlayChoice(catalog.manifests, choice);
        CHECK(std::holds_alternative<DesktopTheme::OverlaySettings>(resolved));
        const auto& settings = std::get<DesktopTheme::OverlaySettings>(resolved);
        OverlayView view;
        view.SetTheme(settings, {});
        view.SetSnapshot(Snapshot(QStringLiteral("front 1.0 ms")));
        view.resize(view.sizeHint());
        const QImage image = view.grab().toImage();
        CHECK(!image.isNull() && view.Blocks().size() == settings.blocks.size());
    }
    DesktopTheme::ThemeChoice compact;
    compact.overlay_id = "compacto";
    const auto compact_settings =
        std::get<DesktopTheme::OverlaySettings>(DesktopTheme::ResolveOverlayChoice(catalog.manifests, compact));
    OverlayView compact_view;
    compact_view.SetTheme(compact_settings, {});
    CHECK(compact_view.Blocks()[0].rect.top() == compact_view.Blocks()[1].rect.top());
    // A choice that names a package without the layer, or an undeclared option, does not resolve.
    DesktopTheme::ThemeChoice wrong;
    wrong.overlay_id = "classic";
    CHECK(std::holds_alternative<DesktopTheme::OverlayResolveError>(
        DesktopTheme::ResolveOverlayChoice(catalog.manifests, wrong)));
    wrong.overlay_id = "neon";
    wrong.overlay_options = {{"cor", "laranja"}};
    CHECK(std::holds_alternative<DesktopTheme::OverlayResolveError>(
        DesktopTheme::ResolveOverlayChoice(catalog.manifests, wrong)));

    // The picker's third row lists the overlay packages and the chosen one's option groups; a pick
    // goes through the one apply path with the other layers unchanged.
    std::vector<DesktopTheme::ThemeChoice> applied;
    DesktopTheme::AppearancePicker::Context context;
    context.packages.manifests = catalog.manifests;
    context.apply = [&](const DesktopTheme::ThemeChoice& choice) -> std::optional<QString> {
        applied.push_back(choice);
        return std::nullopt;
    };
    DesktopTheme::AppearancePicker picker(context);
    auto* combo = picker.findChild<QComboBox*>(QStringLiteral("overlayTheme"));
    // The five overlay packages and the overlay layers of EmuAmp and the launcher demo.
    CHECK(combo != nullptr && combo->count() == 8 && combo->findData(QStringLiteral("emuamp")) >= 0 &&
          combo->findData(QStringLiteral("launcher-demo")) >= 0 &&
          combo->findData(QStringLiteral("terialemen")) >= 0 &&
          combo->currentData().toString() == QStringLiteral("overlay-padrao"));
    CHECK(picker.findChild<QComboBox*>(QStringLiteral("overlayOption:cor")) == nullptr);
    combo->setCurrentIndex(combo->findData(QStringLiteral("neon")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto* color = picker.findChild<QComboBox*>(QStringLiteral("overlayOption:cor"));
    CHECK(color != nullptr && color->count() == 3);
    CHECK(applied.size() == 1 && applied[0].overlay_id == "neon" && applied[0].ui_id == "classic" &&
          applied[0].library_id == "classic" && applied[0].overlay_options.at("cor") == "ciano");
    color->setCurrentIndex(color->findData(QStringLiteral("magenta")));
    CHECK(applied.size() == 2 && applied[1].overlay_options.at("cor") == "magenta" &&
          picker.Applied().overlay_id == "neon");
}

void ExerciseOverlayHostBlocks() {
    using DesktopTheme::OverlayBlock;
    // 8.4 item 4: the host blocks read their own lines of the snapshot.
    OverlayView view;
    DesktopTheme::OverlaySettings settings;
    settings.blocks = {OverlayBlock::Ram, OverlayBlock::RamFree, OverlayBlock::Cpu, OverlayBlock::VramFree};
    view.SetTheme(settings, {OverlayBlock::Cpu});
    CHECK(view.Blocks().size() == 3 && view.Blocks()[0].block == OverlayBlock::Ram &&
          view.Blocks()[2].block == OverlayBlock::VramFree);
    auto snapshot = std::make_shared<OverlaySnapshot>();
    snapshot->ram = {QStringLiteral("ram: 2048 MiB")};
    snapshot->ram_free = {QStringLiteral("ram free: 9000 / 16000 MiB\nsecond line"), OverlaySnapshot::Level::Good};
    snapshot->vram_free = {QStringLiteral("vram free: 100 MiB"), OverlaySnapshot::Level::Bad};
    const int before = view.sizeHint().height();
    view.SetSnapshot(snapshot);
    // A two-line free memory text takes two lines: the view reads the host lines.
    CHECK(view.sizeHint().height() > before);
    view.resize(view.sizeHint());
    (void)view.grab();
}

} // namespace

void ExerciseOverlay() {
    ExerciseRows();
    ExercisePosition();
    ExercisePlayerSettings();
    ExerciseView();
    ExercisePresets();
    ExerciseOverlayHostBlocks();
}
