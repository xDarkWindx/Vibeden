// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// EDEN_LIST_DIAG: the diagnostic build of docs/list-diag-design.md. Off by default. This header
// is what the emulator's hook sites call; the protocol itself is video_core/list_diag/protocol.h,
// shared with tools/list-diag-harness. T3a: the parts `pop` and `blk`. The part `list` is T3b and
// is only recognised here.
//
// Every wrapper starts with the read of the flag and a branch. With the diagnostic off nothing else
// runs, nothing is allocated (a session builds its state only when a part is on) and no counter moves.
//
// The state belongs to a SESSION (docs/list-diag-design.md, 12.1): one per game, made by BeginSession, closed by
// EndSession, never freed (a producer that kept a pointer writes into valid memory). Work is bound to the session it began
// in (12.1b): an operation resolves the session ONCE (EnterOp) and every step is a method of that Op; the batch and the blkcmp
// request carry their owner, and the hooks that reach them through the thread-local follow the OWNER, not the active session.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "core/hardware_properties.h"
#include "video_core/list_diag/protocol.h"

namespace VideoCommon::ListDiag {

enum Part : u32 {
    PartPop = 1,  ///< Problem A: the pop window
    PartBlk = 2,  ///< Problem B: 64-byte blocks
    PartList = 4, ///< Command list entries (T3b, not implemented yet)
    PartBlkcmp = 8, ///< T3a.2: the old bytes of the GPU against the upload payload (needs blk; never in "1")
};

/// EDEN_LIST_DIAG: absent, empty or "0": nothing. "1": every part. Otherwise a list separated by
/// commas of `pop`, `blk` and `list`.
inline u32 ParseParts(const char* value) {
    if (value == nullptr || value[0] == '\0' || (value[0] == '0' && value[1] == '\0')) {
        return 0;
    }
    if (value[0] == '1' && value[1] == '\0') {
        return PartPop | PartBlk | PartList;
    }
    u32 parts = 0;
    const char* p = value;
    while (*p != '\0') {
        const char* end = std::strchr(p, ',');
        const size_t length = end != nullptr ? static_cast<size_t>(end - p) : std::strlen(p);
        if (length == 3 && std::strncmp(p, "pop", 3) == 0) parts |= PartPop;
        if (length == 3 && std::strncmp(p, "blk", 3) == 0) parts |= PartBlk;
        if (length == 4 && std::strncmp(p, "list", 4) == 0) parts |= PartList;
        if (length == 6 && std::strncmp(p, "blkcmp", 6) == 0) parts |= PartBlkcmp;
        if (end == nullptr) break;
        p = end + 1;
    }
    return parts;
}

/// The hot flag: the parts of the OPEN session (set by BeginSession, zeroed by the first step of EndSession). Never read from the
/// environment here: the configuration is a snapshot per session (12.2).
inline std::atomic<u32> g_parts{0};
/// True once a session with the diagnostic on has existed in this process (never cleared). While it is false and g_parts is 0, the hooks
/// that follow a thread-local binding return after two relaxed loads, with no counter and no thread-local read (V5).
inline std::atomic<bool> g_bound_possible{false};

[[nodiscard]] inline bool Enabled(u32 part) {
    return (g_parts.load(std::memory_order_relaxed) & part) != 0;
}
[[nodiscard]] inline bool NoticesEnabled() {
    return (g_parts.load(std::memory_order_relaxed) & (PartPop | PartBlk)) != 0;
}
/// For the hooks that can be reached by a thread-local binding of a session that is over.
[[nodiscard]] inline bool BindingPossible() {
    return g_parts.load(std::memory_order_relaxed) != 0 || g_bound_possible.load(std::memory_order_relaxed);
}

/// EDEN_LIST_DIAG_SAMPLE (one page of every N, default 8, 1 = all) and EDEN_LIST_DIAG_SEED (decimal or
/// 0x..., default 1): read once, fixed for the session, printed in the "ligado" line and the summary
/// (docs/list-diag-design.md, 3.7.1). An invalid value falls back to the default and the line says so.
struct SampleConfig {
    u64 n = 8;
    u64 seed = 1;
    bool n_invalid = false;
    bool seed_invalid = false;
    std::string n_text;
    std::string seed_text;
};

inline SampleConfig ParseSampleConfig(const char* sample, const char* seed) {
    SampleConfig config;
    const auto parse = [](const char* text, u64& out) {
        if (text == nullptr || text[0] == '\0') {
            return false;
        }
        char* end = nullptr;
        const unsigned long long value = std::strtoull(text, &end, 0);
        if (end == text || *end != '\0' || text[0] == '-') {
            return false;
        }
        out = value;
        return true;
    };
    if (sample != nullptr) {
        config.n_text = sample;
        u64 n = 0;
        if (parse(sample, n) && n >= 1 && n <= (u64{1} << 32)) {
            config.n = n;
        } else {
            config.n_invalid = true;
        }
    }
    if (seed != nullptr) {
        config.seed_text = seed;
        u64 value = 0;
        if (parse(seed, value)) {
            config.seed = value;
        } else {
            config.seed_invalid = true;
        }
    }
    return config;
}

using Impl = Protocol<Core::Hardware::NUM_CPU_CORES, ProdHooks>;

/// blkcmp (docs/list-diag-design.md, 3.8.5): EDEN_LIST_DIAG_BLKCMP_SEED (default derived from the sample seed),
/// _ODDS (1/M, default 4), _BUDGET (sustained comparisons per second, default 5), _BURST (bucket capacity,
/// default 5), _MAXBYTES (cap of at_risk bytes per range, default 4096). Read once; an invalid value falls back
/// to the default and the "ligado" line says so.
struct BlkcmpConfig {
    u64 seed = 0;
    u64 odds = 4;
    u64 rate = 5;
    u64 burst = 5;
    u64 max_bytes = 4096;
    std::string invalid; ///< names of the variables whose value was invalid
};

inline BlkcmpConfig ParseBlkcmpConfig(u64 sample_seed, const char* seed, const char* odds, const char* rate,
                                      const char* burst, const char* max_bytes) {
    BlkcmpConfig config;
    config.seed = Impl::SplitMix64(sample_seed ^ 0x626c6b636d70ull); // "blkcmp": uncorrelated with the page predicate
    const auto parse = [&](const char* text, const char* name, u64 lo, u64 hi, u64& out) {
        if (text == nullptr) {
            return;
        }
        char* end = nullptr;
        const unsigned long long value = text[0] != '\0' && text[0] != '-' ? std::strtoull(text, &end, 0) : 0;
        if (text[0] == '\0' || text[0] == '-' || *end != '\0' || value < lo || value > hi) {
            config.invalid += std::string{config.invalid.empty() ? "" : ","} + name;
            return;
        }
        out = value;
    };
    parse(seed, "SEED", 0, ~u64{0}, config.seed);
    parse(odds, "ODDS", 1, u64{1} << 32, config.odds);
    parse(rate, "BUDGET", 1, 1'000'000, config.rate);
    parse(burst, "BURST", 1, 1'000'000, config.burst);
    parse(max_bytes, "MAXBYTES", 64, u64{1} << 24, config.max_bytes);
    return config;
}

/// Where the log lines go: the emulator's log (list_diag.cpp), or the standard error without it.
/// The severity travels to the log: an error of configuration has to leave as LOG_ERROR, not as an Info line among the others.
enum class Level : u8 { Info, Warning, Error };
using LogSink = void (*)(Level, const std::string&);
inline std::atomic<LogSink> g_sink{nullptr};
void InstallLogSink(); ///< list_diag.cpp (the tests of the harness define their own)

inline void Emit(Level level, const std::string& line) {
    if (const LogSink sink = g_sink.load(std::memory_order_acquire)) {
        sink(level, line);
    } else {
        std::fprintf(stderr, "%s\n", line.c_str());
    }
}
/// For the places that take a plain function (the drains of the protocol): Info.
inline void EmitInfo(const std::string& line) {
    Emit(Level::Info, line);
}

/// What a session has to say about its configuration, with the severity of each line. Prepared by BeginSession (which writes nothing)
/// and emitted ONCE, by LogStartup (GPU::Start) or, if the game never got there, by EndSession (12.2).
struct LogLine {
    Level level = Level::Info;
    std::string text;
};
using Announcement = std::vector<LogLine>;


/// What a session runs with: a SNAPSHOT taken by BeginSession, read by nobody else afterwards (12.2).
struct Config {
    u32 parts = 0;
    SampleConfig sample;
    BlkcmpConfig blkcmp;
    bool merge_on = true; ///< the value the upload really uses (video_core/held_write_merge.h), handed by the caller
    /// The lines this configuration has to announce (given the number of the session), or none. Whoever builds the Config supplies it.
    std::function<Announcement(const Config&, u32)> announce;
};

enum class SessionState : u8 { Open, Closing, Closed };

/// One game. Heap, never freed.
struct Session {
    Session(u32 serial_, Config config_) : serial{serial_}, config{std::move(config_)} {
        if (config.announce) {
            pending = config.announce(config, serial);
        }
        if (config.parts != 0) {
            impl = std::make_unique<Impl>();
            const u32 parts = config.parts;
            impl->pop_on = (parts & PartPop) != 0;
            impl->blk_on = (parts & PartBlk) != 0;
            impl->blkcmp_on = (parts & PartBlkcmp) != 0 && (parts & PartBlk) != 0;
            impl->blkcmp_seed = config.blkcmp.seed;
            impl->blkcmp_odds = config.blkcmp.odds;
            impl->blkcmp_rate = config.blkcmp.rate;
            impl->blkcmp_burst = config.blkcmp.burst;
            impl->blkcmp_max_bytes = config.blkcmp.max_bytes;
            impl->sample_n = config.sample.n;
            impl->sample_seed = config.sample.seed;
            impl->merge_on = config.merge_on;
            impl->session_tag = this;
        }
    }
    const u32 serial;
    const Config config;
    Announcement pending;               ///< prepared at Begin, emitted once
    std::atomic<bool> announced{false}; ///< the pending lines left (LogStartup, or EndSession if the game never started)
    std::atomic<bool> started{false};   ///< GPU::Start reached LogStartup
    std::atomic<SessionState> state{SessionState::Open};
    std::atomic<u64> inflight{0};    ///< operations that entered and have not left
    std::atomic<u64> late_calls{0};  ///< calls bound to this session after it closed: rejected and counted here, never in another session
    std::atomic<u64> late_reported{0};
    std::atomic<u64> last_heartbeat{0};
    std::unique_ptr<Impl> impl;      ///< null when the diagnostic is off in this session
};

/// Registry, under the control lock. Sessions are never removed.
inline std::mutex g_control;
/// Heap-allocated and never destroyed: the sessions stay reachable from this static pointer until the process ends (a leak checker
/// then reports nothing, which is the point of "retired, not freed").
inline std::vector<Session*>& Sessions() {
    static auto* const sessions = new std::vector<Session*>();
    return *sessions;
}
inline std::atomic<Session*> g_active{nullptr};

[[nodiscard]] inline Session* SessionOf(Impl* impl) {
    return static_cast<Session*>(impl->session_tag);
}

enum class BeginStatus : u8 { Ok, AlreadyActive };

/// Builds and publishes a new session. It does not write any log line. Refuses (and changes nothing) if a session is open.
inline BeginStatus BeginSession(Config config) {
    std::lock_guard lock{g_control};
    if (g_active.load(std::memory_order_acquire) != nullptr) {
        return BeginStatus::AlreadyActive;
    }
    auto* session = new Session(static_cast<u32>(Sessions().size()) + 1, std::move(config));
    Sessions().push_back(session);
    InstallLogSink(); // always: an error of configuration has a line to leave in a session that has no state
    if (session->impl) {
        g_bound_possible.store(true, std::memory_order_relaxed);
    }
    g_active.store(session, std::memory_order_release);
    g_parts.store(session->config.parts, std::memory_order_release); // the hot flag last: whoever sees it finds the session
    return BeginStatus::Ok;
}

/// An operation in one session. Made only by EnterOp. Every step of an operation is a method of THIS object, so it cannot mix sessions
/// (gpu.cpp used to call State() three times in one operation). Leaving it clears the thread-local batch it published.
class Op {
public:
    Op() = default;
    explicit Op(Session* session) : session_{session} {}
    Op(const Op&) = delete;
    Op& operator=(const Op&) = delete;
    Op(Op&& other) noexcept
        : session_{std::exchange(other.session_, nullptr)}, batch_{std::exchange(other.batch_, nullptr)} {}
    Op& operator=(Op&&) = delete;
    ~Op() {
        if (session_ == nullptr) {
            return;
        }
        if (batch_ != nullptr) {
            Impl::ClearBatchIf(batch_);
        }
        session_->inflight.fetch_sub(1, std::memory_order_seq_cst);
    }

