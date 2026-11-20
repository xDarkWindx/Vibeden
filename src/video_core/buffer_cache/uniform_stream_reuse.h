// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

// docs/draw-path-plan.md 32.30 item 1 (BC-U1, policy uniform_stream_reuse): the copies of small uniform buffers a draw
// streams to the GPU, kept so that the next bind of the same guest bytes in the same stream epoch (a scheduler tick, whose
// stream region is not recycled while it is current) binds the copy it already has instead of requesting and filling a new
// one. Our own design after xFritchx uniform_stream_reuse.h: a member of the buffer cache (no global state), serialized
// by its mutex, exact (the bytes are compared, never assumed), with a miss streak guard.
//
// Pure: no Vulkan, no guest memory. `Ref` is the runtime's stream reference (buffer, address, offset). The caller gives the
// bytes it reads from the guest (`current`); the table owns one copy per entry, which is what the caller writes to the
// stream on a miss, so what was compared is what is bound (no TOCTOU between a compare and a second read).
namespace VideoCommon::UniformStreamReuse {

/// The policy's modes, in the order of Core::Policy::UniformStreamReuse.
enum class Mode : std::uint8_t { Off = 0, On = 1, Verify = 2 };

inline constexpr std::size_t NumStages = 5;
inline constexpr std::size_t NumSlots = 18;
inline constexpr std::size_t NumPrivate = NumStages * NumSlots; ///< one entry per (stage, slot)
inline constexpr std::size_t NumHashed = 256 * 2;               ///< 2-way by a hash of (address, size)
inline constexpr std::size_t NumCopies = NumPrivate + NumHashed;
inline constexpr std::uint32_t MaxBytes = 4096;
/// A (stage, slot) that missed this many binds in a row is bound directly for `BypassBinds` binds, then evaluated again.
inline constexpr std::uint32_t MissStreakLimit = 8;
inline constexpr std::uint32_t BypassBinds = 64;

/// The counters of the "Uniform stream reuse" line (relaxed atomics; the buffer binding threads write, the report takes).
struct Counters {
    std::atomic<std::uint64_t> hits{};
    std::atomic<std::uint64_t> misses{};
    std::atomic<std::uint64_t> direct_skips{};       ///< binds that skipped the table (bypass, or larger than MaxBytes)
    std::atomic<std::uint64_t> bytes_saved{};        ///< bytes a hit did not request and copy
    std::atomic<std::uint64_t> verify_mismatches{};  ///< verify: a reused copy differing from the guest's bytes (must be 0)
};
struct Totals {
    std::uint64_t hits{}, misses{}, direct_skips{}, bytes_saved{}, verify_mismatches{};
};
[[nodiscard]] inline Totals Take(Counters& counters) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    return {take(counters.hits), take(counters.misses), take(counters.direct_skips), take(counters.bytes_saved),
            take(counters.verify_mismatches)};
}

/// The runtime's stream reference type, or int for a runtime without one (OpenGL: the table is never created there).
template <class Runtime>
struct StreamRefOf {
    using type = int;
};
template <class Runtime>
    requires requires { typename Runtime::StreamUniformRef; }
struct StreamRefOf<Runtime> {
    using type = typename Runtime::StreamUniformRef;
};

template <class Ref>
class Table {
public:
    struct Copy {
        Ref ref{};
        std::uint64_t tick{};
        std::uint64_t address{};
        std::uint32_t size{};
        bool valid{};
        std::uint8_t* data{}; ///< MaxBytes of the table's arena, owned by the entry slot (moves with it)
    };

    /// What a bind does: reuse `copy`'s ref (Hit), copy the bytes into `fill->data` and then to the stream (Miss), or do
    /// what it did before the table (Direct: the table is bypassed, or the buffer is too large for it).
    struct Verdict {
        enum class Kind : std::uint8_t { Hit, Miss, Direct } kind{Kind::Direct};
        const Copy* copy{}; ///< Hit
        Copy* fill{};       ///< Miss: the entry to fill; Commit it with the stream ref of the copy
    };

