// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/common_types.h"
#include "shader_recompiler/degradation.h"
#include "shader_recompiler/shader_info.h"

// R5 (docs/architecture-plan.md 12.6.6): the health of one game session in one place. The signs were spread over warning
// lines with their own budgets and over the per-second lines of EDEN_BACK_THREAD_STATS (half of them only with the
// statistics on), and tools/perf-report needed one pattern per sign; some failure branches said nothing at all. Each
// sign below is a session counter, the translation adds its per-program degradations (R4), and the session ends with
// one [Health] block that says them all (ReportHealth, printed by System::ShutdownMainProcess).
//
// RULE: NoteHealth is called only inside a branch that already fails (returns null, clips, skips, refuses). The
// healthy path gains no instruction; a branch where it is called that turns out to be a normal hot path loses its sign
// (12.6.6, "what would overturn it").
//
// Limit: the block is printed when the session ends through System::ShutdownMainProcess (closing the game from the
// menu). A process that dies before that has only the budgeted warnings of each site, which stay as they were.
//
// Pure on purpose: atomics, and a mutex only in the program ledger (once per pipeline creation, never per draw).
namespace VideoCommon {

enum class HealthGroup : u8 {
    Storage,
    Textures,
    Rejections,
};

// X(id, group, name, weighs, description). `weighs` says whether a nonzero sign counts in the summary line (a texture
// entry with address zero is how a game says "no texture there", not a defect). The names are stable: the [Health]
// block prints them and tools/perf-report reads them.
#define VIDEO_HEALTH_SIGNS(X)                                                                                          \
    /* Storage buffers (buffer_cache.h; native pointers: Smell-D2, inventory 7.9.42; NVN: S16.16 M-5). */               \
    X(NativeNullUnmapped, Storage, "native_null_unmapped", true,                                                       \
      "native storage pointer with no device address: bound as null")                                                 \
    X(NativeNullNoContiguousRun, Storage, "native_null_no_contiguous_run", true,                                       \
      "native storage pointer with nothing device-contiguous behind it: bound as null")                                \
    X(NativeNullEmptyRange, Storage, "native_null_empty_range", true,                                                  \
      "native storage range empty after the host limit and the alignment: bound as null")                              \
    X(NativeNullTableHolderNull, Storage, "native_null_table_holder_null", true,                                       \
      "constant buffer word pointing to a pointer table is null: bound as null (inventory 7.9.42)")                    \
    X(NativeNullTableEntryUnmapped, Storage, "native_null_table_entry_unmapped", true,                                 \
      "pointer table entry not mapped: bound as null (inventory 7.9.42)")                                              \
    X(NativeNullTableEntryNull, Storage, "native_null_table_entry_null", true,                                         \
      "pointer table entry is a null pointer: bound as null (inventory 7.9.42)")                                       \
    X(NativeNullSlotUnmapped, Storage, "native_null_slot_unmapped", true,                                              \
      "constant buffer word of a storage slot not mapped: bound as null; an NVN size word not mapped counts here "    \
      "too and is read as zero (inventory 7.9.59)")                                                                    \
    X(NativeClipped, Storage, "native_clipped", true,                                                                  \
      "native storage range the host cannot represent whole: bound clipped (inventory 7.9.5)")                         \
    X(UniformUnmapped, Storage, "uniform_unmapped", true, "uniform buffer address that does not translate: bound as null") \
    X(NvnNullUnmapped, Storage, "nvn_null_unmapped", true,                                                             \
      "NVN storage descriptor whose aligned address is not mapped: bound as null (S16.16 M-5)")                        \
    X(NvnNullSizeZero, Storage, "nvn_null_size_zero", true,                                                            \
      "NVN storage descriptor whose size is zero: bound as null (S16.16 M-5)")                                         \
    X(NvnNoSizeWord, Storage, "nvn_no_size_word", false,                                                               \
      "NVN storage descriptor without a plausible size word: bound as the mapped size up to 8 MiB (S16.16 M-5)")       \
    X(NvnClippedAtCeiling, Storage, "nvn_clipped_at_ceiling", true,                                                    \
      "NVN storage descriptor without a size word on more than 8 MiB mapped: bound cut at 8 MiB (S16.16 M-5)")         \
    /* Textures (texture_cache.h; S15.75, S16.16 M-6). */                                                              \
    X(ViewIndexPastPool, Textures, "view_index_past_pool", true,                                                       \
      "image view index past the pool limit: the null view is bound (S15.75)")                                         \
    X(SamplerIndexPastPool, Textures, "sampler_index_past_pool", true,                                                 \
      "sampler index past the pool limit: the null sampler is bound (S15.75)")                                         \
    X(ViewNullAddressZero, Textures, "view_null_address_zero", false,                                                  \
      "texture entry with address zero: the null view is bound, how a game says there is no texture")                  \
    X(ViewNullAddressOutOfRange, Textures, "view_null_address_out_of_range", true,                                     \
      "texture entry with an address past 40 bits: the null view is bound (S16.16 M-6)")                               \
    X(ViewNullUnmapped, Textures, "view_null_unmapped", true,                                                          \
      "texture entry whose address and image are not mapped: the null view is bound (S16.16 M-6)")                     \
    X(ViewNullNoImage, Textures, "view_null_no_image", true,                                                           \
      "texture entry for which no image could be found or inserted: the null view is bound (S16.16 M-6)")              \
    /* Draws and dispatches refused (vk_rasterizer.cpp; the skips of an asynchronous build are not refusals). */        \
    X(DrawNoPipeline, Rejections, "draw_no_pipeline", true, "draw refused: no pipeline and nothing deferred")           \
    X(DrawConfigure, Rejections, "draw_configure", true,                                                               \
      "draw refused by the pipeline configuration or by the mesh draw limits")                                         \
    X(DrawException, Rejections, "draw_exception", true, "draw refused: descriptor binding threw")                     \
    X(DispatchNoPipeline, Rejections, "dispatch_no_pipeline", true, "dispatch refused: no pipeline")                   \
    X(DispatchConfigure, Rejections, "dispatch_configure", true, "dispatch refused by the pipeline configuration")      \
    X(DispatchGridLimit, Rejections, "dispatch_grid_limit", true,                                                      \
      "dispatch refused: the grid is larger than the host's maximum work group count")

enum class HealthSign : u32 {
#define VIDEO_HEALTH_SIGN_ENUM(id, group, name, weighs, description) id,
    VIDEO_HEALTH_SIGNS(VIDEO_HEALTH_SIGN_ENUM)
#undef VIDEO_HEALTH_SIGN_ENUM
};

struct HealthSignEntry {
    HealthSign id;
    HealthGroup group;
    std::string_view name;
    bool weighs;
    std::string_view description;
};

inline constexpr std::array HEALTH_SIGNS{
#define VIDEO_HEALTH_SIGN_ROW(id, group, name, weighs, description)                                                    \
    HealthSignEntry{HealthSign::id, HealthGroup::group, name, weighs, description},
    VIDEO_HEALTH_SIGNS(VIDEO_HEALTH_SIGN_ROW)
#undef VIDEO_HEALTH_SIGN_ROW
};

inline constexpr size_t NUM_HEALTH_SIGNS = HEALTH_SIGNS.size();

[[nodiscard]] constexpr const HealthSignEntry& EntryOf(HealthSign id) noexcept {
    return HEALTH_SIGNS[static_cast<size_t>(id)];
}

[[nodiscard]] constexpr std::string_view GroupName(HealthGroup group) noexcept {
    switch (group) {
    case HealthGroup::Storage:
        return "storage";
    case HealthGroup::Textures:
        return "textures";
    case HealthGroup::Rejections:
        return "rejections";
    }
    return "unknown";
}

namespace HealthDetail {
constexpr bool ListIsConsistent() {
    for (size_t index = 0; index < NUM_HEALTH_SIGNS; ++index) {
        const HealthSignEntry& entry = HEALTH_SIGNS[index];
        // In enum order (EntryOf indexes the table), a name and a description each, no name repeated, a known group.
        if (static_cast<size_t>(entry.id) != index || entry.name.empty() || entry.description.empty() ||
            GroupName(entry.group) == "unknown") {
            return false;
        }
        for (const char c : entry.name) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
                return false;
            }
        }
        for (size_t other = 0; other < index; ++other) {
            if (HEALTH_SIGNS[other].name == entry.name) {
                return false;
            }
        }
    }
    return true;
}
} // namespace HealthDetail
static_assert(HealthDetail::ListIsConsistent(),
              "every health sign needs a lower_snake_case name of its own, a group and a description, in enum order");

