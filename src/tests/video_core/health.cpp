// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// R5 (docs/architecture-plan.md 12.6.6): the health signs and the [Health] block of a session (video_core/health.h), the
// NVN fallback note of StorageBufferSize (buffer_cache/storage_buffer_size.h) and the reason of a refused texture entry
// (texture_cache/view_null_reason.h), all pure. Cloud run, with the IR objects of the shader harness (health.h reads
// the degradation list and Shader::Info):
//   NATIVE_IR_TEST=health.cpp sh tools/native-shader-harness/ir_suite.sh '[health]'

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/health.h"
#include "video_core/texture_cache/view_null_reason.h"

namespace {

using Shader::Degradation;
using VideoCommon::HealthSign;

std::vector<std::string> Block() {
    return VideoCommon::FormatHealth(VideoCommon::TakeHealthSnapshot());
}

u64 Sign(HealthSign sign) {
    return VideoCommon::TakeHealthSnapshot().signs[static_cast<size_t>(sign)];
}

} // Anonymous namespace

TEST_CASE("A healthy session prints a zero summary and none per line", "[health]") {
    VideoCommon::BeginHealthSession();
    const std::vector<std::string> expected{
        "[Health] session summary: signs that weigh and are not zero: 0 (storage 0, textures 0, rejections 0, "
        "translation image 0)",
        "[Health] translation: none",
        "[Health] storage: none",
        "[Health] textures: none",
        "[Health] rejections: none",
    };
    REQUIRE(Block() == expected);
}

TEST_CASE("One sign per group, and a sign that does not weigh is printed but not summed", "[health]") {
    VideoCommon::BeginHealthSession();
    REQUIRE(VideoCommon::NoteHealth(HealthSign::NativeNullUnmapped) == 1);
    REQUIRE(VideoCommon::NoteHealth(HealthSign::NativeNullUnmapped, 4) == 5);
    VideoCommon::NoteHealth(HealthSign::UniformUnmapped);
    VideoCommon::NoteHealth(HealthSign::ViewIndexPastPool, 7);
    VideoCommon::NoteHealth(HealthSign::ViewNullAddressZero, 3);
    VideoCommon::NoteHealth(HealthSign::DispatchGridLimit, 2);
    const std::vector<std::string> expected{
        "[Health] session summary: signs that weigh and are not zero: 4 (storage 2, textures 1, rejections 1, "
        "translation image 0)",
        "[Health] translation: none",
        "[Health] storage: native_null_unmapped=5 uniform_unmapped=1",
        "[Health] textures: view_index_past_pool=7 view_null_address_zero=3",
        "[Health] rejections: dispatch_grid_limit=2",
    };
    REQUIRE(Block() == expected);
}

TEST_CASE("The translation line has an entry of each severity, and only image entries weigh", "[health]") {
    VideoCommon::BeginHealthSession();
    Shader::Info image;
    image.untracked_global_accesses = 3;
    image.degradations.Record(Degradation::Fp64LoweredToFp32, 2);
    Shader::Info precision;
    precision.degradations.Record(Degradation::Fp64LoweredToFp32);
    Shader::Info informational;
    informational.degradations.Record(Degradation::LoopSafetyGuard, 5);
    VideoCommon::NoteProgramHealth(image, 0x10, false);
    VideoCommon::NoteProgramHealth(precision, 0x20, false);
    VideoCommon::NoteProgramHealth(informational, 0x30, true);
    const std::vector<std::string> expected{
        "[Health] session summary: signs that weigh and are not zero: 1 (storage 0, textures 0, rejections 0, "
        "translation image 1)",
        "[Health] translation: programs said 3; image: untracked_global_access=1/3; precision: fp64_lowered_to_fp32=2/3; "
        "informational: loop_safety_guard=1/5",
        "[Health] storage: none",
        "[Health] textures: none",
        "[Health] rejections: none",
    };
    REQUIRE(Block() == expected);

    // Only informational: the image and precision parts say none.
    VideoCommon::BeginHealthSession();
    VideoCommon::NoteProgramHealth(informational, 0x30, true);
    REQUIRE(Block()[1] == "[Health] translation: programs said 1; image: none; precision: none; informational: "
                          "loop_safety_guard=1/5");
}

