// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

// docs/speed-round.md V7.2 item 3: which records of the disk pipeline cache file a load rewrites the file without.
// Pure (integers and vectors; no file, no log), so that the tests run THE plan the emulator uses
// (src/tests/video_core/pipeline_cache_compaction.cpp, built by tools/frame-stats-harness; the file round trip is in
// src/tests/video_core/native_shader.cpp, [pipeline-cache-file], through tools/native-shader-harness/ir_suite.sh).
//
// A load (PipelineCache::LoadDiskResources) reads every record of the file (VideoCommon::LoadPipelines gives the byte
// range of each, in file order) and ends each one with an outcome. Since a record holds the code after the native
// lowering and the reads' answers, and the load translates it again with this build's code (RECORD_REVISION,
// shader_recompiler/translation_revision.h), a record can fail to build in a later build; it is then built in game and
// written again at the end of the file, and the failing one would be read, and fail, at every load. The plan drops:
//   - the records that failed to build;
//   - the stale ones (FileEnvironment::IsStale: written by another lowering);
//   - of the records that share a pipeline key (a group), every one but the last that neither failed nor is stale: the
//     newest write of the key wins, which is the one a failed old record was replaced by.
// It keeps the records skipped because the key needs a device feature this device lacks (they build on another
// configuration). It rewrites nothing when the load was stopped or did not read the whole file, when a record has no
// outcome yet, or when the ranges do not cover the file from the header to its end: the reason is said, never silent.
namespace VideoCommon::PipelineCacheCompaction {

/// How the load ended a record. Written by the reading thread (Stale, Device, Duplicate) or by the worker that built
/// it (Built, Failed); Pending until then.
enum class Outcome : std::uint8_t {
    Pending,   ///< Queued to a worker that has not said (only possible when the load was stopped)
    Built,     ///< A pipeline was built from it
    Failed,    ///< Queued and ended without a pipeline (refused, an uncached read of the new translation, an error)
    Stale,     ///< Not queued: written by another lowering (FileEnvironment::IsStale)
    Device,    ///< Not queued: its key needs a dynamic state or feature this device lacks, or the reverse
    Duplicate, ///< Not queued: an earlier record of the same key was queued
};

/// V7.2 item 4: a later record of a graphics key is built in this load, in place of the earlier record that holds the
/// key, only when that one already failed (the newer write of a pipeline an old record could not build). An earlier
/// record still building, built, or skipped keeps the key, and the later one is a Duplicate.
[[nodiscard]] constexpr bool ReplacesEarlier(Outcome earlier) noexcept {
    return earlier == Outcome::Failed;
}

/// Records of no group (a stale record, whose key is not looked at) never collide with another.
inline constexpr std::uint32_t NoGroup = ~std::uint32_t{0};

struct Record {
    std::uint64_t begin{}; ///< First byte of the record in the file
    std::uint64_t end{};   ///< One past its last byte
    std::uint32_t group{NoGroup};
    Outcome outcome{Outcome::Pending};
};

struct Range {
    std::uint64_t begin{};
    std::uint64_t end{};
    friend bool operator==(const Range&, const Range&) = default;
};

struct Plan {
    bool rewrite{};               ///< The file is to be rewritten with `keep` only
    std::string_view reason{};    ///< Why it is not rewritten although it could have been asked to; empty otherwise
    std::vector<Range> keep;      ///< The header and the kept records, adjacent ones merged, in file order
    std::uint64_t removed{};      ///< Records the rewrite drops (failed + stale + duplicates)
    std::uint64_t removed_failed{};
    std::uint64_t removed_stale{};
    std::uint64_t removed_duplicates{};
    std::uint64_t bytes_before{}; ///< The file's size as read
    std::uint64_t bytes_after{};  ///< Its size after the rewrite (bytes_before when there is none)
};

inline constexpr std::string_view ReasonStopped = "the load was stopped";
inline constexpr std::string_view ReasonNotRead = "the load did not read the whole file";
inline constexpr std::string_view ReasonPending = "a record has no outcome";
inline constexpr std::string_view ReasonRanges = "the record ranges do not cover the file";

/// The plan for a file of `file_size` bytes whose header is `header_size` bytes and whose records, in file order, are
/// `records`. `stopped`: the load was asked to stop; `read_to_end`: LoadPipelines read every record to the end of file.
[[nodiscard]] inline Plan MakePlan(std::span<const Record> records, std::uint64_t header_size,
                                   std::uint64_t file_size, bool stopped, bool read_to_end) {
    Plan plan;
    plan.bytes_before = file_size;
    plan.bytes_after = file_size;
    if (stopped) {
        plan.reason = ReasonStopped;
        return plan;
    }
    if (!read_to_end) {
        plan.reason = ReasonNotRead;
        return plan;
    }
    std::uint64_t at = header_size;
    for (const Record& record : records) {
        if (record.begin != at || record.end <= record.begin) {
            plan.reason = ReasonRanges;
            return plan;
        }
        at = record.end;
    }
    if (at != file_size || header_size > file_size) {
        plan.reason = ReasonRanges;
        return plan;
    }
    if (std::ranges::any_of(records, [](const Record& r) { return r.outcome == Outcome::Pending; })) {
        plan.reason = ReasonPending;
        return plan;
    }
    // The last record of each group that neither failed nor is stale.
    std::unordered_map<std::uint32_t, std::size_t> last;
    for (std::size_t index = 0; index < records.size(); ++index) {
        const Record& record = records[index];
        if (record.outcome != Outcome::Failed && record.outcome != Outcome::Stale && record.group != NoGroup) {
            last[record.group] = index;
        }
    }
    std::vector<Range> keep;
    if (header_size != 0) {
        keep.push_back({0, header_size});
    }
    std::uint64_t kept_bytes = header_size;
    for (std::size_t index = 0; index < records.size(); ++index) {
        const Record& record = records[index];
        if (record.outcome == Outcome::Failed) {
            ++plan.removed_failed;
            continue;
        }
        if (record.outcome == Outcome::Stale) {
            ++plan.removed_stale;
            continue;
        }
        // A group's survivor is in `last` (a group of only failed or stale records has none, and NoGroup none).
        if (const auto found = last.find(record.group); found != last.end() && found->second != index) {
            ++plan.removed_duplicates;
            continue;
        }
        kept_bytes += record.end - record.begin;
        if (!keep.empty() && keep.back().end == record.begin) {
            keep.back().end = record.end;
        } else {
            keep.push_back({record.begin, record.end});
        }
    }
    plan.removed = plan.removed_failed + plan.removed_stale + plan.removed_duplicates;
    if (plan.removed == 0) {
        return plan;
    }
    plan.rewrite = true;
    plan.keep = std::move(keep);
    plan.bytes_after = kept_bytes;
    return plan;
}

} // namespace VideoCommon::PipelineCacheCompaction