/// The session totals. Reset by BeginHealthSession, while no producer of the game runs.
inline std::array<std::atomic<u64>, NUM_HEALTH_SIGNS> health_signs{};
/// Per entry of Shader::DEGRADATIONS: programs of the session that have it, and its occurrences summed over them.
inline std::array<std::atomic<u64>, Shader::NUM_DEGRADATIONS> health_degradation_programs{};
inline std::array<std::atomic<u64>, Shader::NUM_DEGRADATIONS> health_degradation_occurrences{};
/// Programs of the session with at least one entry said (the "programs said" of the block).
inline std::atomic<u64> health_programs_said{};

/// Whether a session began and its block was not printed yet: a shutdown without a game (a load that failed before
/// the session began, a second shutdown) prints nothing instead of the previous game's block again.
inline std::atomic<bool> health_session_open{false};

/// Per program hash of the session, the count of each entry of Shader::DEGRADATIONS said for it so far: the largest
/// any of its translations gave (R5-B1, docs/architecture-plan.md 12.6.13). The same program has another Info in
/// another pipeline (environment, constant buffer variants), so the first one seen cannot stand for all of them; the
/// variants repeat almost all of their occurrences, so a sum would count one point of the code once per pipeline. The
/// maximum is the same whatever order the pipelines are built in.
struct HealthProgramLedger {
    std::mutex mutex;
    std::unordered_map<u64, std::array<u32, Shader::NUM_DEGRADATIONS>> programs;
};
inline HealthProgramLedger health_program_ledger;

