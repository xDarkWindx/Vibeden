// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Tegra {

// Native QMD 3.0 dependency scheduling; nonempty grids require a dispatch backend.
class NativeQmdScheduler {
public:
    using Word = std::uint32_t;
    using Address = std::uint64_t;
    using Descriptor = std::array<Word, 64>;
    static constexpr std::array<Word, 3> ReleaseWords{24, 28, 52};
    struct DiagnosticState {
        std::int32_t dependencies{};
        std::int32_t deferred{};
        Word flags{};
    };
    DiagnosticState Inspect(Address address) const {
        const auto it = states.find(address);
        if (it == states.end()) return {};
        const auto& state = it->second;
        return {state.dependencies, state.deferred,
                Word(state.loaded) | Word(state.scheduled) << 1 | Word(state.completed) << 2};
    }
    /// Hard bound on the number of distinct QMD addresses tracked (docs/test-suite-health.md T1.4). A QMD's state is its
    /// identity: forgetting a completed one would let a later action run it (dispatch, releases, chained QMDs) again.
    /// So nothing is ever dropped; a NEW address with the map full is refused with "QMD history limit" before any
    /// state, read or release, and known addresses keep working.
    /// 2^18 entries: libstdc++ node 32 B (measured: tools in docs T1.4) plus malloc and bucket overhead, kept under
    /// ~32 MiB with a conservative 128 B per entry (MSVC's list nodes are larger). One scheduler per address space.
    static constexpr std::size_t kDefaultMaxStates = std::size_t{1} << 18;
    explicit NativeQmdScheduler(std::size_t max_states = kDefaultMaxStates) : max_states{max_states} {}
    /// SL-4 (docs/critical-path-study.md 8.6, front_release_notes=all; own port of xDarkWindx/xLichx 1d471c6 native_qmd.h
    /// OwnTable, CopyStates, BeginAttempt): the split's front runs the scheduling on a table of its own ahead of the back
    /// (VideoCommon::FrontQmdView). It takes the back's QMD states over while the back runs nothing (CopyStatesFrom;
    /// the map reuses its nodes), and runs a signal it may have to take back: from BeginAttempt on, Signal records the
    /// state each QMD had before it changed it, until CommitAttempt keeps the changes or RollbackAttempt restores them.
    void CopyStatesFrom(const NativeQmdScheduler& other) {
        if (this == &other) {
            return;
        }
        const bool same_source = synced_from_id == other.instance_id && other.epoch >= synced_epoch &&
                                 (other.epoch - synced_epoch) <= kRecentSize;
        if (same_source) {
            auto sync_addr = [&](Address addr) {
                const auto it = other.states.find(addr);
                if (it != other.states.end()) {
                    states.insert_or_assign(addr, it->second);
                } else {
                    states.erase(addr);
                }
            };
            for (const Address addr : local_touched) {
                sync_addr(addr);
            }
            local_touched.clear();
            for (std::uint64_t e = synced_epoch; e < other.epoch; ++e) {
                sync_addr(other.recent_addrs[e & kRecentMask]);
            }
            synced_epoch = other.epoch;
            return;
        }
        states = other.states;
        local_touched.clear();
        synced_from_id = other.instance_id;
        synced_epoch = other.epoch;
    }
    [[nodiscard]] std::size_t StateCount() const {
        return states.size();
    }
    [[nodiscard]] std::uint64_t InstanceId() const noexcept {
        return instance_id;
    }
    void BeginAttempt() {
        undo.clear();
        attempting = true;
    }
    void CommitAttempt() {
        undo.clear();
        attempting = false;
    }
    void RollbackAttempt() {
        // Newest first: each QMD ends with the state it had before the attempt.
        for (auto it = undo.rbegin(); it != undo.rend(); ++it) {
            if (it->had) {
                states.insert_or_assign(it->address, it->state);
            } else {
                states.erase(it->address);
            }
            NoteMutated(it->address);
        }
        undo.clear();
        attempting = false;
    }
    struct RejectShaderDispatch { bool operator()(const Descriptor&) const { return false; } };
    template <typename Read, typename Release>
    std::string_view Signal(Address address, Word argument, Read read, Release release) {
        return Signal(address, argument, read, release, RejectShaderDispatch{});
    }
    template <typename Read, typename Release, typename Dispatch>
    std::string_view Signal(Address address, Word argument, Read read, Release release, Dispatch dispatch) {
        struct Pending { Address address; Word action; Word count; };
        // A dispatch the backend cannot run is skipped but still completes, so its semaphore
        // releases and dependent QMDs do not leave the game waiting.
        bool dispatch_skipped = false;
        std::array<Pending, 256> pending{};
        std::size_t count = 1;
        pending[0] = {address, argument & 15, ((argument >> 14) & 0x3ff) + 1};
        for (std::size_t i = 0; i < count; ++i) {
            const auto request = pending[i];
            // Refuse before creating anything: no state, read or release for an address that cannot be remembered.
            if (states.size() >= max_states && !states.contains(request.address)) return "QMD history limit";
            if (attempting) [[unlikely]] {
                const auto found = states.find(request.address);
                undo.push_back(found != states.end() ? Undo{request.address, found->second, true}
                                                     : Undo{request.address, State{}, false});
            }
            auto& state = states[request.address];
            NoteMutated(request.address);
            // The descriptor is only ever used inside this iteration: read where it is used, never kept in the state.
            Descriptor descriptor{};
            if (request.action == 3 || request.action == 2) {
                if (request.action == 3 || !state.loaded) {
                    if (!read(request.address, descriptor)) return "unmapped QMD";
                    const auto& qmd = descriptor;
                    if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100)) return "unsupported QMD version or queue";
                    if constexpr (std::is_same_v<Dispatch, RejectShaderDispatch>) {
                        if (qmd[12] && (qmd[13] & 0xffff) && (qmd[14] & 0xffff))
                            return "native shader dispatch required";
                    }
                    state.dependencies = std::int32_t((qmd[4] >> 14) & 0xffff) + state.deferred;
                    state.deferred = 0;
                    state.loaded = true;
                    state.completed = false;
                }
                state.scheduled = true;
            } else if (request.action == 7 || request.action == 12) {
                const auto delta = request.action == 7 ? -std::int32_t(request.count) : std::int32_t(request.count);
                if (!state.loaded || state.completed) { state.deferred += delta; continue; }
                state.dependencies += delta;
            } else if (request.action == 0 || request.action == 1) {
                continue;
            } else {
                return "unsupported PCAS action";
            }
            if (!state.loaded || !state.scheduled || state.completed || state.dependencies > 0) continue;
            if (state.dependencies < 0) return "QMD dependency underflow";
            // The SDK patches release payloads while a scheduled QMD is
            // waiting for its remaining dependencies. Fetch them at execution.
            if (!read(request.address, descriptor)) return "unmapped QMD";
            const auto qmd = descriptor;
            if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100)) return "unsupported QMD version or queue";
            // Validate every release slot before making any visible.
            for (const Word base : ReleaseWords) {
                const Word flags = qmd[base + 1];
                if (!(flags & (1U << 23))) continue;
                const bool add = (flags & (1U << 26)) != 0;
                if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 ||
                    (add && (flags & (7U << 20)))) return "unsupported QMD release format";
                if (add) {
                    if constexpr (!std::is_invocable_r_v<bool, Release, Address, Word, Word>)
                        return "unsupported QMD reduction callback";
                }
            }
            if (qmd[12] && (qmd[13] & 0xffff) && (qmd[14] & 0xffff) && !dispatch(qmd)) {
                dispatch_skipped = true;
            }
            state.completed = true;
            for (const Word base : ReleaseWords) {
                const Word flags = qmd[base + 1];
                if (!(flags & (1U << 23))) continue;
                const Address destination = (Address{flags & 0xff} << 32) | qmd[base];
                bool released{};
                if constexpr (std::is_invocable_r_v<bool, Release, Address, Word, Word>) {
                    released = release(destination, qmd[base + 2], flags);
                } else {
                    released = release(destination, qmd[base + 2]);
                }
                if (!released) return "unmapped QMD release";
            }
            if (qmd[16] & 1) {
                const Word action = (qmd[16] >> 1) & 7;
                if (action != 4 && action != 3 && action != 1) return "unsupported dependent QMD action";
                if (count == pending.size()) return "QMD chain limit";
                pending[count++] = {Address{qmd[15]} << 8, action == 4 ? 7U : action == 3 ? 3U : 2U, 1};
            }
            if (qmd[16] & (1U << 5)) return "second dependent QMD unsupported";
        }
        return dispatch_skipped ? std::string_view{"native shader dispatch skipped"} : std::string_view{};
    }
