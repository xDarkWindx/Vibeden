// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "video_core/native_qmd.h"

namespace VideoCommon {

/// docs/critical-path-study.md 8.3 to 8.6 (SL-4, policy front_release_notes=all): the QMD scheduling of one back table
/// (Tegra::NativeQmdScheduler), run on the split's front ahead of the back on a table of its own, so that what a compute
/// QMD launched by a PCAS signal releases is known when the signal is sent and an acquire on it need not drain. Own port
/// of the mechanism of xDarkWindx/xLichx 1d471c6 (front_qmd.h FrontQmdView), on our structures.
///
/// The table is the back's as long as the front reads the descriptors the back will read. The front values a signal
/// before it sends it (the back cannot have run it), reading each descriptor the scheduling asks for:
///  - from the signal's own inline QMD (LOAD_INLINE_QMD_DATA, which the back writes right before it launches);
///  - from the last inline QMD sent to that address and not yet run by the back, when that is the last write sent there;
///  - from guest memory, once the back ran every write sent to its 256-byte granule, on a page the GPU never wrote (the
///    GPU-written page bits, fed with gpu_written_lists=cut).
/// What the front cannot place is a write anywhere: an entry it did not send itself (another engine, the puller, an
/// entry it does not classify: seen as a gap in the positions, BeginEntry), an inline upload whose range it cannot tell, a
/// signal it did not value. Where the back has yet to run a write the front cannot read past, the signal waits: what
/// the attempt changed in the table is taken back (BeginAttempt) and the table stops being the back's (Current false).
/// Where the front cannot read what the back will read (a GPU-written page, a release of the same signal into a QMD it
/// reads, a change of the mappings, another engine signalling the same back table) it loses the table. A signal not
/// valued is a blind write (ReleaseNotes::NoteBlind) and a write anywhere. The front takes the back's table over again
/// once the back has run everything it sent (Retake), checked at each compute entry while the table is not current.
///
/// Differs from the reference: no late valuation of waiting signals (with our gap rule a waiting signal always finds a
/// later write; the next retake values nothing but restores the table) and no reads of QMDs patched by queued inline
/// uploads (an upload over a QMD granule makes the signal wait). Pure: the caller's Env does the memory, the split and
/// the notes. Front thread only.
class FrontQmdView {
public:
    using Descriptor = Tegra::NativeQmdScheduler::Descriptor;
    using Address = Tegra::NativeQmdScheduler::Address;

    /// Why a signal was not valued.
    enum class Result : std::uint8_t {
        Valued,     ///< the releases are known
        Waited,     ///< a write the back has not run is in the way: the table stops being current
        Behind,     ///< the table was not current already
        Unreadable, ///< a descriptor on a page the GPU wrote (or the page bits are not fed): lost
        ReleasedInto, ///< a release of the signal writes into a QMD it reads: lost
        Mappings,   ///< the mappings changed since the table was the back's, or during the reads: lost
        Shared,     ///< another engine signalled the same back table: lost
        Count,
    };
    static constexpr std::size_t ResultCount = static_cast<std::size_t>(Result::Count);

    /// One release the scheduling ran, in order: the GPU address, the payload and the flags as Signal gives them.
    struct Release {
        Address gpu{};
        std::uint32_t payload{};
        std::uint32_t flags{};
        [[nodiscard]] bool IsAdd() const {
            return (flags & (1U << 26)) != 0;
        }
    };

    explicit FrontQmdView(std::size_t max_states = Tegra::NativeQmdScheduler::kDefaultMaxStates) : table{max_states} {}

    [[nodiscard]] bool Current() const {
        return current;
    }
    [[nodiscard]] const Tegra::NativeQmdScheduler& Table() const {
        return table;
    }
    /// The releases of the signal last valued (Value), in the order the back runs them.
    [[nodiscard]] const std::vector<Release>& Releases() const {
        return releases;
    }