TEST_CASE("A program counts once per session, with the entries said for it", "[health]") {
    VideoCommon::BeginHealthSession();
    Shader::Info info;
    info.undefined_u32_values = 4;
    info.degradations.Record(Degradation::TextureOffsetDropped, 2);
    VideoCommon::NoteProgramHealth(info, 0xabc, false);
    VideoCommon::NoteProgramHealth(info, 0xabc, false); // the same program in another pipeline
    VideoCommon::NoteProgramHealth(info, 0xdef, true);  // another program, native: its undefined values are said
    const auto snapshot = VideoCommon::TakeHealthSnapshot();
    const auto at = [](Degradation id) { return static_cast<size_t>(id); };
    REQUIRE(snapshot.programs_said == 2);
    REQUIRE(snapshot.programs[at(Degradation::TextureOffsetDropped)] == 2);
    REQUIRE(snapshot.occurrences[at(Degradation::TextureOffsetDropped)] == 4);
    REQUIRE(snapshot.programs[at(Degradation::UndefinedU32)] == 1);
    REQUIRE(snapshot.occurrences[at(Degradation::UndefinedU32)] == 4);

    // A program with nothing said is not entered in the ledger: when it is seen again with entries, it counts.
    Shader::Info clean;
    VideoCommon::NoteProgramHealth(clean, 0x123, false);
    REQUIRE(VideoCommon::TakeHealthSnapshot().programs_said == 2);
    clean.degradations.Record(Degradation::DemoteAsKill);
    VideoCommon::NoteProgramHealth(clean, 0x123, false);
    REQUIRE(VideoCommon::TakeHealthSnapshot().programs_said == 3);
}

TEST_CASE("A degradation that only a later pipeline of the same program has reaches the block", "[health]") {
    // R5-B1 (docs/architecture-plan.md 12.6.13): the reviewer's probe. The same program has another Info in another
    // pipeline (environment, constant buffer variants); the first one seen used to stand for all of them, and the image
    // entry of the second was lost.
    VideoCommon::BeginHealthSession();
    Shader::Info first;
    first.undefined_u32_values = 1;
    Shader::Info second;
    second.untracked_global_accesses = 1;
    VideoCommon::NoteProgramHealth(first, 0x1234, true);
    VideoCommon::NoteProgramHealth(second, 0x1234, true);
    const auto snapshot = VideoCommon::TakeHealthSnapshot();
    const auto at = [](Degradation id) { return static_cast<size_t>(id); };
    REQUIRE(snapshot.programs_said == 1);
    REQUIRE(snapshot.programs[at(Degradation::UntrackedGlobalAccess)] == 1);
    REQUIRE(snapshot.occurrences[at(Degradation::UntrackedGlobalAccess)] == 1);
    REQUIRE(snapshot.programs[at(Degradation::UndefinedU32)] == 1);
    REQUIRE(snapshot.occurrences[at(Degradation::UndefinedU32)] == 1);
    const std::vector<std::string> block = VideoCommon::FormatHealth(snapshot);
    REQUIRE(block[0] == "[Health] session summary: signs that weigh and are not zero: 1 (storage 0, textures 0, "
                        "rejections 0, translation image 1)");
    REQUIRE(block[1] == "[Health] translation: programs said 1; image: untracked_global_access=1/1; precision: none; "
                        "informational: undefined_u32=1/1");
}

