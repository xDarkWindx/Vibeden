// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Which lines of the statistics report print (docs/back-thread-split-plan.md 3.29 and 3.30): the parts of
// EDEN_BACK_THREAD_STATS (a level, groups, verify, in any order, separated by commas) and the decision for one line. On
// or off is not decided here: it stays Core::StatsEnvEnabled (core/gpu_dirty_memory_manager.h), the one definition the
// counter of the dirty guard also uses, and the caller passes its answer. Pure on purpose (no state, no log): the
// back-stats-harness and the storage-cache-harness use it as it is.
namespace VideoCommon::BackStatsSelection {

/// How much of the report prints. A line prints when its level is at most the one asked.
enum class Level : std::uint8_t {
    Basic = 1,  ///< performance only: the lines tools/perf-report reads for the metrics of AGENTS.md 7
    Medium = 2, ///< plus what happened to the work and the health counters
    Full = 3,   ///< every line
};

/// A group adds all of its lines, of any level, to the level asked.
enum class Group : std::uint8_t {
    Perf,
    Work,
    Storage,
    Textures,
    Upload,
    Queries,
    Split,
    Engine,
    Descriptors,
    Mesh,
    Held,
    Shaders, ///< docs/speed-round.md V4.3: the Shader builds line (the [Shaders] slow and load lines are not report lines)
    Ungrouped, ///< a line of no group: with level Basic it prints at every level (the report header, the [ListDiag] lines)
};

inline constexpr std::size_t GroupCount = static_cast<std::size_t>(Group::Ungrouped);

inline constexpr std::array<std::string_view, GroupCount> GROUP_NAMES{
    "perf", "work", "storage", "textures", "upload", "queries", "split", "engine", "descriptors", "mesh", "held",
    "shaders",
};

[[nodiscard]] constexpr std::uint32_t Bit(Group group) {
    return group == Group::Ungrouped ? 0u : 1u << static_cast<unsigned>(group);
}

[[nodiscard]] constexpr std::string_view LevelName(Level level) {
    switch (level) {
    case Level::Basic:
        return "basic";
    case Level::Medium:
        return "medium";
    case Level::Full:
        return "full";
    }
    return "unknown";
}

struct Selection {
    bool on{};                        ///< the statistics are on (the caller's Core::StatsEnvEnabled)
    std::string value;                ///< the value as read, for the announcement
    Level level{Level::Basic};        ///< the highest level among the parts; Basic when none was given
    std::uint32_t groups{};           ///< Bit() of every group among the parts
    bool verify{};                    ///< the part `verify`: check the binding memos and serialize the stamps
    std::vector<std::string> unknown; ///< parts not recognised, in the order read (for the error line)
};

/// Every part that is recognised, for the error line.
[[nodiscard]] inline std::string ValidParts() {
    std::string text = "1|basic, 2|medium, 3|full";
    for (const std::string_view name : GROUP_NAMES) {
        text += ", ";
        text += name;
    }
    text += ", verify";
    return text;
}

/// The parts of a value of a variable whose statistics are on. Empty parts (",," or a trailing comma) are skipped;
/// blanks around a part are trimmed; names are lower case and compared exactly. Nothing is guessed: a part not
/// recognised goes to `unknown` and changes nothing else.
[[nodiscard]] inline Selection Parse(std::string_view value) {
    Selection selection;
    selection.on = true;
    selection.value = std::string{value};
    bool level_seen = false;
    const auto take_level = [&](Level level) {
        if (!level_seen || level > selection.level) {
            selection.level = level;
        }
        level_seen = true;
    };
    std::size_t start = 0;
    while (start <= value.size()) {
        std::size_t end = value.find(',', start);
        if (end == std::string_view::npos) {
            end = value.size();
        }
        std::string_view part = value.substr(start, end - start);
        while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) {
            part.remove_prefix(1);
        }
        while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) {
            part.remove_suffix(1);
        }
        start = end + 1;
        if (part.empty()) {
            continue;
        }
        if (part == "1" || part == "basic") {
            take_level(Level::Basic);
        } else if (part == "2" || part == "medium") {
            take_level(Level::Medium);
        } else if (part == "3" || part == "full") {
            take_level(Level::Full);
        } else if (part == "verify") {
            selection.verify = true;
        } else {
            bool group_found = false;
            for (std::size_t group = 0; group < GROUP_NAMES.size(); ++group) {
                if (part == GROUP_NAMES[group]) {
                    selection.groups |= Bit(static_cast<Group>(group));
                    group_found = true;
                    break;
                }
            }
            if (!group_found) {
                selection.unknown.emplace_back(part);
            }
        }
    }
    return selection;
}

