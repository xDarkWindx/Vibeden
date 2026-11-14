// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Completion cadence of RendererVulkan::Composite on the CPU (docs/frame-stats-design.md).
//
// Pure logic, on purpose: no Vulkan, no log, no real clock, no real file system, and no global
// state. The clock, the mutex and the file system are parameters, so the tests drive every
// ordering and every error deterministically. The glue (frame_stats_session.cpp) supplies the real
// ones.
//
// What an interval is: the wall-clock difference between two consecutive stamps taken at the end
// of Composite. It is the CPU-side completion cadence of the host's real frames, not GPU time, not
// the hand-over to the present queue and not the display time (section 8.1).

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace VideoCommon::FrameStats {

using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

/// A window closes on the interval that makes it last at least the session's window (exactly that long closes). The
/// window is the Debug option's, read once when the session begins (docs/ocarina-walk-design.md 21); these are its default
/// and its range, in seconds.
inline constexpr u32 kDefaultWindowSeconds = 4;
inline constexpr u32 kMinWindowSeconds = 1;
inline constexpr u32 kMaxWindowSeconds = 30;
inline constexpr u64 kDefaultWindowUs = u64{kDefaultWindowSeconds} * 1'000'000;
/// Samples per FrameLog block (512 KiB): no vector that reallocates and copies inside a frame.
inline constexpr std::size_t kBlockSamples = 65536;
/// Most samples the CSV keeps (32 MiB). Past it samples are counted, never cut silently.
inline constexpr u64 kMaxSamples = u64{1} << 22;
/// Most bytes of the title in the CSV file name.
inline constexpr std::size_t kTitleBytes = 48;
/// Most name suffixes tried when the CSV name already exists (-2 .. -99).
inline constexpr int kMaxNameSuffix = 99;

// ---------------------------------------------------------------------------------------------
// Statistics of one window. Ranks are integers: 0.99 * n in floating point is not exact.
// ---------------------------------------------------------------------------------------------

/// 1-based rank of the 99th percentile (nearest rank, rounded up): ceil(99 n / 100).
[[nodiscard]] constexpr u64 RankP99(u64 n) {
    return (99 * n + 99) / 100;
}

/// Number of worst intervals the 1% low averages: max(1, ceil(n / 100)).
[[nodiscard]] constexpr u64 WorstCount(u64 n) {
    return std::max<u64>(1, (n + 99) / 100);
}

struct Summary {
    u64 n{};           ///< Intervals
    u64 sum{};         ///< Sum of the intervals (us)
    u64 median{};      ///< sorted[n / 2] (the upper median for even n)
    u64 p99{};         ///< sorted[RankP99(n) - 1]
    u64 max{};
    u64 k{};           ///< WorstCount(n)
    u64 sum_worst{};   ///< Sum of the k largest intervals
    u64 over_2x{};     ///< Intervals strictly greater than 2 * median
    u64 limit_2x{};    ///< 2 * median
    bool operator==(const Summary&) const = default;
};

/// Statistics of a set of intervals (us); empty for no intervals.
[[nodiscard]] inline std::optional<Summary> Summarize(const std::vector<u64>& intervals) {
    if (intervals.empty()) {
        return std::nullopt;
    }
    std::vector<u64> sorted{intervals};
    std::sort(sorted.begin(), sorted.end());
    Summary s;
    s.n = sorted.size();
    for (const u64 d : sorted) {
        s.sum += d;
    }
    s.median = sorted[s.n / 2];
    s.p99 = sorted[RankP99(s.n) - 1];
    s.max = sorted.back();
    s.k = WorstCount(s.n);
    for (u64 i = 0; i < s.k; ++i) {
        s.sum_worst += sorted[s.n - 1 - i];
    }
    s.limit_2x = 2 * s.median;
    for (const u64 d : sorted) {
        if (d > s.limit_2x) {
            ++s.over_2x;
        }
    }
    return s;
}

struct WindowResult {
    u32 index{};      ///< 1, 2, ...
    bool partial{};   ///< Closed by the end of the session
    u64 duration{};   ///< us; equals the sum of the intervals by construction
    Summary stats{};
    bool operator==(const WindowResult&) const = default;
};

/// Groups intervals into windows. The first stamp of the session opens window 1 (no interval
/// precedes it); an interval belongs to the window in which it ends; the interval that makes
/// `t - open >= window_us` closes the window and the next one opens at that stamp.
class WindowAccumulator {
public:
    explicit WindowAccumulator(u64 window_us = kDefaultWindowUs) : window_us_{window_us} {}

    /// The session's first stamp (relative time, us).
    void Open(u64 t) {
        open_t_ = t;
    }

    /// An interval ending at the relative time `t`; returns the window it closed, if any.
    [[nodiscard]] std::optional<WindowResult> Add(u64 interval, u64 t) {
        intervals_.push_back(interval);
        if (t - open_t_ < window_us_) {
            return std::nullopt;
        }
        return Close(t, false);
    }

    /// The window left open at the end of the session (nothing if it has no interval).
    [[nodiscard]] std::optional<WindowResult> Flush(u64 last_t) {
        if (intervals_.empty()) {
            return std::nullopt;
        }
        return Close(last_t, true);
    }

    [[nodiscard]] u32 ClosedWindows() const {
        return index_;
    }

private:
    u64 window_us_;
    std::optional<WindowResult> Close(u64 t, bool partial) {
        WindowResult r;
        r.index = ++index_;
        r.partial = partial;
        r.duration = t - open_t_;
        r.stats = *Summarize(intervals_);
        intervals_.clear();
        open_t_ = t;
        return r;
    }

    std::vector<u64> intervals_;
    u64 open_t_{};
    u32 index_{};
};

// ---------------------------------------------------------------------------------------------
// Sample storage: stamps only (8 bytes per frame); an interval is the difference of neighbours,
// so the windows and the CSV derive from the very same numbers.
// ---------------------------------------------------------------------------------------------

class FrameLog {
public:
    /// Allocates the first block now (the session's Begin), not on the first sample.
    FrameLog(std::size_t block_samples, u64 max_samples)
        : block_samples_{block_samples}, max_samples_{max_samples} {
        AddBlock();
    }

    /// False when the sample was past the cap: it is counted, it is not stored.
    bool Append(u64 t) {
        if (size_ >= max_samples_) {
            if (dropped_ == 0) {
                first_dropped_t_ = t;
            }
            ++dropped_;
            return false;
        }
        if (size_ == blocks_.size() * block_samples_) {
            AddBlock();
        }
        blocks_[size_ / block_samples_][size_ % block_samples_] = t;
        ++size_;
        return true;
    }

    [[nodiscard]] u64 At(u64 i) const {
        return blocks_[i / block_samples_][i % block_samples_];
    }
    [[nodiscard]] u64 Size() const {
        return size_;
    }
    [[nodiscard]] u64 Dropped() const {
        return dropped_;
    }
    [[nodiscard]] u64 FirstDroppedT() const {
        return first_dropped_t_;
    }
    [[nodiscard]] std::size_t AllocatedBlocks() const {
        return blocks_.size();
    }

private:
    void AddBlock() {
        blocks_.push_back(std::make_unique<u64[]>(block_samples_));
    }

    std::size_t block_samples_;
    u64 max_samples_;
    std::vector<std::unique_ptr<u64[]>> blocks_;
    u64 size_{};
    u64 dropped_{};
    u64 first_dropped_t_{};
};

// ---------------------------------------------------------------------------------------------
// One session: built by Begin (never zeroed by hand), moved out by End.
// ---------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------
// D2 (docs/ocarina-walk-design.md 12): CPU work of the thread that builds pipelines and uploads
// images, between two consecutive presents. An event counts whole in the interval in which it ends;
// on a tie with the present, the order on the Hub's mutex decides. Kept per session in the Hub.
// ---------------------------------------------------------------------------------------------

enum class WorkKind : u8 {
    PipelineBuilt = 0,   ///< A new graphics pipeline built in the call
    PipelineRefused = 1, ///< The build ended without a pipeline
    PipelineQueued = 2,  ///< Left to a translation worker (not ready in the call)
    ImageUpload = 3,     ///< An image upload from guest memory
    /// docs/speed-round.md V4.3 item 5: a new compute pipeline built on this thread (CreateComputePipeline, built or
    /// refused; its driver compile is queued to a worker and not in the time).
    ComputeBuilt = 4,
};
inline constexpr int kWorkKinds = 5;

/// Count and microseconds per kind of work.
struct WorkTally {
    u64 count[kWorkKinds]{};
    u64 us[kWorkKinds]{};
    void Add(WorkKind kind, u64 duration_us) {
        ++count[static_cast<int>(kind)];
        us[static_cast<int>(kind)] += duration_us;
    }
    void AddAll(const WorkTally& other) {
        for (int i = 0; i < kWorkKinds; ++i) {
            count[i] += other.count[i];
            us[i] += other.us[i];
        }
    }
    bool operator==(const WorkTally&) const = default;
};

/// The worst closed interval of a period and the work that ended in it.
struct WorstInterval {
    u64 duration_us{};
    WorkTally work{};
    bool operator==(const WorstInterval&) const = default;
};

/// Interval lengths the period counts the drops above (strictly greater: 40, 50 and 100 ms).
inline constexpr u64 kDropLimitsUs[3] = {40'000, 50'000, 100'000};

/// One read of the work: the totals of the period, its worst closed interval, the drops.
/// The period's limits are on the time base of the CSV's t_ms and of the windows: microseconds since the session's first
/// present (Walk-B5, docs/ocarina-walk-design.md 20). Before any present there is no such base: `timed` is false and the
/// period has no start, end or duration.
struct WorkPeriod {
    WorkTally totals{};                  ///< Work that ended in the period (after the session's first present)
    /// Work that ended before the session's first present: in no interval and in no period, reported apart (only by the
    /// first read after it, and only when there was some).
    std::optional<WorkTally> before_first_present;
    std::optional<WorstInterval> worst;  ///< Only closed intervals
    bool timed{};                        ///< The session had a present: the limits below exist
    u64 start_t_us{};                    ///< Where the period began, us since the first present
    u64 end_t_us{};                      ///< ... and where it was read
    u64 intervals{};                     ///< Intervals closed in the period
    u64 over[3]{};                       ///< Of those, above each kDropLimitsUs
    bool partial{};                      ///< Read by the end of the session
    /// End only: the work of the interval still open, which no present closed (the tail, from the last present).
    std::optional<WorkTally> open_partial;
    /// End only, when timed: the session's last present, us since the first one. The final period (unread since the last
    /// window, closed intervals included) starts at start_t_us; the tail starts here (Walk-B5, 26).
    u64 last_present_t_us{};
    bool operator==(const WorkPeriod&) const = default;
};

/// Refused pipeline builds by class of message, with the distinct program combinations behind each.
struct RefusalSummary {
    struct Entry {
        std::string message_class;
        u64 count{};
        std::vector<u64> combinations;  ///< Distinct, in the order first seen
        bool operator==(const Entry&) const = default;
    };
    std::vector<Entry> entries;  ///< In the order the classes were first seen
    bool operator==(const RefusalSummary&) const = default;
};

/// The class of a refusal message: every run of digits (and a 0x prefix with its hex digits) becomes
/// one '#', so the same failure on different programs or addresses falls into one class.
[[nodiscard]] inline std::string RefusalClass(const std::string& message) {
    std::string out;
    for (std::size_t i = 0; i < message.size();) {
        const char c = message[i];
        const bool hex_prefix = c == '0' && i + 1 < message.size() && (message[i + 1] == 'x' || message[i + 1] == 'X');
        if (hex_prefix || (c >= '0' && c <= '9')) {
            i += hex_prefix ? 2 : 0;
            while (i < message.size() &&
                   ((message[i] >= '0' && message[i] <= '9') ||
                    (hex_prefix && ((message[i] >= 'a' && message[i] <= 'f') || (message[i] >= 'A' && message[i] <= 'F'))))) {
                ++i;
            }
            out.push_back('#');
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

enum class SkipReason : u8 { NoSwapchainFormat = 0, WindowHidden = 1 };
inline constexpr int kSkipReasons = 2;

struct SessionConfig {
    u32 number{};  ///< The `sessao N` label (chosen by the caller, not by the Hub)
    std::size_t block_samples{kBlockSamples};
    u64 max_samples{kMaxSamples};
    u64 window_us{kDefaultWindowUs};  ///< The window of the FrameStats lines and of the D2 period, for the whole session
};

/// The session's window from the Debug option's value in seconds: the value inside the range, else the default with
/// `in_range` false (the caller logs it: nothing falls back in silence).
struct WindowChoice {
    u64 window_us{kDefaultWindowUs};
    bool in_range{true};
};
[[nodiscard]] inline WindowChoice ChooseWindow(u32 seconds) {
    if (seconds < kMinWindowSeconds || seconds > kMaxWindowSeconds) {
        return WindowChoice{kDefaultWindowUs, false};
    }
    return WindowChoice{u64{seconds} * 1'000'000, true};
}

struct SessionSnapshot {
    u32 number{};
    std::vector<u64> samples;
    std::vector<WindowResult> windows;
    u64 dropped{};
    u64 regressions{};
    u64 skipped[kSkipReasons]{};
    std::size_t allocated_blocks{};
    bool operator==(const SessionSnapshot& o) const {
        return number == o.number && allocated_blocks == o.allocated_blocks && samples == o.samples && windows == o.windows &&
               dropped == o.dropped && regressions == o.regressions &&
               skipped[0] == o.skipped[0] && skipped[1] == o.skipped[1];
    }
};

class Session {
public:
    explicit Session(const SessionConfig& config)
        : number_{config.number}, window_us_{config.window_us}, log_{config.block_samples, config.max_samples},
          windows_{config.window_us} {}

    /// A stamp from the clock (absolute us); false when it went backwards.
    /// The window it closes, if any, is returned through `closed`.
    bool Add(u64 abs, std::optional<WindowResult>& closed) {
        if (!has_first_) {
            has_first_ = true;
            origin_ = abs;
            last_abs_ = abs;
            windows_.Open(0);
            log_.Append(0);
            // D2: the first period starts here (Begin reads no clock). Work before it was kept apart (NoteWork).
            period_start_ = abs;
            return true;
        }
        if (abs < last_abs_) {
            ++regressions_;
            return false;
        }
        const u64 t = abs - origin_;
        const u64 interval = abs - last_abs_;
        last_abs_ = abs;
        log_.Append(t);
        CloseWorkInterval(interval);
        closed = windows_.Add(interval, t);
        if (closed) {
            history_.push_back(*closed);
        }
        return true;
    }

    /// D2: work that ended now, in the open interval and in the period's totals; before the session's first present,
    /// apart from both (Walk-B5): it ended in no interval, and the first period starts at that present.
    void NoteWork(WorkKind kind, u64 duration_us) {
        if (!has_first_) {
            before_first_.Add(kind, duration_us);
            return;
        }
        open_work_.Add(kind, duration_us);
        period_totals_.Add(kind, duration_us);
    }

    /// D2: a refused pipeline build.
    void NoteRefusal(const std::string& message_class, u64 combination) {
        auto it = std::find_if(refusals_.entries.begin(), refusals_.entries.end(),
                               [&](const RefusalSummary::Entry& e) { return e.message_class == message_class; });
        if (it == refusals_.entries.end()) {
            refusals_.entries.push_back({message_class, 0, {}});
            it = refusals_.entries.end() - 1;
        }
        ++it->count;
        if (std::find(it->combinations.begin(), it->combinations.end(), combination) == it->combinations.end()) {
            it->combinations.push_back(combination);
        }
    }

    /// D2: the period so far, at the clock `now_abs`; the totals, the worst and the drops start over.
    [[nodiscard]] WorkPeriod ReadWork(u64 now_abs) {
        WorkPeriod p;
        p.totals = period_totals_;
        if (before_first_ != WorkTally{}) {
            p.before_first_present = before_first_;
        }
        before_first_ = {};
        p.worst = worst_;
        p.timed = has_first_;
        if (has_first_) {
            p.start_t_us = period_start_ - origin_;
            p.end_t_us = std::max(now_abs, period_start_) - origin_;
        }
        p.intervals = period_intervals_;
        std::copy(std::begin(period_over_), std::end(period_over_), std::begin(p.over));
        period_totals_ = {};
        worst_.reset();
        period_intervals_ = 0;
        std::fill(std::begin(period_over_), std::end(period_over_), u64{0});
        period_start_ = now_abs;
        return p;
    }

    /// D2: the period left unread at the end, with the open interval apart (not a closed interval).
    [[nodiscard]] WorkPeriod FlushWork(u64 end_abs) {
        WorkPeriod p = ReadWork(end_abs);
        p.partial = true;
        if (has_first_) {
            p.last_present_t_us = last_abs_ - origin_;
        }
        p.open_partial = open_work_;
        open_work_ = {};
        return p;
    }

    [[nodiscard]] const RefusalSummary& Refusals() const {
        return refusals_;
    }

    void Skip(SkipReason reason) {
        ++skipped_[static_cast<int>(reason)];
    }

    /// Closes the open window with the intervals that already exist. No interval is invented up to
    /// the end of the session: the time after the last stamp is the tail, reported apart.
    [[nodiscard]] std::optional<WindowResult> FlushWindow() {
        if (!has_first_) {
            return std::nullopt;
        }
        auto w = windows_.Flush(last_abs_ - origin_);
        if (w) {
            history_.push_back(*w);
        }
        return w;
    }

    [[nodiscard]] u64 TailUs(u64 end_abs) const {
        return has_first_ && end_abs > last_abs_ ? end_abs - last_abs_ : 0;
    }

    [[nodiscard]] bool HasSamples() const {
        return has_first_;
    }
    [[nodiscard]] u32 Number() const {
        return number_;
    }
    /// The window of this session, us (the option's value when it began).
    [[nodiscard]] u64 WindowUs() const {
        return window_us_;
    }
    [[nodiscard]] const FrameLog& Log() const {
        return log_;
    }
    [[nodiscard]] u64 Regressions() const {
        return regressions_;
    }
    [[nodiscard]] u64 Skipped(SkipReason r) const {
        return skipped_[static_cast<int>(r)];
    }
    [[nodiscard]] const std::vector<WindowResult>& Windows() const {
        return history_;
    }
    /// Samples seen, stored or not (the stored ones plus the dropped).
    [[nodiscard]] u64 SamplesSeen() const {
        return log_.Size() + log_.Dropped();
    }

    [[nodiscard]] SessionSnapshot Snapshot() const {
        SessionSnapshot s;
        s.number = number_;
        for (u64 i = 0; i < log_.Size(); ++i) {
            s.samples.push_back(log_.At(i));
        }
        s.windows = history_;
        s.dropped = log_.Dropped();
        s.regressions = regressions_;
        s.skipped[0] = skipped_[0];
        s.skipped[1] = skipped_[1];
        s.allocated_blocks = log_.AllocatedBlocks();
        return s;
    }

private:
    /// D2: an interval of `interval_us` closed by a present: its work becomes a candidate for the
    /// worst of the period, and the open accumulators start over.
    void CloseWorkInterval(u64 interval_us) {
        ++period_intervals_;
        for (int i = 0; i < 3; ++i) {
            if (interval_us > kDropLimitsUs[i]) {
                ++period_over_[i];
            }
        }
        if (!worst_ || interval_us > worst_->duration_us) {
            worst_ = WorstInterval{interval_us, open_work_};
        }
        open_work_ = {};
    }

    WorkTally open_work_;
    WorkTally period_totals_;
    WorkTally before_first_;
    std::optional<WorstInterval> worst_;
    u64 period_start_{};
    u64 period_intervals_{};
    u64 period_over_[3]{};
    RefusalSummary refusals_;

    u32 number_;
    u64 window_us_;
    FrameLog log_;
    WindowAccumulator windows_;
    std::vector<WindowResult> history_;
    bool has_first_{};
    u64 origin_{};
    u64 last_abs_{};
    u64 regressions_{};
    u64 skipped_[kSkipReasons]{};
};

// ---------------------------------------------------------------------------------------------
// The Hub: lifecycle, the exclusion and the counters. One per GPU instance (never global).
//
//   C1  the clock is read and the stamp inserted inside one critical section;
//   C2  Push, Skip, Begin and End take the same mutex; End moves the session out under it;
//   C3  a call after End is rejected and counted here (late_calls), and only reaches this Hub;
//   C4  End reads the clock under the mutex too (the tail);
//   C5  the caller formats and logs outside the mutex (Push returns the window by value).
// ---------------------------------------------------------------------------------------------

enum class HubState : u8 { Idle, Active, Closed };
enum class PushStatus : u8 { Accepted, BeforeStart, Late, Regressed };
enum class BeginStatus : u8 { Ok, AlreadyActive, Closed };

struct HubCounters {
    u64 before_start{};                     ///< Push before Begin
    u64 late_calls{};                       ///< Push after End
    u64 skipped_before_start[kSkipReasons]{};
    u64 skipped_late[kSkipReasons]{};
    u64 work_before_start{};                ///< NoteWork or NoteRefusal before Begin (D2)
    u64 work_late{};                        ///< ... after End
    [[nodiscard]] bool Any() const {
        return before_start != 0 || late_calls != 0 || skipped_before_start[0] != 0 ||
               skipped_before_start[1] != 0 || skipped_late[0] != 0 || skipped_late[1] != 0 ||
               work_before_start != 0 || work_late != 0;
    }
};

struct PushResult {
    PushStatus status{};
    std::optional<WindowResult> window;
    /// D2: read with the window this push closed (the report period is the window).
    std::optional<WorkPeriod> work;
};

struct EndResult {
    bool ok{};  ///< False when there was no active session
    std::unique_ptr<Session> session;
    std::optional<WindowResult> partial;
    u64 tail_us{};
    /// D2: the period left unread, and the open interval apart.
    std::optional<WorkPeriod> work;
};

template <class Clock, class Mutex = std::mutex>
class Hub {
public:
    explicit Hub(Clock clock = Clock{}) : clock_{std::move(clock)} {}

    [[nodiscard]] BeginStatus Begin(const SessionConfig& config) {
        std::lock_guard lock{mutex_};
        if (state_ == HubState::Active) {
            return BeginStatus::AlreadyActive;
        }
        if (state_ == HubState::Closed) {
            return BeginStatus::Closed;
        }
        session_ = std::make_unique<Session>(config);
        state_ = HubState::Active;
        return BeginStatus::Ok;
    }

    [[nodiscard]] PushResult Push() {
        std::lock_guard lock{mutex_};
        const u64 now = clock_();
        PushResult r;
        if (state_ == HubState::Idle) {
            ++counters_.before_start;
            r.status = PushStatus::BeforeStart;
            return r;
        }
        if (state_ == HubState::Closed) {
            ++counters_.late_calls;
            r.status = PushStatus::Late;
            return r;
        }
        r.status = session_->Add(now, r.window) ? PushStatus::Accepted : PushStatus::Regressed;
        if (r.window) {
            // The report period ends with the window: read under the same lock, logged outside it (C5).
            r.work = session_->ReadWork(now);
        }
        return r;
    }

    /// D2: work that ended now, from whichever thread did it. Only sums under the mutex.
    void NoteWork(WorkKind kind, u64 duration_us) {
        std::lock_guard lock{mutex_};
        if (state_ != HubState::Active) {
            ++(state_ == HubState::Idle ? counters_.work_before_start : counters_.work_late);
            return;
        }
        session_->NoteWork(kind, duration_us);
    }

    /// D2: a refused pipeline build (class of message, program combination).
    void NoteRefusal(const std::string& message_class, u64 combination) {
        std::lock_guard lock{mutex_};
        if (state_ != HubState::Active) {
            ++(state_ == HubState::Idle ? counters_.work_before_start : counters_.work_late);
            return;
        }
        session_->NoteRefusal(message_class, combination);
    }

    /// D2: reads the period so far (and starts a new one). Nothing for a session not active.
    [[nodiscard]] std::optional<WorkPeriod> ReadWork() {
        std::lock_guard lock{mutex_};
        if (state_ != HubState::Active) {
            return std::nullopt;
        }
        return session_->ReadWork(clock_());
    }

    void Skip(SkipReason reason) {
        std::lock_guard lock{mutex_};
        const int i = static_cast<int>(reason);
        switch (state_) {
        case HubState::Idle:
            ++counters_.skipped_before_start[i];
            break;
        case HubState::Active:
            session_->Skip(reason);
            break;
        case HubState::Closed:
            ++counters_.skipped_late[i];
            break;
        }
    }

    [[nodiscard]] EndResult End() {
        std::lock_guard lock{mutex_};
        EndResult r;
        if (state_ != HubState::Active) {
            return r;
        }
        const u64 end_abs = clock_();
        r.partial = session_->FlushWindow();
        r.tail_us = session_->TailUs(end_abs);
        r.work = session_->FlushWork(end_abs);
        r.session = std::move(session_);
        state_ = HubState::Closed;
        r.ok = true;
        return r;
    }

    [[nodiscard]] HubCounters Counters() {
        std::lock_guard lock{mutex_};
        return counters_;
    }

    [[nodiscard]] HubState State() {
        std::lock_guard lock{mutex_};
        return state_;
    }

    /// A copy of the live session (tests).
    [[nodiscard]] std::optional<SessionSnapshot> ActiveSnapshot() {
        std::lock_guard lock{mutex_};
        if (!session_) {
            return std::nullopt;
        }
        return session_->Snapshot();
    }

    /// The instrumented mutex of the tests.
    Mutex& MutexForTest() {
        return mutex_;
    }

private:
    Clock clock_;
    Mutex mutex_;
    HubState state_{HubState::Idle};
    std::unique_ptr<Session> session_;
    HubCounters counters_;
};

// ---------------------------------------------------------------------------------------------
// Text. Only the display converts us to ms; the CSV prints exact integers.
// ---------------------------------------------------------------------------------------------

[[nodiscard]] inline std::string Format(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

inline std::string Format(const char* fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (n < 0) {
        return {};
    }
    return std::string(buffer, std::min<std::size_t>(static_cast<std::size_t>(n), sizeof(buffer) - 1));
}

/// "1234.567" for 1234567 us.
[[nodiscard]] inline std::string MsText(u64 us) {
    return Format("%llu.%03llu", static_cast<unsigned long long>(us / 1000),
                  static_cast<unsigned long long>(us % 1000));
}

[[nodiscard]] inline std::string FormatWindowLine(const WindowResult& w) {
    const Summary& s = w.stats;
    const auto ms = [](u64 us) { return static_cast<double>(us) / 1000.0; };
    // Zero duration (every interval is 0): there is no rate; never print inf or nan.
    const std::string fps = w.duration == 0
                                ? std::string{"FPS n/d (duracao 0)"}
                                : Format("%.1f FPS", 1e6 * static_cast<double>(s.n) /
                                                         static_cast<double>(w.duration));
    const std::string low =
        s.max == 0 ? std::string{"1% low n/d (duracao 0)"}
                   : Format("1%% low %.1f FPS (media dos %llu piores)",
                            1e6 * static_cast<double>(s.k) / static_cast<double>(s.sum_worst),
                            static_cast<unsigned long long>(s.k));
    return Format("[FrameStats] #%u%s %.3f s: %llu intervalos, %s, medio %.1f ms, mediana %.1f ms, "
                  "p99 %.1f ms, max %.1f ms, %s, %llu intervalos > 2x mediana (%.1f ms)",
                  w.index, w.partial ? " parcial" : "", static_cast<double>(w.duration) / 1e6,
                  static_cast<unsigned long long>(s.n), fps.c_str(),
                  ms(s.sum) / static_cast<double>(s.n), ms(s.median), ms(s.p99), ms(s.max),
                  low.c_str(), static_cast<unsigned long long>(s.over_2x), ms(s.limit_2x));
}

/// D2: the count and the milliseconds of each kind of work.
[[nodiscard]] inline std::string FormatTally(const WorkTally& t) {
    const auto at = [](WorkKind kind) { return static_cast<int>(kind); };
    const auto ms = [](u64 us) { return static_cast<double>(us) / 1000.0; };
    return Format("pipelines construidos %llu (%.1f ms), recusados %llu (%.1f ms), enfileirados %llu (%.1f ms); "
                  "envios de imagem %llu (%.1f ms); computes novos %llu (%.1f ms)",
                  static_cast<unsigned long long>(t.count[at(WorkKind::PipelineBuilt)]), ms(t.us[at(WorkKind::PipelineBuilt)]),
                  static_cast<unsigned long long>(t.count[at(WorkKind::PipelineRefused)]), ms(t.us[at(WorkKind::PipelineRefused)]),
                  static_cast<unsigned long long>(t.count[at(WorkKind::PipelineQueued)]), ms(t.us[at(WorkKind::PipelineQueued)]),
                  static_cast<unsigned long long>(t.count[at(WorkKind::ImageUpload)]), ms(t.us[at(WorkKind::ImageUpload)]),
                  static_cast<unsigned long long>(t.count[at(WorkKind::ComputeBuilt)]), ms(t.us[at(WorkKind::ComputeBuilt)]));
}

/// D2 (docs/ocarina-walk-design.md 12 and 20): one report period, for the FrameStats window `window` (0: the session
/// ended before any window line). The limits are printed on the CSV's time base; a period with no present says that its
/// limits do not exist; the end-of-session tail says that it is a tail. What the times cover is said too (Walk-D8).
[[nodiscard]] inline std::string FormatWorkLine(const WorkPeriod& p, u32 window) {
    std::string text = Format("[FrameStats] trabalho D2, janela #%u%s: ", window, p.partial ? " parcial" : "");
    if (!p.timed) {
        text += "nenhum present na sessao: inicio, fim e duracao do periodo indisponiveis";
    } else {
        const double seconds = static_cast<double>(p.end_t_us - p.start_t_us) / 1e6;
        text += p.partial ? Format("periodo final nao lido de t=%s ms (o fim da ultima janela) ao fim da sessao em t=%s ms, "
                                   "%.3f s",
                                   MsText(p.start_t_us).c_str(), MsText(p.end_t_us).c_str(), seconds)
                          : Format("periodo de t=%s ms a t=%s ms, %.3f s", MsText(p.start_t_us).c_str(),
                                   MsText(p.end_t_us).c_str(), seconds);
        text += " (t: desde o primeiro present da sessao, a base do t_ms do CSV e das janelas)";
    }
    text += Format("; %llu intervalos fechados (%llu acima de 40 ms, %llu acima de 50, %llu acima de 100); totais: ",
                   static_cast<unsigned long long>(p.intervals), static_cast<unsigned long long>(p.over[0]),
                   static_cast<unsigned long long>(p.over[1]), static_cast<unsigned long long>(p.over[2]));
    text += FormatTally(p.totals);
    if (p.before_first_present) {
        text += "; antes do primeiro present (em nenhum intervalo e fora do periodo): ";
        text += FormatTally(*p.before_first_present);
    }
    if (p.worst) {
        text += Format("; pior intervalo %.1f ms, so dele: ", static_cast<double>(p.worst->duration_us) / 1000.0);
        text += FormatTally(p.worst->work);
    } else {
        text += "; nenhum intervalo fechado";
    }
    if (p.open_partial) {
        // The tail is the interval after the last present, which no present closes: not the final period.
        text += p.timed ? Format("; cauda sem present que a feche, de t=%s ms (o ultimo present) a t=%s ms (%s ms), nao e "
                                 "quadro: ",
                                 MsText(p.last_present_t_us).c_str(), MsText(p.end_t_us).c_str(),
                                 MsText(p.end_t_us - std::min(p.last_present_t_us, p.end_t_us)).c_str())
                        : std::string{"; cauda sem present que a feche, nao e quadro: "};
        text += FormatTally(*p.open_partial);
    }
    text += p.partial ? ". Periodo final: o que nenhuma janela leu, com os intervalos fechados nele; a cauda e o intervalo "
                        "depois do ultimo present; um evento conta no intervalo em que termina, e o pior so olha intervalos "
                        "fechados"
                      : ". Um evento conta no intervalo em que termina; o periodo vai de um present a outro, e o pior so "
                        "olha intervalos fechados";
    text += ". Tempos: decorridos na thread de tras, em BuildNewGraphicsPipeline (preparo e espera incluidos) e no envio "
            "de RefreshContents; traducao que fica no worker conta como enfileirada e sua duracao nao entra; envios "
            "assincronos (QueueAsyncDecode, QueueAsyncUnswizzle) nao sao cronometrados; computes novos: "
            "CreateComputePipeline na thread de tras, construidos ou recusados (a compilacao do driver fica num worker)";
    return text;
}

/// The calls that reached the Recorder outside its session (before Begin, after End), the D2 work among them (Walk-B4).
[[nodiscard]] inline std::string FormatOutsideSessionLine(u32 session, const HubCounters& c) {
    return Format("[FrameStats] sessao %u: fora da sessao: antes_do_inicio=%llu chamadas_tardias=%llu "
                  "saidas_antecipadas_antes sem_formato=%llu janela_oculta=%llu depois sem_formato=%llu "
                  "janela_oculta=%llu trabalho_d2_antes_do_inicio=%llu trabalho_d2_tardio=%llu",
                  session, static_cast<unsigned long long>(c.before_start),
                  static_cast<unsigned long long>(c.late_calls),
                  static_cast<unsigned long long>(c.skipped_before_start[0]),
                  static_cast<unsigned long long>(c.skipped_before_start[1]),
                  static_cast<unsigned long long>(c.skipped_late[0]), static_cast<unsigned long long>(c.skipped_late[1]),
                  static_cast<unsigned long long>(c.work_before_start), static_cast<unsigned long long>(c.work_late));
}

// ---------------------------------------------------------------------------------------------
// CSV: exclusive creation, errors with the path, csv=OK only after a successful close.
// ---------------------------------------------------------------------------------------------

/// The file system the CSV is written through. The glue supplies fopen "wbx" (_wfopen on Windows).
///   OpenExclusive: Opened, Exists (EEXIST) or Error;
///   Write: bytes written (fewer than asked is an error);
///   Close: true on success; `error` says why not.
struct OpenResult {
    enum class Kind : u8 { Opened, Exists, Error } kind{Kind::Error};
    int handle{};
    int code{};
    std::string text;
};

/// Title cleaned for a file name: `\ / : * ? " < > |` and control bytes become `_`, at most
/// kTitleBytes bytes without cutting a UTF-8 sequence, "semtitulo" when nothing is left.
[[nodiscard]] inline std::string SanitizeTitle(const std::string& title, bool* was_empty = nullptr) {
    std::string out;
    for (const char ch : title) {
        const auto c = static_cast<unsigned char>(ch);
        const bool bad = c < 0x20 || c == 0x7f || ch == '\\' || ch == '/' || ch == ':' ||
                         ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|';
        out.push_back(bad ? '_' : ch);
    }
    if (out.size() > kTitleBytes) {
        std::size_t cut = kTitleBytes;
        // A continuation byte (10xxxxxx) at the cut means the sequence would be split: back off.
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        out.resize(cut);
    }
    const bool empty = out.empty() || title.empty();
    if (was_empty != nullptr) {
        *was_empty = empty;
    }
    return empty ? std::string{"semtitulo"} : out;
}

/// `frametimes_<date>_<title>_<id 16 hex>_s<N>` (no extension; the writer adds `.csv` or `-K.csv`).
[[nodiscard]] inline std::string CsvBaseName(const std::string& date, const std::string& title,
                                             u64 title_id, u32 number) {
    return Format("frametimes_%s_%s_%016llX_s%u", date.c_str(), SanitizeTitle(title).c_str(),
                  static_cast<unsigned long long>(title_id), number);
}

struct CsvMeta {
    std::string header;  ///< The `# ...` first line: commit, key, window, cap, session number
    u64 tail_us{};
};

struct CsvResult {
    bool ok{};
    std::string path;       ///< The file that was (or failed to be) written
    std::string error;      ///< Why not, with the path
    u64 lines{};
    u64 bytes_expected{};
    u64 bytes_written{};
    int attempts{};
};

/// The rows and the footer of a session, as text chunks of about 1 MiB.
class CsvText {
public:
    CsvText(const Session& session, const CsvMeta& meta) : session_{session}, meta_{meta} {
        pending_ = meta.header + "\n" + "t_ms,frametime_ms\n";
    }

    /// The next chunk; empty when everything was produced.
    [[nodiscard]] std::string Next() {
        std::string out;
        out.swap(pending_);
        const FrameLog& log = session_.Log();
        while (out.size() < (u64{1} << 20) && row_ < log.Size()) {
            const u64 t = log.At(row_);
            out += MsText(t);
            out += ',';
            if (row_ != 0) {
                out += MsText(t - log.At(row_ - 1));
            }
            out += '\n';
            ++row_;
        }
        if (row_ == log.Size() && !footer_done_) {
            if (log.Dropped() != 0) {
                out += Format("# descartados=%llu a_partir_de_t_ms=%s\n",
                              static_cast<unsigned long long>(log.Dropped()),
                              MsText(log.FirstDroppedT()).c_str());
            }
            out += Format("# fim linhas=%llu descartados=%llu cauda_sem_amostra_ms=%s "
                          "sem_formato=%llu janela_oculta=%llu\n",
                          static_cast<unsigned long long>(log.Size()),
                          static_cast<unsigned long long>(log.Dropped()),
                          MsText(meta_.tail_us).c_str(),
                          static_cast<unsigned long long>(
                              session_.Skipped(SkipReason::NoSwapchainFormat)),
                          static_cast<unsigned long long>(
                              session_.Skipped(SkipReason::WindowHidden)));
            footer_done_ = true;
        }
        return out;
    }

private:
    const Session& session_;
    CsvMeta meta_;
    std::string pending_;
    u64 row_{};
    bool footer_done_{};
};

/// Writes the session to `dir/base[-K].csv` through `fs`. Never truncates: only `Exists` makes it
/// try the next name; any other open error is reported at once, with the path.
template <class Fs>
[[nodiscard]] CsvResult WriteCsvExclusive(Fs& fs, const std::string& dir, const std::string& base,
                                          const Session& session, const CsvMeta& meta) {
    CsvResult r;
    const std::string prefix = dir.empty() ? std::string{} : dir + "/";
    int handle = -1;
    for (int suffix = 1; suffix <= kMaxNameSuffix; ++suffix) {
        r.path = prefix + base + (suffix == 1 ? std::string{} : Format("-%d", suffix)) + ".csv";
        ++r.attempts;
        const OpenResult open = fs.OpenExclusive(r.path);
        if (open.kind == OpenResult::Kind::Opened) {
            handle = open.handle;
            break;
        }
        if (open.kind == OpenResult::Kind::Exists) {
            continue;
        }
        r.error = Format("could not create %s: %s (code %d)", r.path.c_str(), open.text.c_str(),
                         open.code);
        return r;
    }
    if (handle < 0) {
        r.path = prefix + base + ".csv";
        r.error = Format("no free name after %d attempts, starting at %s", r.attempts,
                         r.path.c_str());
        return r;
    }

    CsvText text{session, meta};
    for (std::string chunk = text.Next(); !chunk.empty(); chunk = text.Next()) {
        r.bytes_expected += chunk.size();
        const std::size_t written = fs.Write(handle, chunk.data(), chunk.size());
        r.bytes_written += written;
        if (written != chunk.size()) {
            r.error = Format("short write to %s: %llu of %llu bytes", r.path.c_str(),
                             static_cast<unsigned long long>(r.bytes_written),
                             static_cast<unsigned long long>(r.bytes_expected));
            std::string ignored;
            (void)fs.Close(handle, ignored);
            return r;
        }
    }
    std::string close_error;
    // csv=OK is decided only here, after the close succeeded; the footer already written stays.
    if (!fs.Close(handle, close_error)) {
        r.error = Format("close failed for %s: %s", r.path.c_str(), close_error.c_str());
        return r;
    }
    r.lines = session.Log().Size();
    r.ok = true;
    return r;
}

/// The line that closes a session: csv=OK only for a file that was closed successfully.
[[nodiscard]] inline std::string FormatSessionLine(const Session& session, u64 windows, u64 tail_us,
                                                   const CsvResult& csv) {
    const FrameLog& log = session.Log();
    std::string csv_text =
        csv.ok ? Format("csv=OK %s linhas=%llu", csv.path.c_str(),
                        static_cast<unsigned long long>(csv.lines))
               : Format("csv=ERRO %s (bytes escritos/esperados %llu/%llu)", csv.error.c_str(),
                        static_cast<unsigned long long>(csv.bytes_written),
                        static_cast<unsigned long long>(csv.bytes_expected));
    return Format("[FrameStats] sessao %u: amostras=%llu janelas=%llu descartados=%llu "
                  "cauda_sem_amostra=%s ms carimbos_regressivos=%llu sem_formato=%llu "
                  "janela_oculta=%llu %s",
                  session.Number(), static_cast<unsigned long long>(session.SamplesSeen()),
                  static_cast<unsigned long long>(windows),
                  static_cast<unsigned long long>(log.Dropped()), MsText(tail_us).c_str(),
                  static_cast<unsigned long long>(session.Regressions()),
                  static_cast<unsigned long long>(session.Skipped(SkipReason::NoSwapchainFormat)),
                  static_cast<unsigned long long>(session.Skipped(SkipReason::WindowHidden)),
                  csv_text.c_str());
}

} // namespace VideoCommon::FrameStats