private:
    struct State {
        std::int32_t dependencies{};
        std::int32_t deferred{};
        bool loaded{};
        bool scheduled{};
        bool completed{};
    };
    struct Undo {
        Address address;
        State state;
        bool had;
    };
    void NoteMutated(Address address) {
        recent_addrs[epoch & kRecentMask] = address;
        ++epoch;
        if (synced_from_id != 0) {
            local_touched.push_back(address);
        }
    }
    static constexpr std::size_t kRecentSize = 4096;
    static constexpr std::size_t kRecentMask = kRecentSize - 1;
    static inline std::atomic<std::uint64_t> next_instance_id{1};
    std::uint64_t instance_id{next_instance_id.fetch_add(1, std::memory_order_relaxed)};
    std::uint64_t epoch{};
    std::array<Address, kRecentSize> recent_addrs{};
    std::uint64_t synced_from_id{};
    std::uint64_t synced_epoch{};
    std::vector<Address> local_touched;
    std::size_t max_states;
    std::unordered_map<Address, State> states;
    std::vector<Undo> undo; ///< SL-4: see BeginAttempt
    bool attempting{};
};

/// docs/draw-path-plan.md 32.20 item 2 (C3-E2): the releases of an inline QMD (method 0x107), from its 64 words alone,
/// by the rule NativeQmdScheduler::Signal applies when it runs the QMD, so the split's front can note them without
/// reading guest memory (the words are the front's own registers). `eligible` only for a QMD Signal would run at once
/// and release with no dependency or chain in the way: version 3.0, no queue bit, no dependencies, no dependent QMD, and
/// every enabled release of a format Signal accepts. The slots are the enabled releases in the order Signal runs them.
struct InlineQmdRelease {
    NativeQmdScheduler::Address destination{}; ///< the GPU address the release writes
    NativeQmdScheduler::Word payload{};
    bool is_add{}; ///< a reduction (add) of `payload` into the word, not a store
};
struct InlineQmdReleases {
    std::array<InlineQmdRelease, 3> slots{};
    std::size_t count{};
    bool eligible{};
};
[[nodiscard]] inline InlineQmdReleases ExtractInlineQmdReleases(
    std::span<const NativeQmdScheduler::Word, 64> qmd) noexcept {
    using Word = NativeQmdScheduler::Word;
    InlineQmdReleases out;
    if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100)) {
        return out;
    }
    if (((qmd[4] >> 14) & 0xffff) != 0 || (qmd[16] & 1)) {
        return out;
    }
    for (const Word base : NativeQmdScheduler::ReleaseWords) {
        const Word flags = qmd[base + 1];
        if (!(flags & (1U << 23))) {
            continue;
        }
        const bool add = (flags & (1U << 26)) != 0;
        if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 || (add && (flags & (7U << 20)))) {
            return out; // Signal would refuse the format after dispatching: nothing is noted
        }
        out.slots[out.count++] = {(NativeQmdScheduler::Address{flags & 0xff} << 32) | qmd[base], qmd[base + 2], add};
    }
    out.eligible = true;
    return out;
}

} // namespace Tegra