/// The selection for the value of EDEN_BACK_THREAD_STATS; `on` is Core::StatsEnvEnabled(value). Off: nothing prints and
/// nothing is checked.
[[nodiscard]] inline Selection FromVariable(const char* value, bool on) {
    if (!on || value == nullptr) {
        Selection off;
        off.value = value != nullptr ? value : "";
        return off;
    }
    return Parse(value);
}

/// BackStats::mode for a selection: 0 off, 1 on, 2 on with the verification (the meaning the code has always given it).
[[nodiscard]] inline int Mode(const Selection& selection) {
    return !selection.on ? 0 : selection.verify ? 2 : 1;
}

/// Whether a line of `group` and `level` prints: its level is within the one asked, or its group was asked, or its
/// alarm is set (a counter its own code calls a refusal, a failure or a guard that should be zero, over the window).
[[nodiscard]] inline bool Prints(const Selection& selection, Group group, Level level, bool alarm) {
    return selection.on && (alarm || level <= selection.level || (selection.groups & Bit(group)) != 0);
}

/// docs/speed-round.md V10.7: one bit per group and level whose lines print with `selection` (Prints, without the
/// alarm), for the probes that only feed such a line. A probe asks with ProbeBit and runs only when its line prints.
[[nodiscard]] inline std::uint64_t ProbeBits(const Selection& selection) {
    std::uint64_t bits = 0;
    for (std::size_t group = 0; group < GroupCount; ++group) {
        for (const Level level : {Level::Basic, Level::Medium, Level::Full}) {
            if (Prints(selection, static_cast<Group>(group), level, false)) {
                bits |= std::uint64_t{1} << (group * 3 + static_cast<std::size_t>(level) - 1);
            }
        }
    }
    return bits;
}

[[nodiscard]] constexpr bool ProbeBit(std::uint64_t bits, Group group, Level level) {
    return group != Group::Ungrouped &&
           ((bits >> (static_cast<std::size_t>(group) * 3 + static_cast<std::size_t>(level) - 1)) & 1) != 0;
}

/// The groups asked, as the header and the announcement print them: "perf,storage", or "none".
[[nodiscard]] inline std::string GroupList(const Selection& selection) {
    std::string text;
    for (std::size_t group = 0; group < GROUP_NAMES.size(); ++group) {
        if ((selection.groups & Bit(static_cast<Group>(group))) != 0) {
            if (!text.empty()) {
                text += ',';
            }
            text += GROUP_NAMES[group];
        }
    }
    return text.empty() ? std::string{"none"} : text;
}

/// One short phrase for a display: "off", or the level with the groups and "+verify" asked ("full +storage,mesh +verify").
/// The overlay shows it so a capture says how much was being measured (the statistics cost frame time).
[[nodiscard]] inline std::string Describe(const Selection& selection) {
    if (!selection.on) {
        return "off";
    }
    std::string text{LevelName(selection.level)};
    if (selection.groups != 0) {
        text += " +" + GroupList(selection);
    }
    if (selection.verify) {
        text += " +verify";
    }
    return text;
}

} // namespace VideoCommon::BackStatsSelection
