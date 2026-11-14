// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Private command-list diagnostic. The reference is never an execution source.
#include <atomic>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <exception>
#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "common/common_types.h"

namespace VideoCommon::CmdDiag {
using Clock = std::chrono::steady_clock;
inline constexpr size_t MaxBytes = 65536;
inline constexpr size_t MaxEvidence = 1024;
inline constexpr size_t MaxChannels = 128;
enum class State { Pending, Ready, Unavailable, Failed, Cancelled, Timeout };
enum class Route { Ring, FrontConsumed, NoSplit, Unclassified };
enum class Word { Header, Argument, Macro, NI };
// Allocation identity, never a cache slot id. The real DeleteBuffer moves a pinned allocation
// here; cancellation of the CPU result does not clear it. Only GPU completion/teardown does.
template<class Allocation, class Handle>
struct AllocationPin {
    Handle handle{};
    std::optional<Allocation> retired;
    bool Retain(Allocation& allocation) {
        if (handle == Handle{} || allocation.Handle() != handle) return false;
        retired.emplace(std::move(allocation));
        return true;
    }
    void Clear() { retired.reset(); handle = Handle{}; }
    template<class Retire>
    void Release(Retire retire) {
        if (retired) retire(std::move(*retired));
        Clear();
    }
};
struct Identity {
    u64 session{}, epoch{}, channel{}, address_space{}, submission{}, entry{}, resume{}, attempt{};
    u64 generation{}, position{}, address{}, bytes{}, submission_generation{};
    unsigned source{};
};
struct Evidence {
    u64 channel{}, position{}, address{}, size{};
    const char* kind{};
    bool recorded{};
    bool qualified{};
    u64 epoch{};
};
struct Dependency {
    u64 channel{}, address_space{}, position{}, address{};
    u32 observed{}, required{};
    bool matched{}, release{};
    u64 release_channel{}, release_position{};
    bool known_origin{};
    u64 epoch{};
};
struct Request {
    explicit Request(Identity id_) : id{id_}, deadline{Clock::now() + std::chrono::milliseconds(250)} {}
    const Identity id;
    const Clock::time_point deadline;
    std::mutex mutex;
    std::condition_variable cv;
    State state{State::Pending};
    std::string reason;
    std::vector<u8> bytes;
    std::function<void()> execute;
    std::atomic<bool> started{};
    std::atomic<u64> tick{}, generation{}, pin_bytes{}, queue_us{}, wait_us{}, owner_us{};
    std::atomic<bool> pending_engine{}, evidence_overflow{};
    // These are the bytes at the historical cut, not a claim of coherent guest commands.
    std::vector<Evidence> evidence;
    std::vector<Dependency> dependencies;
    std::atomic<u64> device_address{};
    bool Terminal(State next, std::string why = {}, std::vector<u8> data = {}) {
        std::lock_guard lock{mutex};
        if (state != State::Pending) return false;
        // Publication shares the terminal lock with cancellation/timeout: completing the GPU
        // copy before the deadline does not grant a late CPU publication permission.
        if (next == State::Ready && Expired()) {
            next = State::Timeout;
            why = "completed after deadline";
            data.clear();
        }
        bytes = std::move(data);
        reason = std::move(why);
        state = next;
        cv.notify_all();
        return true;
    }
    bool Pending() {
        std::lock_guard lock{mutex};
        return state == State::Pending;
    }
    bool Expired() const { return Clock::now() >= deadline; }
    void Wait() {
        std::unique_lock lock{mutex};
        if (!cv.wait_until(lock, deadline, [&] { return state != State::Pending; })) {
            reason = "deadline";
            state = State::Timeout;
            cv.notify_all();
        }
    }
};
struct Session {
    explicit Session(u64 serial_) : serial{serial_} {
        // Hooks append POD evidence without allocating in draw/dispatch or release paths.
        ledger.reserve(MaxEvidence);
        dependencies.reserve(MaxEvidence);
        channels.reserve(MaxChannels);
        pending_checks.reserve(MaxChannels);
    }
    const u64 serial;
    std::atomic<bool> closed{}, disabled{}, contaminated{};
    std::atomic<u64> epoch{1};
    std::mutex mutex;
    std::shared_ptr<Request> slot;
    double tokens{2};
    Clock::time_point refill{Clock::now()};
    std::vector<Evidence> ledger;
    std::vector<Dependency> dependencies;
    std::vector<u64> channels;
    std::vector<std::function<bool()>> pending_checks;
    std::atomic<u64> eligible{}, admitted{}, budget{}, busy{}, oversized{}, queue_full{}, submits{};
    std::atomic<u64> observed{}, different{}, front_consumed{}, no_split{}, unclassified{}, stale{}, unavailable{};
    std::atomic<u64> host_prefetch{}, empty{}, overflow{}, pin_bytes{}, pending_engine{};
    std::array<std::atomic<u64>,4> observed_classes{}, difference_classes{};
    /// By the entry's source: C1 submitted copy, C2 safe read, C3 unsafe read, C4 composed for an entry in a page
    /// the GPU wrote (docs/gpu-produced-data-plan.md 15.13 step 5).
    std::array<std::atomic<u64>,4> observed_sources{}, difference_sources{};
    std::atomic<u64> copied_bytes{}, wait_us{}, unknown_words{}, logged_differences{};
    u64 next_attempt{};
    bool channel_overflow{};
    std::shared_ptr<Request> Admit(Identity id) {
        std::lock_guard lock{mutex};
        ++eligible;
        if (closed || disabled || contaminated) { ++unavailable; return {}; }
        if (!id.bytes || id.bytes > MaxBytes || id.address + id.bytes < id.address) {
            ++oversized; return {};
        }
        // A terminal CPU request may still own a GPU quarantine. Only the owner releases the slot.
        if (slot) { ++busy; return {}; }
        const auto now = Clock::now();
        tokens = std::min(2.0, tokens + std::chrono::duration<double>(now - refill).count());
        refill = now;
        if (tokens < 1) { ++budget; return {}; }
        tokens -= 1;
        id.session = serial;
        id.epoch = epoch;
        id.attempt = ++next_attempt;
        slot = std::make_shared<Request>(id);
        ++admitted;
        return slot;
    }
    void Cancel(bool close) {
        std::lock_guard lock{mutex};
        if (close) closed = true;
        ++epoch;
        if (slot) slot->Terminal(State::Cancelled, "owner/session stopped");
    }
    void Retire(const std::shared_ptr<Request>& request) {
        std::lock_guard lock{mutex};
        if (slot == request) slot.reset();
    }
    void Producer(Evidence evidence) {
        std::lock_guard lock{mutex};
        if (ledger.size() + dependencies.size() == MaxEvidence) { ++overflow; return; }
        ledger.push_back(evidence);
    }
};
inline std::atomic<bool> enabled{};
inline std::atomic<std::shared_ptr<Session>> active;
inline thread_local u64 owner_channel{}, owner_position{}, owner_address_space{}, owner_epoch{};
inline bool Begin(u64 serial, bool on) {
    enabled.store(false, std::memory_order_release);
    active.store(nullptr);
    if (!on) return true;
    try { active.store(std::make_shared<Session>(serial)); }
    catch (const std::bad_alloc&) { return false; }
    enabled.store(true, std::memory_order_release);
    return true;
}
inline void Cancel(bool close) {
    if (auto s = active.load()) s->Cancel(close);
    if (close) enabled = false;
}
inline void AfterSplitJoin() {
    if (auto s = active.load()) {
        std::lock_guard lock{s->mutex};
        if (s->slot && !s->slot->started) {
            s->slot->execute = {};
            s->slot.reset();
        }
    }
}
inline void AfterJoin() {
    if (auto s = active.load()) {
        std::lock_guard lock{s->mutex};
        s->pending_checks.clear();
        s->channels.clear();
        if (s->slot) s->slot->execute = {};
    }
}
inline void Contaminate() {
    if (!enabled.load(std::memory_order_relaxed)) return;
    if (auto s = active.load()) { s->contaminated = true; s->disabled = true; s->Cancel(false); }
}
inline void NoteDependency(Dependency dependency) {
    if (!enabled.load(std::memory_order_relaxed)) return;
    if (auto s = active.load()) {
        std::lock_guard lock{s->mutex};
        if (s->dependencies.size() + s->ledger.size() >= MaxEvidence) { ++s->overflow; return; }
        dependency.epoch = dependency.release ? owner_epoch : s->epoch.load();
        if (!dependency.release && dependency.matched) {
            for (auto it = s->dependencies.rbegin(); it != s->dependencies.rend(); ++it) {
                if (it->epoch == dependency.epoch && it->release && it->address_space == dependency.address_space &&
                    it->address == dependency.address && it->observed == dependency.observed &&
                    it->position <= dependency.position) {
                    dependency.release_channel = it->channel;
                    dependency.release_position = it->position;
                    dependency.known_origin = true;
                    break;
                }
            }
        }
        s->dependencies.push_back(dependency);
    }
}
inline size_t BeginWork() {
    if (!enabled.load(std::memory_order_relaxed)) return MaxEvidence;
    if (auto s = active.load()) { std::lock_guard lock{s->mutex}; return s->ledger.size(); }
    return MaxEvidence;
}
inline void Outcome(bool recorded, size_t begin = 0) {
    if (!enabled.load(std::memory_order_relaxed)) return;
    if (auto s = active.load()) {
        std::lock_guard lock{s->mutex};
        for (size_t i=begin;i<s->ledger.size();++i) {
            auto& e = s->ledger[i];
            if (e.channel == owner_channel && e.position == owner_position &&
                std::strcmp(e.kind, "storage-binding") == 0 && !e.qualified) {
                e.recorded = recorded;
                e.qualified = true;
            }
        }
    }
}
inline void Producer(u64 address, u64 size, const char* kind, bool recorded) {
    if (!enabled.load(std::memory_order_relaxed)) return;
    if (auto s = active.load()) s->Producer({owner_channel, owner_position, address, size, kind, recorded, false, owner_epoch});
}

// This recipe is shared by the real owner adapter and the fault-injection tests. The adapter
// retains resources independently of the CPU terminal and supplies the exact submitted tick.
template <class Env>
void Capture(Session& session, const std::shared_ptr<Request>& request, Env& env) {
    auto& r = *request;
    const auto start = Clock::now();
    r.queue_us = std::chrono::duration_cast<std::chrono::microseconds>(start - (r.deadline - std::chrono::milliseconds(250))).count();
    if (!r.Pending()) { env.ReleaseUnrecorded(); return; }
    if (r.Expired() || session.closed || session.epoch != r.id.epoch) {
        r.Terminal(State::Cancelled, "stale owner"); env.ReleaseUnrecorded(); return;
    }
    try {
        if (!env.Prepare(r)) { r.Terminal(State::Unavailable, env.Reason()); env.ReleaseUnrecorded(); return; }
        env.Copy(r);
        // From this point every error keeps source/staging quarantined until GPU completion.
        env.Unlock();
        const auto wait_start = Clock::now();
        r.tick = env.Submit();
        ++session.submits;
        while (!env.Complete(r.tick)) {
            if (!r.Pending() || r.Expired() || session.closed || session.contaminated) {
                r.Terminal(r.Expired() ? State::Timeout : State::Cancelled, "copy not completed");
                if (r.Expired()) session.disabled = true;
                env.Quarantine(r.tick);
                return;
            }
            env.Poll();
        }
        r.wait_us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - wait_start).count();
        session.wait_us += r.wait_us.load();
        if (!r.Pending() || r.Expired()) {
            r.Terminal(State::Timeout, "completed after deadline");
            session.disabled = true;
        } else if (!env.Validate(r)) {
            r.Terminal(State::Unavailable, "stale-map");
        } else {
            env.Invalidate();
            auto bytes = env.Read();
            session.copied_bytes += bytes.size();
            r.owner_us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
            r.Terminal(State::Ready, "AMG-not-proven;limited-dependency", std::move(bytes));
        }
        env.ReleaseCompleted();
    } catch (...) {
        env.Unlock();
        env.Quarantine(r.tick);
        session.disabled = true;
        r.Terminal(State::Failed, "capture exception; session disabled");
        if constexpr (requires { env.Failure(std::current_exception()); }) env.Failure(std::current_exception());
    }
}