    /// The back ran everything sent up to `position` and runs nothing: the table becomes `back`'s, as of `generation`.
    void Retake(const Tegra::NativeQmdScheduler& back, std::uint64_t position, std::uint64_t generation,
                std::uint64_t external_range_seq = 0) {
        table.CopyStatesFrom(back);
        current = true;
        known_end = position;
        table_generation = generation;
        seen_external_range_seq = external_range_seq;
    }
    /// The table is no longer the back's (the engine changed its context, another engine signalled the same table).
    void Lose() {
        current = false;
    }

    // ---- What the front sends, in order; `position`: the ring position before or after the entry ----

    /// Before an entry the front sends from the compute engine: entries sent since the last EndEntry were not the
    /// view's, and may have written anywhere.
    void BeginEntry(std::uint64_t position) {
        if (position != known_end) {
            last_unplaced = (std::max)(last_unplaced, position);
        }
    }
    /// Before a compute entry when the split tracks the newest non-compute entry that may write guest memory
    /// (`external_writer_pos`): pure 3D draws/state/macros do not write QMDs, so only an external writer past
    /// `known_end` advances `last_unplaced`.
    void BeginEntryWithWriter(std::uint64_t position, std::uint64_t external_writer_pos) {
        if (position != known_end && external_writer_pos > known_end) {
            last_unplaced = (std::max)(last_unplaced, external_writer_pos);
        }
    }
    /// Before a compute entry when the split tracks both unranged external writers (`external_writer_pos`)
    /// and ranged external writers (`external_ranges` ring indexed by `external_range_seq`): only unranged
    /// writers or ring overflows advance `last_unplaced`; ranged writes mark only their affected granules
    /// (or the O(1) `large_writes` ring for writes > 4 KiB).
    template <class Range>
    void BeginEntryWithRanges(std::uint64_t position, std::uint64_t external_writer_pos,
                              std::uint64_t external_range_seq, const Range* ranges, std::size_t range_cap,
                              std::uint64_t consumed) {
        if (position != known_end && external_writer_pos > known_end) {
            PlaceUnplaced(external_writer_pos, 1);
        }
        if (external_range_seq != seen_external_range_seq) {
            const std::uint64_t delta = external_range_seq - seen_external_range_seq;
            if (delta > range_cap) {
                // Ring overflowed since last compute entry: conservatively fold newest ranged write into last_unplaced.
                const auto& newest = ranges[(external_range_seq - 1) % range_cap];
                if (newest.position > known_end) {
                    PlaceUnplaced(newest.position, 5);
                }
            } else {
                for (std::uint64_t seq = seen_external_range_seq; seq < external_range_seq; ++seq) {
                    const auto& entry = ranges[seq % range_cap];
                    if (entry.position > known_end && entry.device_end > entry.device_begin) {
                        PlaceExternalRange(entry.device_begin, entry.device_end, entry.position, consumed);
                    }
                }
            }
            seen_external_range_seq = external_range_seq;
        }
    }
    /// Places a ranged external write [dev_begin, dev_end) at `position`: small writes (<= 4 KiB) go into the
    /// granule table; larger writes (e.g. 2D blits or bulk DMA copies) go into the O(1) `large_writes` ring
    /// so they never pollute `cells` with hash collisions.
    void PlaceExternalRange(std::uint64_t dev_begin, std::uint64_t dev_end, std::uint64_t position,
                            std::uint64_t consumed) {
        const std::uint64_t bytes = dev_end - dev_begin;
        if (bytes == 0) {
            return;
        }
        if (bytes <= 4096) {
            PlaceWrite(dev_begin, bytes, position, 4);
            return;
        }
        LargeWrite& slot = large_writes[large_write_count % large_writes.size()];
        if (slot.position > consumed) {
            // Evicting a still-unconsumed large range: fold its position conservatively into last_unplaced.
            PlaceUnplaced(slot.position, 6);
        }
        slot = {dev_begin, dev_end, position};
        ++large_write_count;
    }
    /// After it: the next BeginEntry at `position` follows without a gap.
    void EndEntry(std::uint64_t position) {
        known_end = position;
    }
    /// A write the front cannot place, in the entry that ends at `position`.
    void PlaceUnplaced(std::uint64_t position, std::uint8_t tag = 7) {
        if (position > last_unplaced) {
            last_unplaced = position;
            last_unplaced_tag = tag;
        }
    }
    /// A write of `bytes` bytes at the device address `device`, in the entry that ends at `position`.
    void PlaceWrite(std::uint64_t device, std::uint64_t bytes, std::uint64_t position, std::uint8_t tag = 0) {
        if (bytes == 0) {
            return;
        }
        for (std::uint64_t granule = device >> GranuleBits; granule <= (device + bytes - 1) >> GranuleBits; ++granule) {
            Cell& cell = cells[Slot(granule)];
            // A cell keeps the highest position it saw: every write it ever held ran once that one did (ReleaseNotes).
            if (cell.key == granule || position >= cell.position) {
                const std::uint64_t prev = cell.key == granule ? cell.position : 0;
                const std::uint8_t next_tag = position >= prev ? tag : cell.tag;
                cell = {granule, (std::max)(position, prev), next_tag};
            }
        }
    }
    /// LOAD_INLINE_QMD_DATA: the entry that ends at `position` writes `qmd` to the QMD at `device` (256-byte aligned).
    void PlaceInline(std::uint64_t device, const Descriptor& qmd, std::uint64_t position) {
        PlaceWrite(device, sizeof(Descriptor), position, 0);
        InlineWrite& written = inline_writes[inline_count % inline_writes.size()];
        ++inline_count;
        written = {device, position, qmd};
    }
    /// An inline upload of the compute engine starts (exec_upload): the device range it writes, if the front can tell.
    void BeginUpload(std::optional<std::pair<std::uint64_t, std::uint64_t>> device_range) {
        upload_range = device_range;
    }
    /// The entry that ends at `position` may write the current inline upload (a data word, a partial flush).
    void PlaceUpload(std::uint64_t position) {
        PlaceUploadRange(upload_range, position);
    }
    /// Variant taking an explicit per-engine upload range when multiple compute engines share one FrontQmdView.
    void PlaceUploadRange(const std::optional<std::pair<std::uint64_t, std::uint64_t>>& range, std::uint64_t position) {
        if (range) {
            PlaceWrite(range->first, range->second - range->first, position, 2);
        } else {
            PlaceUnplaced(position, 2);
        }
    }
    /// Patches `size` uploaded bytes at linear contiguous (`gpu_addr`, `device_addr`) into any matching queued
    /// inline QMD overlays (or creates an overlay from guest memory when no unrun write sits ahead of the granule
    /// and its page is not GPU-written). Keeps `inline_writes` strictly sorted by ring `position`.
    template <class Env>
    bool PatchUploadBytes(const Env& env, Address gpu_addr, std::uint64_t device_addr, const std::uint8_t* data,
                          std::uint64_t size, std::uint64_t position) {
        if (size == 0) {
            return true;
        }
        if ((gpu_addr & (sizeof(Descriptor) - 1)) != (device_addr & (sizeof(Descriptor) - 1))) {
            PlaceWrite(device_addr, size, position);
            return false;
        }
        const std::uint64_t consumed = env.Consumed();
        bool all_overlaid = true;
        std::uint64_t offset = 0;
        while (offset < size) {
            const std::uint64_t cur_dev = device_addr + offset;
            const std::uint64_t gran_dev = cur_dev & ~std::uint64_t{sizeof(Descriptor) - 1};
            const std::uint64_t in_gran = cur_dev - gran_dev;
            const std::uint64_t chunk = (std::min)(size - offset, std::uint64_t{sizeof(Descriptor)} - in_gran);
            const Address gran_gpu = gpu_addr + offset - in_gran;
            const std::uint64_t old_target = Target(gran_dev >> GranuleBits, consumed);

            const InlineWrite* found = nullptr;
            bool found_is_newest = false;
            const std::size_t count = (std::min)(inline_count, inline_writes.size());
            for (std::size_t i = 1; i <= count; ++i) {
                const InlineWrite& written = inline_writes[(inline_count - i) % inline_writes.size()];
                if (written.position <= consumed) {
                    break;
                }
                if (written.device == gran_dev) {
                    if (written.position == old_target) {
                        found = &written;
                        found_is_newest = (i == 1);
                    }
                    break;
                }
            }
            if (found != nullptr) {
                if (found_is_newest) {
                    InlineWrite& newest = inline_writes[(inline_count - 1) % inline_writes.size()];
                    std::memcpy(reinterpret_cast<std::uint8_t*>(newest.qmd.data()) + in_gran, data + offset,
                                static_cast<std::size_t>(chunk));
                    newest.position = position;
                    PlaceWrite(gran_dev, sizeof(Descriptor), position, 0);
                } else {
                    Descriptor patched = found->qmd;
                    std::memcpy(reinterpret_cast<std::uint8_t*>(patched.data()) + in_gran, data + offset,
                                static_cast<std::size_t>(chunk));
                    PlaceInline(gran_dev, patched, position);
                }
            } else if (in_gran == 0 && chunk == sizeof(Descriptor)) {
                // Full 256-byte QMD overwrite needs no guest read, so it stays overlaid regardless of older writes.
                Descriptor qmd{};
                std::memcpy(qmd.data(), data + offset, sizeof(Descriptor));
                PlaceInline(gran_dev, qmd, position);
            } else if (old_target <= consumed && env.Readable(gran_dev) && env.Mapped(gran_gpu, sizeof(Descriptor))) {
                Descriptor qmd{};
                env.Read(gran_gpu, qmd);
                std::memcpy(reinterpret_cast<std::uint8_t*>(qmd.data()) + in_gran, data + offset,
                            static_cast<std::size_t>(chunk));
                PlaceInline(gran_dev, qmd, position);
            } else {
                PlaceWrite(gran_dev, sizeof(Descriptor), position, 1);
                all_overlaid = false;
            }
            offset += chunk;
        }
        return all_overlaid;
    }
    /// Advances any active inline QMD overlays overlapping `[device_addr, device_addr + size)` to `position`
    /// when a deferred partial upload flushes to guest memory at `position` (keeping overlays live past flush).
    void ExtendUploadOverlays(std::uint64_t device_addr, std::uint64_t size, std::uint64_t consumed,
                              std::uint64_t position) {
        if (size == 0) {
            return;
        }
        const std::uint64_t first_gran = device_addr & ~std::uint64_t{sizeof(Descriptor) - 1};
        const std::uint64_t last_gran = (device_addr + size - 1) & ~std::uint64_t{sizeof(Descriptor) - 1};
        for (std::uint64_t gran = first_gran; gran <= last_gran; gran += sizeof(Descriptor)) {
            const std::uint64_t old_target = Target(gran >> GranuleBits, consumed);
            const InlineWrite* found = nullptr;
            bool found_is_newest = false;
            const std::size_t count = (std::min)(inline_count, inline_writes.size());
            for (std::size_t i = 1; i <= count; ++i) {
                const InlineWrite& written = inline_writes[(inline_count - i) % inline_writes.size()];
                if (written.position <= consumed) {
                    break;
                }
                if (written.device == gran) {
                    if (written.position == old_target) {
                        found = &written;
                        found_is_newest = (i == 1);
                    }
                    break;
                }
            }
            if (found != nullptr) {
                if (found_is_newest) {
                    inline_writes[(inline_count - 1) % inline_writes.size()].position = position;
                    PlaceWrite(gran, sizeof(Descriptor), position);
                } else {
                    const Descriptor copy = found->qmd;
                    PlaceInline(gran, copy, position);
                }
            } else {
                PlaceWrite(gran, sizeof(Descriptor), position);
            }
        }
    }

