// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.152 SB2 with 10.154 and SB2-B1 (10.163 section 3): video_core/buffer_cache/download_lots.h,
// the download lots by packet position. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <cstdint>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "video_core/buffer_cache/download_lots.h"

namespace {
namespace DL = VideoCommon::DownloadLots;
using Ranges = std::vector<std::pair<u64, u64>>; // [lower, upper)

Ranges All(const Common::RangeSet<DAddr>& set) {
    Ranges out;
    set.ForEach([&](DAddr lower, DAddr upper) { out.emplace_back(lower, upper); });
    return out;
}

/// The cache's two lots and the ring, as the buffer cache holds them.
struct Lots {
    Common::RangeSet<DAddr> download;
    Common::RangeSet<DAddr> early;
    DL::Ring<> ring;

    Common::RangeSet<DAddr>& CacheOf(DL::Kind kind) {
        return kind == DL::Kind::Download ? download : early;
    }
    /// The back preparing `number`, with `played` seen.
    DL::AddOutcome Add(std::uint64_t number, std::uint64_t played, u64 addr, u64 size, DL::Kind kind = DL::Kind::Download) {
        return ring.Add(kind, number, played, addr, size, [this](DL::Kind k) -> Common::RangeSet<DAddr>& { return CacheOf(k); });
    }
    std::uint32_t Commit(std::uint64_t position) {
        return ring.FoldUpTo(position, [this](DL::Kind k) -> Common::RangeSet<DAddr>& { return CacheOf(k); });
    }
    void Subtract(const DL::Seat& seat, u64 addr, u64 size, DL::Kind kind = DL::Kind::Download) {
        CacheOf(kind).Subtract(addr, size);
        ring.Subtract(kind, addr, size, DL::SubtractReach(seat));
    }
};

DL::Seat Back(std::uint64_t played) {
    return DL::Seat{.preparing = 0, .played = played, .position = played, .in_order = false};
}
DL::Seat Render(std::uint64_t position) {
    return DL::Seat{.preparing = 0, .played = position, .position = position, .in_order = true};
}
} // namespace

TEST_CASE("policy download_lots, ring: an addition while preparing waits in its packet's lot", "[policy-pure]") {
    CHECK_FALSE(DL::GoesPending(DL::Mode::Direct, DL::Seat{.preparing = 7}));
    CHECK_FALSE(DL::GoesPending(DL::Mode::Positional, DL::Seat{.preparing = 0}));
    CHECK(DL::GoesPending(DL::Mode::Positional, DL::Seat{.preparing = 7}));
    Lots lots;
    const DL::AddOutcome outcome = lots.Add(7, 5, 0x1000, 0x100);
    CHECK(outcome.added);
    CHECK(outcome.folded == 0);
    CHECK(lots.download.Empty());
    CHECK(lots.ring.HasPending(DL::Kind::Download));
    CHECK_FALSE(lots.ring.HasPending(DL::Kind::Early));
    // A commit at 6 does not take it; at 7 it does.
    CHECK(lots.Commit(6) == 0);
    CHECK(lots.download.Empty());
    CHECK(lots.Commit(7) == 1);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1100}});
    CHECK(lots.ring.Empty());
}

TEST_CASE("policy download_lots, ring: a subtraction by the back takes from every pending lot", "[policy-pure]") {
    Lots lots;
    REQUIRE(lots.Add(7, 5, 0x1000, 0x100).added);
    REQUIRE(lots.Add(8, 5, 0x1000, 0x100, DL::Kind::Early).added);
    lots.Subtract(Back(5), 0x1000, 0x100);
    lots.Subtract(Back(5), 0x1000, 0x100, DL::Kind::Early);
    lots.Commit(DL::kEverything);
    CHECK(lots.download.Empty());
    CHECK(lots.early.Empty());
    CHECK(DL::SubtractReach(Back(5)) == DL::kEverything);
}

TEST_CASE("policy download_lots, ring: a subtraction by the render thread before the packet leaves its lot", "[policy-pure]") {
    Lots lots;
    REQUIRE(lots.Add(7, 5, 0x1000, 0x100).added);
    lots.Subtract(Render(6), 0x1000, 0x100); // r = 6 < q = 7: the GPU runs q's write after it
    CHECK(DL::SubtractReach(Render(6)) == 6);
    lots.Commit(7);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1100}});
}

TEST_CASE("policy download_lots, ring: a subtraction by the render thread past a played lot takes from it",
          "[policy-pure]") {
    // SB2-B1 keeps a played packet's lot until the next addition or commit folds it: it is the cache's already.
    Lots lots;
    REQUIRE(lots.Add(7, 5, 0x1000, 0x100).added);
    REQUIRE(lots.Add(9, 5, 0x1000, 0x100).added);
    lots.Subtract(Render(8), 0x1000, 0x100);
    CHECK(lots.Commit(8) == 0); // 7 held nothing any more
    CHECK(lots.download.Empty());
    lots.Commit(9);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1100}});
}

TEST_CASE("policy download_lots, ring: a commit takes the lots in order, only up to its position", "[policy-pure]") {
    Lots lots;
    REQUIRE(lots.Add(3, 0, 0x1000, 0x10).added);
    REQUIRE(lots.Add(4, 0, 0x2000, 0x10).added);
    REQUIRE(lots.Add(5, 0, 0x3000, 0x10, DL::Kind::Early).added);
    CHECK(lots.Commit(4) == 2);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1010}, {0x2000, 0x2010}});
    CHECK(lots.early.Empty());
    CHECK(lots.ring.HeldUpTo(4) == 0);
    CHECK(lots.ring.HeldUpTo(5) == 1);
    CHECK(lots.Commit(5) == 1);
    CHECK(All(lots.early) == Ranges{{0x3000, 0x3010}});
}