TEST_CASE("The ledger keeps the largest count of each entry, whatever the order of the pipelines", "[health]") {
    const auto at = [](Degradation id) { return static_cast<size_t>(id); };
    const auto run = [](const std::vector<std::pair<Shader::Info, u64>>& notes) {
        VideoCommon::BeginHealthSession();
        for (const auto& [info, hash] : notes) {
            VideoCommon::NoteProgramHealth(info, hash, true);
        }
        return VideoCommon::TakeHealthSnapshot();
    };
    const auto same = [](const VideoCommon::HealthSnapshot& a, const VideoCommon::HealthSnapshot& b) {
        return a.signs == b.signs && a.programs == b.programs && a.occurrences == b.occurrences &&
               a.programs_said == b.programs_said;
    };
    Shader::Info three;
    three.untracked_global_accesses = 3;
    three.degradations.Record(Degradation::Fp64LoweredToFp32, 2);
    Shader::Info five;
    five.untracked_global_accesses = 5;
    five.degradations.Record(Degradation::LoopSafetyGuard, 1);

    // 3 then 5 and 5 then 3 give 5; each entry takes its own largest count; both orders give the same snapshot.
    const auto rising = run({{three, 0x1}, {five, 0x1}});
    const auto falling = run({{five, 0x1}, {three, 0x1}});
    REQUIRE(same(rising, falling));
    REQUIRE(rising.programs_said == 1);
    REQUIRE(rising.programs[at(Degradation::UntrackedGlobalAccess)] == 1);
    REQUIRE(rising.occurrences[at(Degradation::UntrackedGlobalAccess)] == 5);
    REQUIRE(rising.programs[at(Degradation::Fp64LoweredToFp32)] == 1);
    REQUIRE(rising.occurrences[at(Degradation::Fp64LoweredToFp32)] == 2);
    REQUIRE(rising.programs[at(Degradation::LoopSafetyGuard)] == 1);
    REQUIRE(rising.occurrences[at(Degradation::LoopSafetyGuard)] == 1);

    // An identical repetition changes nothing.
    REQUIRE(same(run({{three, 0x1}, {five, 0x1}, {five, 0x1}, {three, 0x1}}), rising));

    // Two hashes add up.
    const auto two = run({{three, 0x1}, {five, 0x2}});
    REQUIRE(two.programs_said == 2);
    REQUIRE(two.programs[at(Degradation::UntrackedGlobalAccess)] == 2);
    REQUIRE(two.occurrences[at(Degradation::UntrackedGlobalAccess)] == 8);
    REQUIRE(two.programs[at(Degradation::Fp64LoweredToFp32)] == 1);
    REQUIRE(two.programs[at(Degradation::LoopSafetyGuard)] == 1);
}

TEST_CASE("A new session starts every total and the ledger again", "[health]") {
    VideoCommon::BeginHealthSession();
    VideoCommon::NoteHealth(HealthSign::DrawConfigure, 9);
    Shader::Info info;
    info.degradations.Record(Degradation::DemoteAsKill);
    VideoCommon::NoteProgramHealth(info, 0x77, false);
    VideoCommon::BeginHealthSession();
    const auto snapshot = VideoCommon::TakeHealthSnapshot();
    REQUIRE(snapshot.signs[static_cast<size_t>(HealthSign::DrawConfigure)] == 0);
    REQUIRE(snapshot.programs_said == 0);
    REQUIRE(snapshot.programs[static_cast<size_t>(Degradation::DemoteAsKill)] == 0);
    // The ledger was cleared: the same program counts in the new session.
    VideoCommon::NoteProgramHealth(info, 0x77, false);
    REQUIRE(VideoCommon::TakeHealthSnapshot().programs_said == 1);
    REQUIRE(VideoCommon::NoteHealth(HealthSign::DrawConfigure) == 1);
}

TEST_CASE("The block is reported once per session begun", "[health]") {
    VideoCommon::BeginHealthSession();
    REQUIRE(VideoCommon::CloseHealthSession());
    // A second shutdown, or one after a load that failed before the session began: nothing to report.
    REQUIRE_FALSE(VideoCommon::CloseHealthSession());
    VideoCommon::BeginHealthSession();
    REQUIRE(VideoCommon::CloseHealthSession());
}

