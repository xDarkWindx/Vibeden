// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <locale>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

// docs/speed-round.md V4.3, statistics only: what loading and building shader pipelines costs, and the log lines that
// say it. Pure (integers, strings, atomics and steady_clock; no Vulkan, no log), so that the tests run THE lines and THE
// counters the emulator uses (src/tests/video_core/shader_build_stats.cpp, built by tools/frame-stats-harness).
//
// Threads: a build is measured by the thread that runs it (Scope, StageTimer: thread-local, never shared). The totals
// are relaxed atomics in BackStats::shared.shader_builds, written by the back thread, the translation and pipeline
// workers and the Vulkan worker, and taken by the back thread's 4 s report. Nothing here takes a lock. The caller logs the
// line a function returns, from its own thread.
namespace VideoCommon::ShaderBuildStats {

/// A decimal number with `digits` after the point, always with a dot (the log is read by tools/perf-report).
[[nodiscard]] inline std::string Fixed(double value, int digits) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed);
    out.precision(digits);
    out << value;
    return out.str();
}

/// V4.3 item 1: one load of the disk pipeline cache (PipelineCache::LoadDiskResources), one line per run.
struct LoadTotals {
    std::uint64_t records{};        ///< Records read from the file (pipelines of every kind)
    std::uint64_t graphics_built{}; ///< Queued and ended with a pipeline
    std::uint64_t compute_built{};
    std::uint64_t failed{};         ///< Queued and ended without a pipeline (refused or failed)
    std::uint64_t stale{};          ///< Skipped: written by another translation (FileEnvironment::IsStale)
    std::uint64_t device{};         ///< Skipped: the key needs a dynamic state or feature this device lacks, or the reverse
    std::uint64_t duplicates{};     ///< Skipped: the same graphics key twice
    double seconds{};               ///< From the start of the load to the end of the last build
    std::uint64_t threads{};        ///< Pipeline workers that built them
    bool stopped{};                 ///< The load was asked to stop before the end
    // docs/speed-round.md V7.2 item 3: what the load did with the file (video_core/pipeline_cache_compaction.h).
    enum class File : std::uint8_t {
        NotReported,     ///< Nothing said (a backend that does not compact)
        None,            ///< There was no file to read (first run, or the file was dropped for its version)
        NothingToRemove, ///< Read whole; no record to remove
        Rewritten,       ///< Rewritten without the removed records
        NotRewritten,    ///< Not rewritten, for `reason`
        RewriteFailed,   ///< The rewrite failed (an error line says why); the old file is kept
    };
    File file{File::NotReported};
    std::string_view reason{};         ///< NotRewritten: why (PipelineCacheCompaction::Reason*)
    std::uint64_t removed{};           ///< Rewritten: records removed (the three below)
    std::uint64_t removed_failed{};
    std::uint64_t removed_stale{};
    std::uint64_t removed_duplicates{};
    std::uint64_t bytes_before{};      ///< The file's size as read
    std::uint64_t bytes_after{};       ///< Rewritten: its size after
};

/// `[Shaders] load: ...`, printed always (statistics on or off): it is one line per run.
[[nodiscard]] inline std::string FormatLoad(const LoadTotals& t) {
    std::string text = "[Shaders] load: " + std::to_string(t.records) + " records read; " +
                       std::to_string(t.graphics_built) + " graphics and " + std::to_string(t.compute_built) +
                       " compute pipelines built, " + std::to_string(t.failed) + " failed; skipped " +
                       std::to_string(t.stale) + " by an older translation, " + std::to_string(t.device) +
                       " by a device feature, " + std::to_string(t.duplicates) + " duplicate keys; " +
                       Fixed(t.seconds, 2) + " s on " + std::to_string(t.threads) + " threads";
    if (t.stopped) {
        text += "; stopped before the end";
    }
    // V7.2 item 3, at the end so the fields before it read as before.
    const std::string before = std::to_string(t.bytes_before) + " bytes";
    switch (t.file) {
    case LoadTotals::File::NotReported:
        break;
    case LoadTotals::File::None:
        text += "; no cache file";
        break;
    case LoadTotals::File::NothingToRemove:
        text += "; file kept, no record to remove, " + before;
        break;
    case LoadTotals::File::Rewritten:
        text += "; file rewritten without " + std::to_string(t.removed) + " records (" +
                std::to_string(t.removed_failed) + " failed, " + std::to_string(t.removed_stale) +
                " by an older translation, " + std::to_string(t.removed_duplicates) + " duplicate keys), " +
                std::to_string(t.bytes_before) + " -> " + std::to_string(t.bytes_after) + " bytes";
        break;
    case LoadTotals::File::NotRewritten:
        text += "; file not rewritten (" + std::string{t.reason} + "), " + before;
        break;
    case LoadTotals::File::RewriteFailed:
        text += "; file not rewritten: the rewrite failed (the error above), the old file is kept, " + before;
        break;
    }
    return text;
}