    // ---- Valuing a signal ----

    /// Values the PCAS action `argument` on the QMD at `address` (`inline_qmd`: the QMD the same entry writes there)
    /// before its entry is sent. The back has run everything below `env.Consumed()`. `generation`: the mappings'
    /// generation now (stable). On Valued, Releases() holds what the back will release. Env:
    ///   std::uint64_t Consumed() const
    ///   bool Mapped(Address, std::uint64_t size) const          (MemoryManager::IsFullyMappedRange)
    ///   std::optional<std::uint64_t> Device(Address) const      (MemoryManager::GpuToCpuAddress)
    ///   bool Readable(std::uint64_t device) const               (page bits fed and the page never GPU-written)
    ///   void Read(Address, Descriptor&) const                   (guest memory, as it is)
    template <class Env>
    [[nodiscard]] Result Value(const Env& env, Address address, std::uint32_t argument, const Descriptor* inline_qmd,
                               std::uint64_t generation) {
        releases.clear();
        reads.clear();
        if (!current) {
            return Result::Behind;
        }
        if (generation != table_generation) {
            current = false;
            return Result::Mappings;
        }
        const std::uint64_t consumed = env.Consumed();
        std::optional<Result> failure;
        const auto read = [&](Address qmd_address, Descriptor& descriptor) {
            if (!env.Mapped(qmd_address, sizeof(Descriptor))) {
                return false; // as the back: "unmapped QMD"
            }
            if (inline_qmd != nullptr && qmd_address == address) {
                descriptor = *inline_qmd;
            } else if (const auto why = ReadDescriptor(env, qmd_address, consumed, descriptor)) {
                failure = why;
                return false; // stops the scheduling, which is taken back
            }
            // A release this signal ran before writes into the QMD: the back may read it changed.
            if (ReleasedInto(env, qmd_address)) {
                failure = Result::ReleasedInto;
                return false;
            }
            reads.push_back(qmd_address);
            return true;
        };
        const auto release = [&](Address destination, std::uint32_t payload, std::uint32_t flags) {
            if (!env.Mapped(destination, sizeof(std::uint32_t))) {
                return false; // as the back: "unmapped QMD release"
            }
            releases.push_back({destination, payload, flags});
            return true;
        };
        table.BeginAttempt();
        (void)table.Signal(address, argument, read, release, [](const Descriptor&) { return true; });
        if (failure) {
            table.RollbackAttempt();
            releases.clear();
            if (*failure != Result::Waited) {
                current = false;
            }
            return *failure;
        }
        // An error the back hits too (the scheduling's own refusals) leaves the table as the back's: kept.
        table.CommitAttempt();
        return Result::Valued;
    }
    /// After a signal that was not valued: the table is not the back's.
    void NotValued() {
        current = false;
    }