    Table() : arena{std::make_unique_for_overwrite<std::uint8_t[]>(NumCopies * MaxBytes)} {
        for (std::size_t i = 0; i < NumCopies; ++i) {
            copies[i].data = arena.get() + i * MaxBytes;
        }
    }

    /// Looks the bind up. `current`: the guest's bytes of [address, address + size), read in place when they are a
    /// contiguous run of one page, else into the caller's scratch: never null for a size the table takes. On a Miss the
    /// caller copies them into `fill->data` and from there to the stream. `epoch`: the stream epoch now.
    [[nodiscard]] Verdict Find(std::size_t stage, std::uint32_t slot, std::uint64_t address, std::uint32_t size,
                               std::uint64_t epoch, const std::uint8_t* current) {
        if (size == 0 || size > MaxBytes || stage >= NumStages || slot >= NumSlots) {
            return {};
        }
        const std::size_t index = stage * NumSlots + slot;
        std::uint32_t& direct = direct_left[index];
        if (direct != 0) {
            if (--direct == 0) {
                miss_streak[index] = 0; // evaluated again
            }
            return {};
        }
        Copy* const candidates[3] = {&copies[index], &copies[NumPrivate + HashedWay(address, size, 0)],
                                     &copies[NumPrivate + HashedWay(address, size, 1)]};
        for (const Copy* candidate : candidates) {
            if (candidate->valid && candidate->tick == epoch && candidate->address == address && candidate->size == size &&
                std::memcmp(candidate->data, current, size) == 0) {
                miss_streak[index] = 0;
                return {Verdict::Kind::Hit, candidate, nullptr};
            }
        }
        if (++miss_streak[index] >= MissStreakLimit) {
            direct = BypassBinds;
        }
        // The private entry is replaced; what it held, still valid in this epoch, moves to its hashed place by swapping
        // the entries (the arena slices swap with them: nothing is copied).
        Copy& entry = copies[index];
        if (entry.valid && entry.tick == epoch) {
            Copy& way = copies[NumPrivate + HashedWay(entry.address, entry.size, next_way++ & 1)];
            std::swap(entry, way);
        }
        entry.valid = false; // filled and committed by the caller
        return {Verdict::Kind::Miss, nullptr, &entry};
    }

    /// The miss was bound: the entry holds the bytes that went to the stream, whose reference is `ref`.
    void Commit(Copy& entry, const Ref& ref, std::uint64_t address, std::uint32_t size, std::uint64_t epoch) {
        entry.ref = ref;
        entry.address = address;
        entry.size = size;
        entry.tick = epoch;
        entry.valid = true;
    }

    /// A new buffer cache state (a channel bind, a device loss): nothing kept means anything.
    void Clear() {
        for (Copy& copy : copies) {
            copy.valid = false;
        }
        miss_streak.fill(0);
        direct_left.fill(0);
    }

private:
    [[nodiscard]] static std::size_t HashedWay(std::uint64_t address, std::uint32_t size, std::uint32_t way) {
        const std::uint64_t mixed = (address * 0x9E3779B97F4A7C15ULL) ^ (std::uint64_t{size} * 0xC2B2AE3D27D4EB4FULL);
        return static_cast<std::size_t>(((mixed >> 40) & 255) * 2 + way);
    }

    std::unique_ptr<std::uint8_t[]> arena;
    std::array<Copy, NumCopies> copies{};
    std::array<std::uint32_t, NumPrivate> miss_streak{};
    std::array<std::uint32_t, NumPrivate> direct_left{};
    std::uint32_t next_way{};
};

/// The line (Perf group, basic level), printed while the policy is not off.
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Uniform stream reuse (BC-U1, draw-path-plan 32.30): uniform_stream_reuse="
        << (mode == Mode::Verify ? "verify" : mode == Mode::On ? "on" : "off") << "; hits " << rate(t.hits)
        << "/s, misses " << rate(t.misses) << "/s, bound directly " << rate(t.direct_skips) << "/s, bytes saved "
        << rate(t.bytes_saved) << "/s; verify mismatches (must be 0) " << t.verify_mismatches << " in the window";
    return out.str();
}

} // namespace VideoCommon::UniformStreamReuse