/// V4.3 items 2 to 4: what is measured. A build is timed by the thread that runs it, from the start of its scope to its
/// end; a driver compile is a stage of the build when it runs inside one (a translation worker, the load) and an event
/// of its own when it runs on a pipeline worker after the build queued it (the back thread's graphics and compute).
enum class Event : std::uint8_t {
    GraphicsSync,   ///< A graphics pipeline built on the back thread (its driver compile is queued to a pipeline worker)
    GraphicsWorker, ///< A native graphics pipeline translated and compiled on a translation worker
    Compute,        ///< A compute pipeline built on the back thread (its driver compile is queued to a pipeline worker)
    NewProgram,     ///< A program met for the first time on the back thread: its environment (native: the lowering)
    GraphicsDriver, ///< vkCreateGraphicsPipelines on a pipeline worker, outside a build above
    ComputeDriver,  ///< vkCreateComputePipelines on a pipeline worker, outside a build above
    GraphicsWait,   ///< The Vulkan worker waited for a graphics pipeline's driver compile before a draw
    ComputeWait,    ///< The Vulkan worker waited for a compute pipeline's driver compile before a dispatch
    Load,           ///< A build of the disk cache load: not counted here (the load line says it)
    Count
};
inline constexpr std::size_t EventCount = static_cast<std::size_t>(Event::Count);

enum class Stage : std::uint8_t {
    Environment, ///< The environments of the programs (GetGraphicsEnvironments, ComputeEnvironment)
    Translation, ///< Control flow graph and translation to the IR (TranslateProgram, MergeDualVertexPrograms)
    Spirv,       ///< Runtime info and SPIR-V emission (EmitSPIRV)
    Module,      ///< vkCreateShaderModule (BuildShader) and the shader save
    Driver,      ///< vkCreateGraphicsPipelines or vkCreateComputePipelines
    Count
};
inline constexpr std::size_t StageCount = static_cast<std::size_t>(Stage::Count);

/// Above this a build, a driver compile or a wait gets its own `[Shaders] slow:` line (strictly above).
inline constexpr std::uint64_t SlowNs = 50'000'000;
/// At most this many `[Shaders] slow:` lines per game session; the rest are counted.
inline constexpr std::uint64_t SlowLineLimit = 200;
/// Programs named per build: the graphics stages (Maxwell::MaxShaderProgram).
inline constexpr std::size_t MaxPrograms = 6;

[[nodiscard]] constexpr std::string_view Name(Event event) {
    switch (event) {
    case Event::GraphicsSync:
        return "graphics-sync";
    case Event::GraphicsWorker:
        return "graphics-worker";
    case Event::Compute:
        return "compute";
    case Event::NewProgram:
        return "new-program";
    case Event::GraphicsDriver:
        return "graphics-driver";
    case Event::ComputeDriver:
        return "compute-driver";
    case Event::GraphicsWait:
        return "graphics-wait";
    case Event::ComputeWait:
        return "compute-wait";
    case Event::Load:
        return "load";
    case Event::Count:
        break;
    }
    return "unknown";
}

/// The thread an event runs on, as the slow line names it.
[[nodiscard]] constexpr std::string_view ThreadName(Event event) {
    switch (event) {
    case Event::GraphicsSync:
    case Event::Compute:
    case Event::NewProgram:
        return "back thread";
    case Event::GraphicsWorker:
        return "translation worker";
    case Event::GraphicsDriver:
    case Event::ComputeDriver:
    case Event::Load:
        return "pipeline worker";
    case Event::GraphicsWait:
    case Event::ComputeWait:
        return "Vulkan worker";
    case Event::Count:
        break;
    }
    return "unknown thread";
}