TEST_CASE("StorageBufferSize gives the same size with and without the fallback note, which acts only there",
          "[health]") {
    VideoCommon::BeginHealthSession();
    constexpr u64 ceiling = VideoCommon::NVN_STORAGE_FALLBACK_CEILING;
    const std::vector<u64> sizes{0, 1, 0x100, ceiling - 1, ceiling, ceiling + 1, u64{1} << 32, (u64{1} << 32) + 8,
                                 u64{1} << 40};
    u64 fallbacks = 0;
    u64 above_ceiling = 0;
    for (const u64 mapped : sizes) {
        for (const u64 word : sizes) {
            for (const bool native : {false, true}) {
                u64 calls = 0;
                u64 seen = ~u64{0};
                const u64 noted = VideoCommon::StorageBufferSize(mapped, word, native, [&](u64 value) {
                    ++calls;
                    seen = value;
                });
                REQUIRE(noted == VideoCommon::StorageBufferSize(mapped, word, native));
                const bool fallback = !native && !(word != 0 && word <= mapped && (word >> 32) == 0);
                REQUIRE(calls == (fallback ? 1U : 0U));
                if (fallback) {
                    REQUIRE(seen == mapped);
                    REQUIRE(noted == (mapped < ceiling ? mapped : ceiling));
                    VideoCommon::NoteNvnStorageFallback(seen);
                    ++fallbacks;
                    above_ceiling += mapped > ceiling ? 1 : 0;
                }
            }
        }
    }
    REQUIRE(fallbacks != 0);
    REQUIRE(above_ceiling != 0);
    REQUIRE(Sign(HealthSign::NvnNoSizeWord) == fallbacks);
    REQUIRE(Sign(HealthSign::NvnClippedAtCeiling) == above_ceiling);
}

TEST_CASE("Each null reason of a native storage binding has its own sign", "[health]") {
    using VideoCommon::NativeStorageNull;
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::Unmapped) == HealthSign::NativeNullUnmapped);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::NoContiguousRun) == HealthSign::NativeNullNoContiguousRun);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::EmptyRange) == HealthSign::NativeNullEmptyRange);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::TableHolderNull) == HealthSign::NativeNullTableHolderNull);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::TableEntryUnmapped) ==
            HealthSign::NativeNullTableEntryUnmapped);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::TableEntryNull) == HealthSign::NativeNullTableEntryNull);
    REQUIRE(VideoCommon::HealthSignOf(NativeStorageNull::SlotUnmapped) == HealthSign::NativeNullSlotUnmapped);
    REQUIRE(VideoCommon::EntryOf(HealthSign::NativeNullSlotUnmapped).name == "native_null_slot_unmapped");
    REQUIRE(VideoCommon::EntryOf(HealthSign::NativeNullSlotUnmapped).weighs);
}

TEST_CASE("The reason of a refused texture entry follows IsValidEntry's order", "[health]") {
    using VideoCommon::InvalidTextureEntryReason;
    REQUIRE(InvalidTextureEntryReason(0) == HealthSign::ViewNullAddressZero);
    REQUIRE(InvalidTextureEntryReason(1) == HealthSign::ViewNullUnmapped);
    REQUIRE(InvalidTextureEntryReason((u64{1} << 40) - 1) == HealthSign::ViewNullUnmapped);
    REQUIRE(InvalidTextureEntryReason(u64{1} << 40) == HealthSign::ViewNullAddressOutOfRange);
    REQUIRE(InvalidTextureEntryReason(~u64{0}) == HealthSign::ViewNullAddressOutOfRange);
    REQUIRE_FALSE(VideoCommon::EntryOf(HealthSign::ViewNullAddressZero).weighs);
    REQUIRE(VideoCommon::EntryOf(HealthSign::ViewNullUnmapped).weighs);
    REQUIRE(VideoCommon::EntryOf(HealthSign::ViewNullAddressOutOfRange).weighs);
}