    explicit operator bool() const {
        return session_ != nullptr;
    }
    [[nodiscard]] Session& session() const {
        return *session_;
    }
    [[nodiscard]] Impl& impl() const {
        return *session_->impl;
    }
    /// The parts pop or blk are on in this session.
    [[nodiscard]] bool Notices() const {
        return session_ != nullptr && (session_->config.parts & (PartPop | PartBlk)) != 0;
    }

    template <class Managers>
    void GatherAll(Managers&& managers, Impl::Gathered& out) {
        impl().GatherAll(std::forward<Managers>(managers), out);
    }
    Impl::Batch MakeBatch(Impl::Gathered&& gathered, const std::vector<std::pair<u64, u64>>& final_ranges) {
        return impl().MakeBatch(std::move(gathered), final_ranges);
    }
    void BeginApply(const Impl::Batch& batch) {
        impl().BeginApply(batch);
        batch_ = &batch;
    }
    void EndApply() {
        if (batch_ != nullptr) {
            Impl::ClearBatchIf(batch_);
            batch_ = nullptr;
        }
    }
    /// gpu.cpp, after an application: the log, at most once per second, outside every cache lock; and every 30 seconds a line of
    /// totals, so that the log holds data even if the game is killed instead of closed from the menu.
    void DrainLog() {
        Impl& state = impl();
        state.MaybeDrain(EmitInfo);
        const u64 now = ProdHooks::NowUs();
        u64 last = session_->last_heartbeat.load(std::memory_order_relaxed);
        if (last == 0) {
            session_->last_heartbeat.compare_exchange_strong(last, now, std::memory_order_relaxed);
            return;
        }
        if (now - last >= 30'000'000 &&
            session_->last_heartbeat.compare_exchange_strong(last, now, std::memory_order_relaxed)) {
            for (const std::string& line : state.SummaryLines("total")) {
                EmitInfo(line);
            }
        }
    }

private:
    Session* session_ = nullptr;
    const Impl::Batch* batch_ = nullptr;
};

/// The one door of an operation that has no thread-local binding: resolves the active session ONCE. The entry is the point of
/// linearisation (12.1b, V2): it either gets in before the end of the session started, or it is a late call, rejected and counted.
/// Empty Op: no open session with the diagnostic on (an unbound call outside a session counts nothing).
[[nodiscard]] inline Op EnterOp() {
    if (g_parts.load(std::memory_order_relaxed) == 0) {
        return {};
    }
    Session* session = g_active.load(std::memory_order_acquire);
    if (session == nullptr || !session->impl) {
        return {};
    }
    session->inflight.fetch_add(1, std::memory_order_seq_cst);
    if (session->state.load(std::memory_order_seq_cst) != SessionState::Open) {
        session->inflight.fetch_sub(1, std::memory_order_seq_cst);
        session->late_calls.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    return Op{session};
}

/// Emits the pending lines of a session, once (whoever gets there first). `marker` prefixes each line (the late announcement of EndSession).
inline void EmitAnnouncement(Session& session, const char* marker = nullptr) {
    if (session.announced.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    for (const LogLine& line : session.pending) {
        Emit(line.level, marker != nullptr ? marker + line.text : line.text);
    }
}

struct EndOutcome {
    bool ended = false;     ///< false: there was no open session
    bool quiescent = false; ///< no operation in flight when the session closed
    u64 in_flight = 0;      ///< operations still in flight when the wait gave up
    u32 serial = 0;
};

/// Ends the open session. Step 1, under the control lock and released BEFORE the wait: take A, mark it Closing, retire it, zero the parts
/// (so a Begin of B right after publishes its own parts and A, finishing later, never zeroes them). Step 2: wait for the operations in
/// flight (up to `wait_ms`). Step 3, on A directly, never through g_active: close it and write the summary: exact only if it was quiescent.
inline EndOutcome EndSession(u64 wait_ms = 2000) {
    Session* a = nullptr;
    {
        std::lock_guard lock{g_control};
        a = g_active.load(std::memory_order_acquire);
        if (a == nullptr) {
            return {};
        }
        a->state.store(SessionState::Closing, std::memory_order_seq_cst);
        g_active.store(nullptr, std::memory_order_release);
        g_parts.store(0, std::memory_order_release);
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    while (a->inflight.load(std::memory_order_seq_cst) != 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EndOutcome outcome;
    outcome.ended = true;
    outcome.serial = a->serial;
    outcome.in_flight = a->inflight.load(std::memory_order_seq_cst);
    outcome.quiescent = outcome.in_flight == 0;
    a->state.store(SessionState::Closed, std::memory_order_seq_cst);
    // A game that never reached GPU::Start (the load failed after the Begin) never announced: say it now, with the same severity, and say
    // why it is late. Nothing ran, so there is no summary to write.
    if (!a->started.load(std::memory_order_acquire)) {
        EmitAnnouncement(*a, "(nunca anunciada: o carregamento falhou antes de GPU::Start) ");
        if (a->impl) {
            Emit(Level::Info, "[ListDiag] sessao " + std::to_string(a->serial) + " encerrada antes de GPU::Start (sem atividade)");
        }
        return outcome;
    }
    if (a->impl) {
        Impl& state = *a->impl;
        state.Drain(EmitInfo);
        // Exact only after quiescence. After a timeout the summary goes through the approximate path (no conservation claim).
        const std::string head = outcome.quiescent
                                     ? "[ListDiag] sessao " + std::to_string(a->serial) + ": resumo exato (quiescente)"
                                     : "[ListDiag] sessao " + std::to_string(a->serial) + ": resumo APROXIMADO (" +
                                           std::to_string(outcome.in_flight) + " operacoes em voo; sem afirmar conservacao)";
        Emit(Level::Info, head);
        for (const std::string& line : state.SummaryLines(outcome.quiescent ? "summary" : "aprox")) {
            EmitInfo(line);
        }
    }
    return outcome;
}

// ---------------------------------------------------------------------------------------------
// Hook sites. Each routes to the state that OWNS the work: the owner of the thread's batch or request, else (no binding) the session
// it enters now. A hook bound to a closed session is rejected and counted in THAT session.

/// core/memory.cpp, where the guest CPU holds a write: the Collect, observed when on. No binding: the origin is the entry.
template <class Manager>
inline void CollectNotice(Manager& manager, unsigned core, u64 address, size_t size) {
    if (!NoticesEnabled()) {
        manager.Collect(address, size);
        return;
    }
    Op op = EnterOp();
    if (!op || !op.Notices()) {
        manager.Collect(address, size);
        return;
    }
    op.impl().CollectObserved(manager, core, address, static_cast<u32>(size));
}

/// buffer_cache.h, top of CachedWriteMemory.
template <class RangeSet, class ReadGuest>
inline void NoteApplyHook(u64 addr, u64 size, const RangeSet& gpu_modified, const RangeSet& cpu_read,
                          bool track_cpu_reads, ReadGuest&& read_guest) {
    if (!BindingPossible()) {
        return;
    }
    if (Impl* owner = Impl::CurrentBatchOwner()) {
        Session* session = SessionOf(owner);
        if (session->state.load(std::memory_order_acquire) == SessionState::Closed) {
            session->late_calls.fetch_add(1, std::memory_order_relaxed); // the batch of a session that is over
            return;
        }
        owner->NoteApply(addr, size, gpu_modified, cpu_read, track_cpu_reads, read_guest);
        return;
    }
    if (!NoticesEnabled()) {
        return;
    }
    Op op = EnterOp();
    if (!op || !op.Notices()) {
        return;
    }
    op.impl().NoteApply(addr, size, gpu_modified, cpu_read, track_cpu_reads, read_guest);
}

/// buffer_cache.h, inside the loop of PopAsyncBuffers, before the bytes are written. No binding: the origin is the entry.
inline void NotePopHook(u64 start, u64 end, const u8* bytes) {
    if (!Enabled(PartPop)) {
        return;
    }
    Op op = EnterOp();
    if (!op) {
        return;
    }
    op.impl().NotePop(start, end, bytes);
}

// blkcmp hook sites. Off (the part not selected, or blk missing): the flag and nothing else.
[[nodiscard]] inline bool BlkcmpEnabled() {
    const u32 parts = g_parts.load(std::memory_order_relaxed);
    return (parts & PartBlkcmp) != 0 && (parts & PartBlk) != 0;
}

/// The state that owns this thread's blkcmp request, or null (none, or its session is over: the stale request is dropped and counted
/// in THAT session). `late` is set when the drop happened.
[[nodiscard]] inline Impl* BlkcmpOwner() {
    if (!BindingPossible()) {
        return nullptr;
    }
    Impl* owner = Impl::CurrentRequestOwner();
    if (owner == nullptr) {
        return nullptr;
    }
    Session* session = SessionOf(owner);
    if (session->state.load(std::memory_order_acquire) == SessionState::Closed) {
        session->late_calls.fetch_add(1, std::memory_order_relaxed);
        Impl::DropForeignRequest();
        return nullptr;
    }
    return owner;
}

/// buffer_cache.h, first line of InlineMemoryImplementation: the request of this thread, if it is for this range.
[[nodiscard]] inline const Impl::BlkcmpRequest* BlkcmpPending(u64 addr, u64 size) {
    Impl* owner = BlkcmpOwner();
    return owner != nullptr ? owner->BlkcmpPending(addr, size) : nullptr;
}
inline void BlkcmpDiscard(BlkcmpReason reason) {
    if (Impl* owner = BlkcmpOwner()) {
        owner->BlkcmpDiscard(reason);
    }
}
[[nodiscard]] inline bool BlkcmpTakeToken() {
    Impl* owner = BlkcmpOwner();
    return owner != nullptr && owner->BlkcmpTakeToken();
}
/// The comparison (3.8.2, steps 7): ends the request.
inline void BlkcmpCompare(const u8* old_bytes, const std::array<u64, kBlkcmpParts>& offsets, std::span<const u8> payload,
                          u64 finish_us, bool staging_coherent) {
    if (Impl* owner = BlkcmpOwner()) {
        owner->BlkcmpCompare(old_bytes, offsets, payload, finish_us, staging_coherent);
    }
}

/// buffer_cache.h, CachedWriteMemory, right after the NoteApplyHook: whatever request is still pending when the
/// function leaves never reached the upload ("sem upload").
struct BlkcmpScope {
    BlkcmpScope() = default;
    BlkcmpScope(const BlkcmpScope&) = delete;
    BlkcmpScope& operator=(const BlkcmpScope&) = delete;
    ~BlkcmpScope() {
        if (Impl* owner = BlkcmpOwner()) {
            owner->BlkcmpExpire();
        }
    }
};

inline std::string PartsText(u32 parts) {
    std::string text;
    for (const auto& [bit, name] :
         {std::pair<u32, const char*>{PartPop, "pop"}, {PartBlk, "blk"}, {PartList, "list"}, {PartBlkcmp, "blkcmp"}}) {
        if ((parts & bit) != 0) {
            text += text.empty() ? name : std::string{","} + name;
        }
    }
    return text;
}

/// The "ligado" line of a configuration (Info), or nothing when the diagnostic is off.
inline Announcement LegacyAnnounce(const Config& config, u32 serial) {
    if (config.parts == 0) {
        return {};
    }
    char sample[256];
    std::snprintf(sample, sizeof(sample), "; amostra=1/%llu de paginas de 4 KiB (semente=0x%llx, hash=splitmix64)%s%s",
                  static_cast<unsigned long long>(config.sample.n),
                  static_cast<unsigned long long>(config.sample.seed),
                  config.sample.n_invalid ? (" [EDEN_LIST_DIAG_SAMPLE='" + config.sample.n_text + "' invalido: padrao 8]").c_str() : "",
                  config.sample.seed_invalid ? (" [EDEN_LIST_DIAG_SEED='" + config.sample.seed_text + "' invalido: padrao 1]").c_str() : "");
    std::string blkcmp;
    if ((config.parts & PartBlkcmp) != 0) {
        if ((config.parts & PartBlk) == 0) {
            blkcmp = "; blkcmp IGNORADO: exige blk";
        } else {
            blkcmp = "; blkcmp: sorteio 1/" + std::to_string(config.blkcmp.odds) + " das faixas afirmadas com at_risk>0 (semente=0x" +
                     [&] {
                         char b[24];
                         std::snprintf(b, sizeof(b), "%llx", static_cast<unsigned long long>(config.blkcmp.seed));
                         return std::string{b};
                     }() +
                     "), balde " + std::to_string(config.blkcmp.rate) + "/s sustentado e rajada de " +
                     std::to_string(config.blkcmp.burst) + ", teto " + std::to_string(config.blkcmp.max_bytes) +
                     " B at_risk por faixa; versao sincrona: um Finish por comparacao, sob o buffer_cache.mutex" +
                     (config.blkcmp.invalid.empty() ? "" : " [invalido, padrao usado: " + config.blkcmp.invalid + "]");
        }
    }
    return {{Level::Info,
             "[ListDiag] ligado: sessao=" + std::to_string(serial) + " partes=" + PartsText(config.parts) +
                 ((config.parts & PartList) != 0 ? " (list: T3b, ainda nao implementada)" : "") + sample + blkcmp +
                 "; merge=" + (config.merge_on ? "1" : "0") +
                 "; resumo ao fechar o jogo e totais a cada 30 s (aproximados: lidos com a execucao em andamento)"}};
}

/// The Config the environment gives today (the strict resolver of 12.2 replaces this).
inline Config LegacyConfigFromEnvironment(const std::function<const char*(const char*)>& env, bool merge_on) {
    Config config;
    config.parts = ParseParts(env("EDEN_LIST_DIAG"));
    config.sample = ParseSampleConfig(env("EDEN_LIST_DIAG_SAMPLE"), env("EDEN_LIST_DIAG_SEED"));
    config.blkcmp = ParseBlkcmpConfig(config.sample.seed, env("EDEN_LIST_DIAG_BLKCMP_SEED"), env("EDEN_LIST_DIAG_BLKCMP_ODDS"),
                                      env("EDEN_LIST_DIAG_BLKCMP_BUDGET"), env("EDEN_LIST_DIAG_BLKCMP_BURST"),
                                      env("EDEN_LIST_DIAG_BLKCMP_MAXBYTES"));
    config.merge_on = merge_on;
    config.announce = &LegacyAnnounce;
    return config;
}

/// core.cpp: the production door of BeginSession.
inline BeginStatus BeginSessionFromEnvironment() {
    const char* const merge = std::getenv("EDEN_HELD_WRITE_MERGE"); // as gpu.cpp reads it (12.2: one function replaces both reads)
    return BeginSession(LegacyConfigFromEnvironment([](const char* name) { return std::getenv(name); },
                                                    merge == nullptr || merge[0] != '0'));
}

/// The calls that reached a session after it was closed and have not been reported yet, of EVERY retired session, each with its own
/// number. Outside the hot path (it takes the control lock to copy the registry, never to emit).
inline void ReportRetiredLateCalls() {
    std::vector<Session*> all;
    {
        std::lock_guard lock{g_control};
        all = Sessions();
    }
    for (Session* session : all) {
        if (session->state.load(std::memory_order_acquire) != SessionState::Closed) {
            continue;
        }
        const u64 total = session->late_calls.load(std::memory_order_relaxed);
        const u64 before = session->late_reported.exchange(total, std::memory_order_relaxed);
        if (total > before) {
            Emit(Level::Warning, "[ListDiag] sessao " + std::to_string(session->serial) + ": chamadas tardias ainda nao reportadas: +" +
                                     std::to_string(total - before) + " (total " + std::to_string(total) + ")");
        }
    }
}

/// gpu.cpp, GPU::Start, after the held_write_grain line: the ONE announcement of the session (nothing when there is nothing to say).
/// Without it a log with no [ListDiag] line cannot tell "off" from "broken". It also reports the late calls of the retired sessions.
inline void LogStartup() {
    ReportRetiredLateCalls();
    Session* session = g_active.load(std::memory_order_acquire);
    if (session == nullptr) {
        return;
    }
    session->started.store(true, std::memory_order_release);
    EmitAnnouncement(*session);
}

/// back_thread_stats.cpp Report(): the lines of the periodic block, if the diagnostic is on.
inline std::vector<std::string> ReportLines(double elapsed_seconds) {
    Op op = EnterOp();
    if (!op) {
        return {};
    }
    return op.impl().ReportLines(elapsed_seconds);
}

} // namespace VideoCommon::ListDiag