struct Difference {
    size_t offset{};
    Word kind{};
    u32 executed{}, reference{};
};
struct Details {
    std::array<Difference,16> items{};
    size_t count{};
    void push_back(Difference difference) noexcept {
        if (count < items.size()) items[count++] = difference;
    }
    void clear() noexcept { count = 0; }
    size_t size() const noexcept { return count; }
    bool empty() const noexcept { return count == 0; }
    const Difference* begin() const noexcept { return items.data(); }
    const Difference* end() const noexcept { return items.data() + count; }
};
struct Observation {
    std::shared_ptr<Session> session;
    std::shared_ptr<Request> request;
    std::function<u64()> generation;
    size_t comparable{}, differences{}, unavailable{};
    Word ni_kind{Word::NI};
    std::array<u64,4> classes{}, diffs{};
    Details first_differences;
    void Scalar(u32 value, size_t offset, Word kind) {
        auto& r = *request;
        std::lock_guard lock{r.mutex};
        if (r.state != State::Ready) { ++unavailable; return; }
        if (generation() != r.generation) { ++unavailable; ++session->stale; return; }
        if (r.state != State::Ready || session->contaminated || offset < r.id.resume ||
            (offset - r.id.resume + 1) * 4 > r.bytes.size()) { ++unavailable; return; }
        u32 reference;
        std::memcpy(&reference, r.bytes.data() + (offset - r.id.resume) * 4, 4);
        ++comparable;
        ++classes[static_cast<size_t>(kind)];
        if (reference != value) {
            ++differences;
            ++diffs[static_cast<size_t>(kind)];
            if (session->logged_differences.fetch_add(1, std::memory_order_relaxed) < 16) first_differences.push_back({offset, kind, value, reference});
        }
    }
    void Finalize() {
        std::lock_guard lock{request->mutex};
        if (request->state == State::Ready && generation() != request->generation) {
            unavailable += comparable;
            comparable = differences = 0;
            first_differences.clear();
            ++session->stale;
            classes = {}; diffs = {};
        }
        for (size_t i=0;i<classes.size();++i) {
            session->observed_classes[i] += classes[i];
            session->difference_classes[i] += diffs[i];
        }
        session->unknown_words += unavailable;
        session->observed_sources[request->id.source] += comparable;
        session->difference_sources[request->id.source] += differences;
    }
    void Missing(Route route, size_t count) {
        unavailable += count;
        if (route == Route::FrontConsumed) session->front_consumed += count;
        else if (route == Route::NoSplit) session->no_split += count;
        else session->unclassified += count;
    }
    void Ring(std::span<const u32> words, size_t offset) {
        for (auto word : words) Scalar(word, offset++, ni_kind);
    }
};
} // namespace VideoCommon::CmdDiag
