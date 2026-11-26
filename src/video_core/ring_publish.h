// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstdint>

// Policy front_publish (VideoCommon::GpuSplit::Commit): when the split's front makes the words it wrote to the ring
// visible to the back. "batch" (the default before this policy): every `publish_every` words (8 right after a drain,
// doubling to 256), and at every explicit Publish (a drain, a wait for ring space, the GPU thread between commands).
// "back-idle" (our port of the Lichii's rule, xLichx build-341 9c9a1dfa, gpu_split.h PublishIfDue; the same as the
// Fritchii v6's EXP39 & 1, c36d853): the back, when it finds nothing to run, stores the position it waits at
// (back_idle_at); the front, once it holds at least AfterIdle words past what it published, publishes if the back waits
// at that very position, instead of holding up to 256 words while the back idles.
//
// Ordering: this is only a hint for WHEN to publish. Publish itself (the seq_cst store of `published` and the load of
// `back_waiting`, against the back's seq_cst store of `back_waiting`, load of `wake` and reload of `published`) is the
// Dekker pair that keeps the back from sleeping on words already published; it is unchanged. A stale back_idle_at only
// moves a publish later (back to the batch rule) or earlier (an extra publish, harmless): published positions only grow
// and the back stores a position it has run up to, so back_idle_at == published can only hold while the back has run
// everything published, i.e. while it waits or is about to.
// Pure: the caller (GpuSplit) owns the positions and the atomic, and loads it only through `load_idle`.
namespace VideoCommon::RingPublish {

/// The modes (the policy front_publish is retired: BackIdle is always on).
enum class Mode : std::uint8_t { Batch = 0, BackIdle = 1 };

/// The fewest words the front holds before it publishes to a back that waits for them (the references' PublishAfterWait):
/// a back faster than the front would otherwise wake for each entry.
inline constexpr std::uint64_t AfterIdle = 8;
/// back_idle_at before the back first waits (and after a stop): matches no published position.
inline constexpr std::uint64_t NotIdle = ~std::uint64_t{0};

/// Why the front publishes after a commit.
enum class Cause : std::uint8_t {
    None,     ///< not yet
    Batch,    ///< publish_every words held
    BackIdle, ///< AfterIdle words held and the back waits at the last published position
};

/// The unpublished count from which Commit asks AfterCommit: with back-idle, the smaller of publish_every and AfterIdle,
/// so a commit below it costs no load of the back's atomic.
[[nodiscard]] constexpr std::uint64_t CheckFrom(Mode mode, std::uint64_t publish_every) {
    return mode == Mode::BackIdle && AfterIdle < publish_every ? AfterIdle : publish_every;
}

/// After a commit that left `write_position` with `published` published: whether to publish now, and why.
/// `load_idle()` returns the back's back_idle_at; it is called only when the batch rule does not already publish.
template <class LoadIdle>
[[nodiscard]] Cause AfterCommit(Mode mode, std::uint64_t write_position, std::uint64_t published,
                                std::uint64_t publish_every, LoadIdle&& load_idle) {
    const std::uint64_t unpublished = write_position - published;
    if (unpublished >= publish_every) {
        return Cause::Batch;
    }
    if (mode == Mode::BackIdle && unpublished >= AfterIdle && load_idle() == published) {
        return Cause::BackIdle;
    }
    return Cause::None;
}

/// Statistics only (the "Split handoffs" line): publishes by cause and the words they carried, written by the front
/// with relaxed atomics while the statistics run, taken by the report.
struct Counters {
    std::atomic<std::uint64_t> batch{};
    std::atomic<std::uint64_t> back_idle{};
    std::atomic<std::uint64_t> explicit_publishes{}; ///< drains, waits for space, the GPU thread's turns
    std::atomic<std::uint64_t> words{};
};

inline void Count(Counters& counters, Cause cause, std::uint64_t words) {
    auto& counter = cause == Cause::Batch      ? counters.batch
                    : cause == Cause::BackIdle ? counters.back_idle
                                               : counters.explicit_publishes;
    counter.fetch_add(1, std::memory_order_relaxed);
    counters.words.fetch_add(words, std::memory_order_relaxed);
}

} // namespace VideoCommon::RingPublish