/// Counts `n` occurrences of a sign and returns the session total after them. Only inside a failing branch (above).
inline u64 NoteHealth(HealthSign sign, u64 n = 1) noexcept {
    return health_signs[static_cast<size_t>(sign)].fetch_add(n, std::memory_order_relaxed) + n;
}

/// What the translation gave up for one program (R4), folded into the session by program and by entry, keeping the
/// largest count (HealthProgramLedger): a count above the stored one raises the session's occurrences by the difference,
/// and the entry's programs by one when the stored count was zero; a hash counts once in "programs said", the first time
/// any entry is nonzero. The entries said are those NoteProgramDegradations says (Shader::DegradationSaidFor). A program
/// with nothing to say does not take the lock.
inline void NoteProgramHealth(const Shader::Info& info, u64 unique_hash, bool native) {
    if (!Shader::WorstDegradation(info, native)) {
        return;
    }
    std::scoped_lock lock{health_program_ledger.mutex};
    // A new hash starts with every count at zero (the array is value-initialized).
    std::array<u32, Shader::NUM_DEGRADATIONS>& stored =
        health_program_ledger.programs.try_emplace(unique_hash).first->second;
    bool said_before = false;
    bool said_now = false;
    for (size_t index = 0; index < Shader::NUM_DEGRADATIONS; ++index) {
        const Shader::DegradationEntry& entry = Shader::DEGRADATIONS[index];
        const u32 count = Shader::DegradationSaidFor(entry.id, native) ? Shader::DegradationCount(info, entry.id) : 0U;
        said_before = said_before || stored[index] != 0;
        if (count > stored[index]) {
            if (stored[index] == 0) {
                health_degradation_programs[index].fetch_add(1, std::memory_order_relaxed);
            }
            health_degradation_occurrences[index].fetch_add(count - stored[index], std::memory_order_relaxed);
            stored[index] = count;
        }
        said_now = said_now || stored[index] != 0;
    }
    if (said_now && !said_before) {
        health_programs_said.fetch_add(1, std::memory_order_relaxed);
    }
}

/// A new game session: every total and the ledger start again. Called by BackStats::BeginSession, before any producer
/// of the game exists.
inline void BeginHealthSession() {
    for (auto& sign : health_signs) {
        sign.store(0, std::memory_order_relaxed);
    }
    for (size_t index = 0; index < Shader::NUM_DEGRADATIONS; ++index) {
        health_degradation_programs[index].store(0, std::memory_order_relaxed);
        health_degradation_occurrences[index].store(0, std::memory_order_relaxed);
    }
    health_programs_said.store(0, std::memory_order_relaxed);
    {
        std::scoped_lock lock{health_program_ledger.mutex};
        health_program_ledger.programs.clear();
    }
    health_session_open.store(true, std::memory_order_relaxed);
}

/// Ends the session for the report: true once per session begun (ReportHealth prints only then).
[[nodiscard]] inline bool CloseHealthSession() {
    return health_session_open.exchange(false, std::memory_order_relaxed);
}

struct HealthSnapshot {
    std::array<u64, NUM_HEALTH_SIGNS> signs{};
    std::array<u64, Shader::NUM_DEGRADATIONS> programs{};
    std::array<u64, Shader::NUM_DEGRADATIONS> occurrences{};
    u64 programs_said{};
};