[[nodiscard]] constexpr bool IsWait(Event event) {
    return event == Event::GraphicsWait || event == Event::ComputeWait;
}

/// One build, driver compile or wait, as measured by its thread.
struct Build {
    Event event{};
    std::array<std::uint64_t, MaxPrograms> programs{};
    std::size_t num_programs{};
    std::array<std::uint64_t, StageCount> stage_ns{};
    std::uint64_t total_ns{};

    void AddProgram(std::uint64_t hash) {
        if (hash != 0 && num_programs < programs.size()) {
            programs[num_programs++] = hash;
        }
    }
    void AddPrograms(std::span<const std::uint64_t> hashes) {
        for (const std::uint64_t hash : hashes) {
            AddProgram(hash);
        }
    }
};

struct EventCounters {
    std::atomic<std::uint64_t> count{};
    std::atomic<std::uint64_t> total_ns{};
    std::atomic<std::uint64_t> max_ns{};
    std::array<std::atomic<std::uint64_t>, StageCount> stage_ns{};
};

/// The shared totals (BackStats::shared.shader_builds).
struct Counters {
    std::array<EventCounters, EventCount> events{};
    std::atomic<std::uint64_t> slow{};           ///< Events above SlowNs since the last report (taken)
    std::atomic<std::uint64_t> slow_lines{};     ///< Slow lines claimed this session (the limit; not taken)
    std::atomic<std::uint64_t> slow_over_limit{}; ///< Slow events past the limit this session (not taken)

    /// A new game session (BackStats::BeginSession, before any producer runs).
    void Reset() {
        for (EventCounters& e : events) {
            e.count.store(0, std::memory_order_relaxed);
            e.total_ns.store(0, std::memory_order_relaxed);
            e.max_ns.store(0, std::memory_order_relaxed);
            for (std::atomic<std::uint64_t>& stage : e.stage_ns) {
                stage.store(0, std::memory_order_relaxed);
            }
        }
        slow.store(0, std::memory_order_relaxed);
        slow_lines.store(0, std::memory_order_relaxed);
        slow_over_limit.store(0, std::memory_order_relaxed);
    }
};

inline void StoreMax(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
    std::uint64_t current = counter.load(std::memory_order_relaxed);
    while (value > current && !counter.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
    }
}

/// `[Shaders] slow: ...`: one build, driver compile or wait above SlowNs; `line` is its number in the session.
[[nodiscard]] inline std::string FormatSlow(const Build& b, std::uint64_t line) {
    const auto ms = [](std::uint64_t ns) { return Fixed(static_cast<double>(ns) / 1e6, 1); };
    std::string text = "[Shaders] slow: " + std::string{Name(b.event)} + " " + ms(b.total_ns) + " ms on the " +
                       std::string{ThreadName(b.event)} + "; programs";
    if (b.num_programs == 0) {
        text += " none";
    }
    static constexpr char Hex[] = "0123456789abcdef";
    for (std::size_t i = 0; i < b.num_programs; ++i) {
        std::string hash(16, '0');
        for (int digit = 15; digit >= 0; --digit) {
            hash[static_cast<std::size_t>(digit)] = Hex[(b.programs[i] >> (4 * (15 - digit))) & 0xf];
        }
        text += " " + hash;
    }
    if (IsWait(b.event)) {
        text += "; a wait, no stages";
    } else {
        const auto at = [&b](Stage stage) { return b.stage_ns[static_cast<std::size_t>(stage)]; };
        text += "; environment " + ms(at(Stage::Environment)) + " ms, translation " + ms(at(Stage::Translation)) +
                " ms, SPIR-V " + ms(at(Stage::Spirv)) + " ms, module " + ms(at(Stage::Module)) + " ms, driver " +
                ms(at(Stage::Driver)) + " ms";
    }
    text += "; slow line " + std::to_string(line) + " of at most " + std::to_string(SlowLineLimit) + " this session";
    return text;
}

