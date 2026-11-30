// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#include "common/thread_budget.h"

// The performance overlay's thread rows from a ThreadBudget::Take, pure (no Qt, no clock), so that the overlay and the
// [ThreadBudget] log line print the same text and the tests run it. Own port of the view of xDarkWindx/xFritchx c36d853
// (src/yuzu/render/frame_budget_view.h), without its GPU row and its "Capped"/"Sync" verdicts; what is new here is that
// a row's figure is the WORK (CPU minus the spin the thread stamped, common/thread_budget.h), with the spin beside it.
namespace Common::ThreadBudgetView {

using ThreadBudget::Group;
using ThreadBudget::Groups;

/// "limited by" criterion: the busiest thread's work is at least this share of the frame (the rest of the frame then
/// waits on it). A thread at 85% leaves too little slack for the others' hand-offs; below it the frame is set by the
/// waits between threads, which a per-thread figure can't name, and no verdict is printed.
inline constexpr double LimitShare = 0.85;

/// The groups whose threads stamp their spin (the GPU threads' wait loops); the others' rows show work only.
[[nodiscard]] constexpr bool SpinMeasured(Group group) {
    return group == Group::Front || group == Group::Back || group == Group::Render;
}

[[nodiscard]] constexpr const char* Name(Group group) {
    switch (group) {
    case Group::Front:
        return "front";
    case Group::Back:
        return "back";
    case Group::Render:
        return "render";
    case Group::Worker:
        return "worker";
    case Group::Fence:
        return "fence";
    case Group::Game:
        return "game";
    case Group::Count:
        break;
    }
    return "?";
}

struct Row {
    bool present{};      ///< a thread of the group was measured in the window
    double work_share{}; ///< busiest thread of the group: (CPU - spin) over the wall time, in [0, 1]
    double spin_share{}; ///< that thread's spin over the wall time, in [0, 1]
    double work_ms{};    ///< per frame
    double spin_ms{};
};

enum class State { Unsupported, NoData, NoFrames, Valid };

struct View {
    State state{State::NoData};
    double frame_ms{};
    std::array<Row, Groups> rows{};
    bool limited{};
    Group limit{};
    double limit_share{};
    std::uint64_t dropped{};
};

/// Work of one thread: its CPU share less its spin, saturated at zero (a preempted spin counts as spin, see the core
/// header) and at one (the clocks are read one after another).
[[nodiscard]] constexpr double Work(double cpu, double spin) {
    return std::clamp(cpu - spin, 0.0, 1.0);
}

/// The busiest thread of each group of a valid Take, as shares of its window (work_share and spin_share; the per-frame
/// fields stay zero).
[[nodiscard]] inline std::array<Row, Groups> Shares(const ThreadBudget::Sample& sample) {
    std::array<Row, Groups> rows{};
    for (std::size_t i = 0; i < sample.count && i < sample.threads.size(); ++i) {
        const ThreadBudget::ThreadShare& thread = sample.threads[i];
        const std::size_t group = static_cast<std::size_t>(thread.group);
        if (group >= Groups) {
            continue;
        }
        const double work = Work(thread.cpu, thread.spin);
        Row& row = rows[group];
        // The busiest thread of the group by work (the guest cores: the one that holds the frame).
        if (!row.present || work > row.work_share) {
            row.present = true;
            row.work_share = work;
            row.spin_share = std::clamp(thread.spin, 0.0, 1.0);
        }
    }
    return rows;
}

/// The rows of a Take, with the frame rate over the same time. `fps` at or below 1 (a menu, a load, NaN) gives NoFrames:
/// the shares are there but no frame to scale them to.
[[nodiscard]] inline View Make(const ThreadBudget::Sample& sample, double fps) {
    View view;
    view.dropped = sample.dropped;
    if (!sample.supported) {
        view.state = State::Unsupported;
        return view;
    }
    if (!sample.valid) {
        view.state = State::NoData;
        return view;
    }
    if (!(fps > 1.0)) {
        view.state = State::NoFrames;
        return view;
    }
    view.state = State::Valid;
    view.frame_ms = 1000.0 / fps;
    view.rows = Shares(sample);
    for (std::size_t group = 0; group < Groups; ++group) {
        Row& row = view.rows[group];
        if (!row.present) {
            continue;
        }
        row.work_ms = row.work_share * view.frame_ms;
        row.spin_ms = row.spin_share * view.frame_ms;
        // The game's cores are never the verdict: their CPU time includes the guest's own busy waits (a game thread
        // that polls for the GPU reads as fully busy), which nothing here can stamp as spin.
        if (static_cast<Group>(group) != Group::Game && row.work_share >= LimitShare &&
            (!view.limited || row.work_share > view.limit_share)) {
            view.limited = true;
            view.limit = static_cast<Group>(group);
            view.limit_share = row.work_share;
        }
    }
    return view;
}

namespace Detail {
inline std::string Number(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", value);
    return text;
}

/// "front 14.6 ms (+2.1 spin)", "worker 3.0 ms"; empty for a group without a thread.
inline std::string RowText(const View& view, Group group) {
    const Row& row = view.rows[static_cast<std::size_t>(group)];
    if (!row.present) {
        return {};
    }
    std::string text = std::string{Name(group)} + ' ' + Number(row.work_ms) + " ms";
    if (SpinMeasured(group)) {
        text += " (+" + Number(row.spin_ms) + " spin)";
    }
    return text;
}

inline void Append(std::string& line, const std::string& item) {
    if (item.empty()) {
        return;
    }
    if (!line.empty()) {
        line += " | ";
    }
    line += item;
}

inline std::string LimitText(const View& view) {
    if (!view.limited) {
        return {};
    }
    char share[16];
    std::snprintf(share, sizeof(share), "%.0f", view.limit_share * 100.0);
    return std::string{"limited by "} + Name(view.limit) + " (" + share + "% of the frame)";
}

inline std::string StateText(const View& view) {
    switch (view.state) {
    case State::Unsupported:
        return "threads: n/a";
    case State::NoData:
        return "threads: no data yet";
    case State::NoFrames:
        return "threads: no frames";
    case State::Valid:
        break;
    }
    return {};
}

inline std::string DroppedText(const View& view) {
    return view.dropped != 0 ? "threads not kept: " + std::to_string(view.dropped) : std::string{};
}
} // namespace Detail

/// The overlay's lines, '\n' between them: the GPU threads, the others, then "limited by" when a thread is.
[[nodiscard]] inline std::string Lines(const View& view) {
    std::string out = Detail::StateText(view);
    if (view.state == State::Valid) {
        std::string gpu;
        for (const Group group : {Group::Front, Group::Back, Group::Render}) {
            Detail::Append(gpu, Detail::RowText(view, group));
        }
        std::string others;
        for (const Group group : {Group::Worker, Group::Fence, Group::Game}) {
            Detail::Append(others, Detail::RowText(view, group));
        }
        out = gpu;
        if (!others.empty()) {
            out += (out.empty() ? "" : "\n") + others;
        }
        if (out.empty()) {
            out = "threads: none measured";
        }
        const std::string limit = Detail::LimitText(view);
        if (!limit.empty()) {
            out += '\n' + limit;
        }
    }
    const std::string dropped = Detail::DroppedText(view);
    if (!dropped.empty()) {
        out += '\n' + dropped;
    }
    return out;
}

/// docs/back-thread-split-plan.md 3.38: the statistics report's "Threads:" line, from a Take of the report's own reader
/// over its window (no frame rate: % of the window, 100% = one core): the busiest thread of each group, its work and,
/// for the groups that stamp it, its spin. "Threads: front 41.2% (+9.8% spin), back 63.0% (+4.1% spin), worker 22.5%".
[[nodiscard]] inline std::string ReportLine(const ThreadBudget::Sample& sample) {
    std::string line = "Threads: ";
    if (!sample.supported) {
        line += "n/a (no per-thread CPU clock here)";
    } else if (!sample.valid) {
        line += "no data yet (this window sets the baselines)";
    } else {
        const std::array<Row, Groups> rows = Shares(sample);
        std::string items;
        for (std::size_t group = 0; group < Groups; ++group) {
            const Row& row = rows[group];
            if (!row.present) {
                continue;
            }
            items += items.empty() ? "" : ", ";
            items += std::string{Name(static_cast<Group>(group))} + ' ' + Detail::Number(row.work_share * 100.0) + '%';
            if (SpinMeasured(static_cast<Group>(group))) {
                items += " (+" + Detail::Number(row.spin_share * 100.0) + "% spin)";
            }
        }
        line += items.empty() ? std::string{"none measured"} : items;
        line += "; busiest thread of each group, % of the window, work = CPU - spin";
    }
    if (sample.dropped != 0) {
        line += "; threads not kept: " + std::to_string(sample.dropped);
    }
    return line;
}

/// The same figures on one line, for the log (the caller adds nothing but the logger's prefix).
[[nodiscard]] inline std::string LogLine(const View& view) {
    std::string line = "[ThreadBudget] ";
    if (view.state != State::Valid) {
        line += Detail::StateText(view);
    } else {
        line += "frame " + Detail::Number(view.frame_ms) + " ms";
        for (std::size_t group = 0; group < Groups; ++group) {
            const std::string row = Detail::RowText(view, static_cast<Group>(group));
            if (!row.empty()) {
                line += " | " + row;
            }
        }
        const std::string limit = Detail::LimitText(view);
        if (!limit.empty()) {
            line += " | " + limit;
        }
    }
    const std::string dropped = Detail::DroppedText(view);
    if (!dropped.empty()) {
        line += " | " + dropped;
    }
    return line;
}

} // namespace Common::ThreadBudgetView