TEST_CASE("policy download_lots, ring: commit before Done sees p - 1, after Done p, a lent body what is played",
          "[policy-pure]") {
    CHECK(DL::PlayingPosition(10, false, 9) == 9);
    CHECK(DL::PlayingPosition(10, true, 9) == 10);
    CHECK(DL::PlayingPosition(0, false, 9) == 9);
    CHECK(DL::PlayingPosition(0, true, 9) == 9);
    Lots lots;
    REQUIRE(lots.Add(10, 9, 0x1000, 0x10).added);
    lots.Commit(DL::PlayingPosition(10, false, 9));
    CHECK(lots.download.Empty());
    lots.Commit(DL::PlayingPosition(10, true, 9));
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1010}});
}

TEST_CASE("policy download_lots, ring (SB2-B1): more than 64 packets played between two commits, without overlap",
          "[policy-pure]") {
    Lots lots;
    // The render thread one packet behind the back; 150 packets, each with its own range; no commit in between.
    for (std::uint64_t q = 1; q <= 150; ++q) {
        const DL::AddOutcome outcome = lots.Add(q, q - 1, q * 0x1000, 0x40);
        REQUIRE(outcome.added);
    }
    lots.Commit(150);
    Ranges expected;
    for (std::uint64_t q = 1; q <= 150; ++q) {
        expected.emplace_back(q * 0x1000, q * 0x1000 + 0x40);
    }
    CHECK(All(lots.download) == expected);
    CHECK(lots.ring.Empty());
}

TEST_CASE("policy download_lots, ring (SB2-B1): more than 64 packets played between two commits, with overlap",
          "[policy-pure]") {
    Lots lots;
    // The render thread 63 packets behind (a full ring): every slot is reused, the same range in every packet, and a CPU
    // write (the back's subtraction) in the middle.
    for (std::uint64_t q = 1; q <= 200; ++q) {
        const std::uint64_t played = q > 64 ? q - 64 : 0;
        REQUIRE(lots.Add(q, played, 0x1000, 0x100).added);
        REQUIRE(lots.Add(q, played, 0x5000 + (q % 3) * 0x10, 0x10, DL::Kind::Early).added);
        if (q == 120) {
            lots.Subtract(Back(played), 0x1000, 0x100);
            lots.Subtract(Back(played), 0x5000, 0x30, DL::Kind::Early);
        }
    }
    CHECK(lots.ring.HeldUpTo(200 - 64) == 0); // folded by the additions
    lots.Commit(200);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1100}}); // packets 121 to 200 wrote it again
    CHECK(All(lots.early) == Ranges{{0x5000, 0x5030}});
    CHECK(lots.ring.Empty());
}

TEST_CASE("policy download_lots, ring: a slot held by a packet not played refuses the addition", "[policy-pure]") {
    Lots lots;
    REQUIRE(lots.Add(1, 0, 0x1000, 0x10).added);
    const DL::AddOutcome outcome = lots.Add(1 + DL::kSlots, 0, 0x2000, 0x10); // slot 0, packet 1 not played
    CHECK_FALSE(outcome.added);
    lots.Commit(DL::kEverything);
    CHECK(All(lots.download) == Ranges{{0x1000, 0x1010}});
}

TEST_CASE("policy download_lots, ring: the pending writes after a position, either kind", "[policy-pure]") {
    Lots lots;
    REQUIRE(lots.Add(4, 0, 0x1000, 0x100).added);
    REQUIRE(lots.Add(6, 0, 0x1080, 0x100, DL::Kind::Early).added);
    Ranges found;
    lots.ring.ForEachPendingAfter(4, 0x1000, 0x200, [&](DAddr lower, DAddr upper) { found.emplace_back(lower, upper); });
    CHECK(found == Ranges{{0x1080, 0x1180}});
    found.clear();
    lots.ring.ForEachPendingAfter(3, 0x1000, 0x100, [&](DAddr lower, DAddr upper) { found.emplace_back(lower, upper); });
    CHECK(found == Ranges{{0x1000, 0x1100}, {0x1080, 0x1100}});
    CHECK(lots.ring.HasPending(DL::Kind::Early));
}

TEST_CASE("policy download_lots, ring FN2-D1: a fence at a position sees only the lots of packets up to it, by kind",
          "[policy-pure][fn2]") {
    Lots lots;
    CHECK_FALSE(lots.ring.HasPendingUpTo(DL::Kind::Download, DL::kEverything));
    REQUIRE(lots.Add(5, 0, 0x1000, 0x100).added);
    REQUIRE(lots.Add(3, 0, 0x3000, 0x100, DL::Kind::Early).added);
    // The render thread playing packet 4: the download lot of packet 5 is a later fence's; the early lot of 3 is not a download.
    CHECK_FALSE(lots.ring.HasPendingUpTo(DL::Kind::Download, 4));
    CHECK(lots.ring.HasPendingUpTo(DL::Kind::Early, 4));
    CHECK(lots.ring.HasPendingUpTo(DL::Kind::Download, 5));
    CHECK(lots.ring.HasPendingUpTo(DL::Kind::Download, 6));
    // An emptied lot answers nothing, though its slot is still occupied.
    lots.Subtract(Render(5), 0x1000, 0x100);
    CHECK_FALSE(lots.ring.HasPendingUpTo(DL::Kind::Download, DL::kEverything));
    CHECK_FALSE(lots.ring.Empty());
}