/// Adds one measured build, driver compile or wait to the totals. Returns the slow line to print, if it is above
/// SlowNs and within the session's limit. A load build is not counted (the load line has it).
[[nodiscard]] inline std::optional<std::string> Record(Counters& counters, const Build& b) {
    if (b.event == Event::Load || b.event == Event::Count) {
        return std::nullopt;
    }
    EventCounters& e = counters.events[static_cast<std::size_t>(b.event)];
    e.count.fetch_add(1, std::memory_order_relaxed);
    e.total_ns.fetch_add(b.total_ns, std::memory_order_relaxed);
    StoreMax(e.max_ns, b.total_ns);
    for (std::size_t stage = 0; stage < StageCount; ++stage) {
        if (b.stage_ns[stage] != 0) {
            e.stage_ns[stage].fetch_add(b.stage_ns[stage], std::memory_order_relaxed);
        }
    }
    if (b.total_ns <= SlowNs) {
        return std::nullopt;
    }
    counters.slow.fetch_add(1, std::memory_order_relaxed);
    const std::uint64_t claimed = counters.slow_lines.fetch_add(1, std::memory_order_relaxed);
    if (claimed >= SlowLineLimit) {
        counters.slow_over_limit.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    return FormatSlow(b, claimed + 1);
}

[[nodiscard]] inline std::uint64_t NowNs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

/// The build the calling thread is measuring, or null (always null with the statistics off: no Scope is active).
inline thread_local Build* current = nullptr;

/// Measures one build on the calling thread, from construction to Finish. Inert when `enabled` is false. Nested scopes
/// restore the outer one. A scope left without Finish (an exception) records nothing.
class Scope {
public:
    Scope(bool enabled, Event event) : active{enabled} {
        if (!active) {
            return;
        }
        build.event = event;
        previous = current;
        current = &build;
        start = NowNs();
    }
    ~Scope() {
        if (active) {
            current = previous;
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    void AddPrograms(std::span<const std::uint64_t> hashes) {
        if (active) {
            build.AddPrograms(hashes);
        }
    }
    void AddProgram(std::uint64_t hash) {
        if (active) {
            build.AddProgram(hash);
        }
    }

    /// Ends the measure and records it (once); the slow line to print, if any.
    [[nodiscard]] std::optional<std::string> Finish(Counters& counters) {
        if (!active) {
            return std::nullopt;
        }
        active = false;
        current = previous;
        build.total_ns = NowNs() - start;
        return Record(counters, build);
    }

private:
    bool active;
    Build build{};
    Build* previous{};
    std::uint64_t start{};
};

/// Times one stage of the build the calling thread is measuring; does nothing (not even read the clock) without one.
class StageTimer {
public:
    explicit StageTimer(Stage stage_) : build{current}, stage{stage_}, start{build != nullptr ? NowNs() : 0} {}
    ~StageTimer() {
        Stop();
    }
    StageTimer(const StageTimer&) = delete;
    StageTimer& operator=(const StageTimer&) = delete;

    void Stop() {
        if (build != nullptr) {
            build->stage_ns[static_cast<std::size_t>(stage)] += NowNs() - start;
            build = nullptr;
        }
    }

private:
    Build* build;
    Stage stage;
    std::uint64_t start;
};

/// A driver compile of `ns` that ended on the calling thread: the Driver stage of the build it measures, if any (a
/// translation worker; a load build); otherwise an event of its own (`event`: GraphicsDriver or ComputeDriver).
[[nodiscard]] inline std::optional<std::string> NoteDriver(Counters& counters, Event event,
                                                           std::span<const std::uint64_t> programs, std::uint64_t ns) {
    if (current != nullptr) {
        current->stage_ns[static_cast<std::size_t>(Stage::Driver)] += ns;
        return std::nullopt;
    }
    Build b{.event = event};
    b.AddPrograms(programs);
    b.stage_ns[static_cast<std::size_t>(Stage::Driver)] = ns;
    b.total_ns = ns;
    return Record(counters, b);
}

/// desenho-tecnico-ui-temas.md 8.4 item 5: the waits of the Vulkan worker for a pipeline's driver compile, counted with
/// the statistics on or off, for the frontend's shader light (it reads the total at the status bar cadence and keeps the
/// difference). Relaxed: a count, no order with anything. Cost: one relaxed add, only on the path where the worker found
/// the pipeline unbuilt under build_mutex and is about to block on the condition variable (a lock and a wait for a driver
/// compile, milliseconds); the common path, a built pipeline, never reaches it.
inline std::atomic<std::uint64_t> pipeline_waits{0};
inline void NotePipelineWait() noexcept {
    pipeline_waits.fetch_add(1, std::memory_order_relaxed);
}
[[nodiscard]] inline std::uint64_t PipelineWaits() noexcept {
    return pipeline_waits.load(std::memory_order_relaxed);
}

/// A wait of `ns` of the Vulkan worker for a driver compile (`event`: GraphicsWait or ComputeWait).
[[nodiscard]] inline std::optional<std::string> NoteWait(Counters& counters, Event event,
                                                         std::span<const std::uint64_t> programs, std::uint64_t ns) {
    Build b{.event = event};
    b.AddPrograms(programs);
    b.total_ns = ns;
    return Record(counters, b);
}

/// One report window, taken from the counters (the session's slow line counts are read, not taken).
struct Totals {
    struct PerEvent {
        std::uint64_t count{};
        std::uint64_t total_ns{};
        std::uint64_t max_ns{};
        std::array<std::uint64_t, StageCount> stage_ns{};
    };
    std::array<PerEvent, EventCount> events{};
    std::uint64_t slow{};
    std::uint64_t slow_lines{};
    std::uint64_t slow_over_limit{};
};

[[nodiscard]] inline Totals Take(Counters& counters) {
    Totals t;
    for (std::size_t i = 0; i < EventCount; ++i) {
        EventCounters& e = counters.events[i];
        t.events[i].count = e.count.exchange(0, std::memory_order_relaxed);
        t.events[i].total_ns = e.total_ns.exchange(0, std::memory_order_relaxed);
        t.events[i].max_ns = e.max_ns.exchange(0, std::memory_order_relaxed);
        for (std::size_t stage = 0; stage < StageCount; ++stage) {
            t.events[i].stage_ns[stage] = e.stage_ns[stage].exchange(0, std::memory_order_relaxed);
        }
    }
    t.slow = counters.slow.exchange(0, std::memory_order_relaxed);
    t.slow_lines = std::min(counters.slow_lines.load(std::memory_order_relaxed), SlowLineLimit);
    t.slow_over_limit = counters.slow_over_limit.load(std::memory_order_relaxed);
    return t;
}

/// `Shader builds: ...`, one line in each 4 s report of the back thread (statistics on): per event the count, the
/// milliseconds and the longest, and per build the milliseconds by stage.
[[nodiscard]] inline std::string FormatPeriodic(const Totals& t) {
    const auto ms = [](std::uint64_t ns) { return Fixed(static_cast<double>(ns) / 1e6, 1); };
    const auto event_text = [&](Event event, bool stages) {
        const Totals::PerEvent& e = t.events[static_cast<std::size_t>(event)];
        std::string text = std::string{Name(event)} + " " + std::to_string(e.count) + " in " + ms(e.total_ns) +
                           " ms (max " + ms(e.max_ns) + " ms";
        if (stages) {
            const auto at = [&e](Stage stage) { return e.stage_ns[static_cast<std::size_t>(stage)]; };
            text += "; environment " + ms(at(Stage::Environment)) + ", translation " + ms(at(Stage::Translation)) +
                    ", SPIR-V " + ms(at(Stage::Spirv)) + ", module " + ms(at(Stage::Module)) + ", driver " +
                    ms(at(Stage::Driver)) + " ms";
        }
        return text + ")";
    };
    return "Shader builds: " + event_text(Event::GraphicsSync, true) + ", " + event_text(Event::GraphicsWorker, true) +
           ", " + event_text(Event::Compute, true) + ", " + event_text(Event::NewProgram, false) +
           "; driver compiles outside a build: " + event_text(Event::GraphicsDriver, false) + ", " +
           event_text(Event::ComputeDriver, false) + "; Vulkan worker waits: " + event_text(Event::GraphicsWait, false) +
           ", " + event_text(Event::ComputeWait, false) + "; slow (over " + std::to_string(SlowNs / 1'000'000) +
           " ms) " + std::to_string(t.slow) + "; slow lines this session " + std::to_string(t.slow_lines) +
           ", over the limit of " + std::to_string(SlowLineLimit) + " " + std::to_string(t.slow_over_limit);
}

} // namespace VideoCommon::ShaderBuildStats