    enum class WaitReason : std::uint8_t {
        None,
        Unplaced,
        LargeWrite,
        CellWrite,
        CellCollision,
        InlineMismatch,
    };
    [[nodiscard]] WaitReason LastWaitReason() const noexcept {
        return last_wait_reason;
    }
    [[nodiscard]] std::uint8_t LastWaitTag() const noexcept {
        return last_wait_tag;
    }

private:
    static constexpr unsigned GranuleBits = 8; ///< a QMD: 256 bytes at a 256-byte boundary
    static constexpr std::size_t SlotBits = 12;

    struct Cell {
        std::uint64_t key{};      ///< device >> GranuleBits
        std::uint64_t position{}; ///< the last write placed there (0: none)
        std::uint8_t tag{};       ///< 0=inline, 1=patch_fail, 2=upload_skip, 3=qmd_release, 4=ext_range
    };
    struct InlineWrite {
        std::uint64_t device{};
        std::uint64_t position{};
        Descriptor qmd{};
    };
    struct LargeWrite {
        std::uint64_t dev_begin{};
        std::uint64_t dev_end{};
        std::uint64_t position{};
    };

    [[nodiscard]] static std::size_t Slot(std::uint64_t granule) {
        return static_cast<std::size_t>((granule ^ (granule >> SlotBits)) & ((std::size_t{1} << SlotBits) - 1));
    }
    /// The last write sent that may have written the granule, as a position (0: none since the start).
    [[nodiscard]] std::uint64_t Target(std::uint64_t granule, std::uint64_t consumed,
                                       WaitReason* out_reason = nullptr,
                                       std::uint8_t* out_tag = nullptr) const {
        std::uint64_t target = last_unplaced;
        WaitReason reason = last_unplaced > consumed ? WaitReason::Unplaced : WaitReason::None;
        std::uint8_t tag = last_unplaced > consumed ? last_unplaced_tag : 0;
        const std::uint64_t gran_begin = granule << GranuleBits;
        const std::uint64_t gran_end = gran_begin + (std::uint64_t{1} << GranuleBits);
        const std::size_t live_large = (std::min)(large_write_count, large_writes.size());
        for (std::size_t i = 0; i < live_large; ++i) {
            const LargeWrite& lw = large_writes[i];
            if (lw.position > target && lw.position > consumed && gran_end > lw.dev_begin &&
                gran_begin < lw.dev_end) {
                target = lw.position;
                reason = WaitReason::LargeWrite;
                tag = 4;
            }
        }
        const Cell& cell = cells[Slot(granule)];
        if (cell.position != 0 && (cell.key == granule || cell.position > consumed)) {
            // Another granule's queued write: one to ours may hide under it, at or before its position.
            if (cell.position > target) {
                target = cell.position;
                reason = cell.key == granule ? WaitReason::CellWrite : WaitReason::CellCollision;
                tag = cell.tag;
            }
        }
        if (out_reason != nullptr) {
            *out_reason = reason;
        }
        if (out_tag != nullptr) {
            *out_tag = tag;
        }
        return target;
    }
    /// The QMD at `qmd_address` as the back will read it, or why the front cannot read it.
    template <class Env>
    [[nodiscard]] std::optional<Result> ReadDescriptor(const Env& env, Address qmd_address, std::uint64_t consumed,
                                                       Descriptor& descriptor) const {
        const auto device = env.Device(qmd_address);
        if (!device) {
            return Result::Unreadable;
        }
        WaitReason reason = WaitReason::None;
        std::uint8_t tag = 0;
        const std::uint64_t target = Target(*device >> GranuleBits, consumed, &reason, &tag);
        // The last inline QMD sent there, if the back has not written it yet and it is the last write there.
        bool saw_inline = false;
        for (std::size_t i = 1; i <= (std::min)(inline_count, inline_writes.size()); ++i) {
            const InlineWrite& written = inline_writes[(inline_count - i) % inline_writes.size()];
            if (written.position <= consumed) {
                break; // the back wrote it, and the older ones
            }
            if (written.device == *device) {
                if (written.position == target) {
                    descriptor = written.qmd;
                    return std::nullopt;
                }
                saw_inline = true;
                break;
            }
        }
        if (target > consumed) {
            last_wait_reason = (saw_inline && reason == WaitReason::CellWrite) ? WaitReason::InlineMismatch : reason;
            last_wait_tag = tag;
            return Result::Waited;
        }
        // As for the acquires: a page the GPU wrote may be newer in the buffer cache than in memory.
        if (!env.Readable(*device)) {
            return Result::Unreadable;
        }
        env.Read(qmd_address, descriptor);
        return std::nullopt;
    }
    /// Whether a release the attempt ran writes into the QMD at `qmd_address` (compared on device addresses: the same
    /// memory may be mapped at several GPU addresses).
    template <class Env>
    [[nodiscard]] bool ReleasedInto(const Env& env, Address qmd_address) const {
        if (releases.empty()) {
            return false;
        }
        const auto qmd = env.Device(qmd_address);
        if (!qmd) {
            return false;
        }
        for (const Release& done : releases) {
            const auto device = env.Device(done.gpu);
            if (device && *device < *qmd + sizeof(Descriptor) && *qmd < *device + sizeof(std::uint32_t)) {
                return true;
            }
        }
        return false;
    }

    Tegra::NativeQmdScheduler table;
    bool current{};
    std::uint64_t table_generation{};
    std::uint64_t known_end{};
    std::uint64_t last_unplaced{};
    std::uint8_t last_unplaced_tag{};
    std::uint64_t seen_external_range_seq{};
    std::array<Cell, std::size_t{1} << SlotBits> cells{};
    std::array<InlineWrite, 512> inline_writes{};
    std::size_t inline_count{};
    std::array<LargeWrite, 16> large_writes{};
    std::size_t large_write_count{};
    mutable WaitReason last_wait_reason{WaitReason::None};
    mutable std::uint8_t last_wait_tag{};
    std::optional<std::pair<std::uint64_t, std::uint64_t>> upload_range;
    std::vector<Release> releases;
    std::vector<Address> reads;
};

} // namespace VideoCommon