[[nodiscard]] inline HealthSnapshot TakeHealthSnapshot() {
    HealthSnapshot snapshot;
    for (size_t index = 0; index < NUM_HEALTH_SIGNS; ++index) {
        snapshot.signs[index] = health_signs[index].load(std::memory_order_relaxed);
    }
    for (size_t index = 0; index < Shader::NUM_DEGRADATIONS; ++index) {
        snapshot.programs[index] = health_degradation_programs[index].load(std::memory_order_relaxed);
        snapshot.occurrences[index] = health_degradation_occurrences[index].load(std::memory_order_relaxed);
    }
    snapshot.programs_said = health_programs_said.load(std::memory_order_relaxed);
    return snapshot;
}

/// The text of the [Health] block, one string per log line (docs/architecture-plan.md 12.6.6 item 2):
///   [Health] session summary: signs that weigh and are not zero: N (storage a, textures b, rejections c, translation image d)
///   [Health] translation: programs said P; image: name=programs/occurrences ...; precision: ...; informational: ...
///   [Health] storage: name=count ...
///   [Health] textures: name=count ...
///   [Health] rejections: name=count ...
/// N counts signs, not occurrences: a weighing sign that is not zero, and in translation an image entry with a program.
/// A group with no sign other than zero prints "none" (a severity of the translation too; the whole translation line is
/// "none" when no program said anything).
[[nodiscard]] inline std::vector<std::string> FormatHealth(const HealthSnapshot& snapshot) {
    constexpr std::array groups{HealthGroup::Storage, HealthGroup::Textures, HealthGroup::Rejections};
    std::array<u64, groups.size()> weighing{};
    std::array<std::string, groups.size()> group_text;
    for (size_t index = 0; index < NUM_HEALTH_SIGNS; ++index) {
        const HealthSignEntry& entry = HEALTH_SIGNS[index];
        const u64 count = snapshot.signs[index];
        if (count == 0) {
            continue;
        }
        const size_t group = static_cast<size_t>(entry.group);
        if (entry.weighs) {
            ++weighing[group];
        }
        group_text[group] += ' ';
        group_text[group] += entry.name;
        group_text[group] += '=';
        group_text[group] += std::to_string(count);
    }
    constexpr std::array severities{Shader::DegradationSeverity::Image, Shader::DegradationSeverity::Precision,
                                    Shader::DegradationSeverity::Informational};
    std::array<std::string, severities.size()> severity_text;
    u64 image_entries = 0;
    for (size_t index = 0; index < Shader::NUM_DEGRADATIONS; ++index) {
        if (snapshot.programs[index] == 0) {
            continue;
        }
        const Shader::DegradationEntry& entry = Shader::DEGRADATIONS[index];
        // severities is in the reverse order of the enum (Image first).
        std::string& text = severity_text[severities.size() - 1 - static_cast<size_t>(entry.severity)];
        if (entry.severity == Shader::DegradationSeverity::Image) {
            ++image_entries;
        }
        text += ' ';
        text += entry.name;
        text += '=';
        text += std::to_string(snapshot.programs[index]);
        text += '/';
        text += std::to_string(snapshot.occurrences[index]);
    }
    const u64 total = weighing[0] + weighing[1] + weighing[2] + image_entries;
    std::vector<std::string> lines;
    lines.push_back("[Health] session summary: signs that weigh and are not zero: " + std::to_string(total) +
                    " (storage " + std::to_string(weighing[0]) + ", textures " + std::to_string(weighing[1]) +
                    ", rejections " + std::to_string(weighing[2]) + ", translation image " +
                    std::to_string(image_entries) + ")");
    if (snapshot.programs_said == 0) {
        lines.push_back("[Health] translation: none");
    } else {
        std::string line = "[Health] translation: programs said " + std::to_string(snapshot.programs_said);
        for (size_t index = 0; index < severities.size(); ++index) {
            line += "; ";
            line += Shader::SeverityName(severities[index]);
            line += ':';
            line += severity_text[index].empty() ? std::string{" none"} : severity_text[index];
        }
        lines.push_back(std::move(line));
    }
    for (size_t index = 0; index < groups.size(); ++index) {
        lines.push_back("[Health] " + std::string{GroupName(groups[index])} + ':' +
                        (group_text[index].empty() ? std::string{" none"} : group_text[index]));
    }
    return lines;
}

/// Logs the block of the session (health.cpp; System::ShutdownMainProcess, once the producers are joined), once per
/// session begun (CloseHealthSession).
void ReportHealth();

} // namespace VideoCommon
