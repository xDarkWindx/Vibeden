# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the pure headers of the GPU-written command lists, stage 1 (docs/gpu-produced-data-plan.md 15.13
and 15.15), on the shared executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant;
anything else is exit 2. One group per header; each group builds its own control first.

Usage: python3 mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("GPU_WRITTEN_LISTS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "gpu-written-lists-mutants"))

GROUPS = [
    {
        "name": "pages",
        "header": "video_core/gpu_written_pages.h",
        "test": "src/tests/video_core/gpu_written_pages.cpp",
        "tag": "[gpu-written-pages]",
        "mutations": {
            "mark-skips-last-page": ("for (std::uint64_t page = first; page <= last;) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = (bits",
                                     "for (std::uint64_t page = first; page < last;) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = (bits"),
            "mark-word-mask-one-short": ("(std::uint64_t{1} << bits) - 1) << first_bit;",
                                         "(std::uint64_t{1} << bits) - 2) << first_bit;"),
            "mark-whole-word-empty": ("(bits == 64 ? ~std::uint64_t{0} :", "(bits == 64 ? std::uint64_t{0} :"),
            "mark-trusts-load": ("if ((word.load(std::memory_order_relaxed) & mask) != mask) {",
                                 "if ((word.load(std::memory_order_relaxed) & mask) == 0) {"),
            "mark-wrap-not-clamped": ("const std::uint64_t last = end < address ? Pages - 1 :",
                                      "const std::uint64_t last = end < address ? first :"),
            "any-past-space-false": ("        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last; ++page) {",
                                     "        if (last >= Pages) {\n            return false;\n        }\n        for (std::uint64_t page = first; page <= last; ++page) {"),
            "any-wrap-false": ("        if (end < address) {\n            return true;\n        }\n        const std::uint64_t last = end >> PageBits;\n        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last; ++page) {",
                               "        if (end < address) {\n            return false;\n        }\n        const std::uint64_t last = end >> PageBits;\n        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last; ++page) {"),
            "any-skips-last-page": ("for (std::uint64_t page = first; page <= last; ++page) {",
                                    "for (std::uint64_t page = first; page < last; ++page) {"),
            "mark-words-not-counted": ("            ++read;\n", ""),
            # All and Unmark (docs/draw-path-plan.md 11, the held-write mirror).
            "all-checks-first-page-only": ("        while (page <= last) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = RunMask(first_bit, bits);\n            if ((words",
                                           "        while (page <= first) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = RunMask(first_bit, bits);\n            if ((words"),
            "all-accepts-any-bit": ("& mask) != mask) {\n                return false;", "& mask) == 0) {\n                return false;"),
            "all-past-space-true": ("        if (last >= Pages) {\n            return false;", "        if (last >= Pages) {\n            return true;"),
            "all-wrap-true": ("        if (end < address) {\n            return false;", "        if (end < address) {\n            return true;"),
            "unmark-clears-nothing": ("                word.fetch_and(~mask, std::memory_order_relaxed);\n            }\n            read += 1;", "            }\n            read += 1;"),
            "unmark-word-clears-whole-word": ("            words[index].fetch_and(~mask, std::memory_order_relaxed);", "            words[index].store(0, std::memory_order_relaxed);"),
            "mark-word-ignores-mask": ("            words[index].fetch_or(mask, std::memory_order_relaxed);", "            words[index].fetch_or(~std::uint64_t{0}, std::memory_order_relaxed);"),
            "clear-keeps-bits": ("            word.store(0, std::memory_order_relaxed);\n", ""),
            # docs/gpu-produced-data-plan.md 15.68 (LW-B1): the guest's read of the list pages.
            "any-synchronized-skips-last-page": ("        for (std::uint64_t page = first; page <= last;) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = RunMask(first_bit, bits);\n            if ((words[static_cast<std::size_t>(page / 64)].fetch_or(0,",
                                                 "        for (std::uint64_t page = first; page < last;) {\n            const std::uint64_t first_bit = page % 64;\n            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);\n            const std::uint64_t mask = RunMask(first_bit, bits);\n            if ((words[static_cast<std::size_t>(page / 64)].fetch_or(0,"),
            "any-synchronized-sets-bits": ("fetch_or(0, std::memory_order_acq_rel)", "fetch_or(mask, std::memory_order_acq_rel)"),
            "any-synchronized-ignores-mask": ("fetch_or(0, std::memory_order_acq_rel) & mask) != 0) {", "fetch_or(0, std::memory_order_acq_rel)) != 0) {"),
            "any-synchronized-wrap-false": ("        if (end < address) {\n            return true;\n        }\n        const std::uint64_t last = end >> PageBits;\n        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last;) {",
                                            "        if (end < address) {\n            return false;\n        }\n        const std::uint64_t last = end >> PageBits;\n        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last;) {"),
            "any-synchronized-past-space-false": ("        if (last >= Pages) {\n            return true;\n        }\n        for (std::uint64_t page = first; page <= last;) {",
                                                  "        if (last >= Pages) {\n            return false;\n        }\n        for (std::uint64_t page = first; page <= last;) {"),
            "mark-ordered-sets-no-bit": ("                word.fetch_or(mask, order);", "                word.fetch_or(mask & 0, order);"),
            "memo-matches-address-only": ("if (slot.address == address && slot.size == size) {",
                                          "if (slot.address == address) {"),
            "memo-never-stores": ("        slot.address = address;\n        slot.size = size;\n", ""),
            "memo-clear-keeps": ("        table.fill(Slot{});\n", ""),
        },
    },
    {
        "name": "list",
        "header": "video_core/gpu_written_list.h",
        "test": "src/tests/video_core/gpu_written_list.cpp",
        "tag": "[gpu-written-list]",
        "mutations": {
            "split-ignores-page-end": ("(std::min)(size - offset, page + PageSize - at)", "(size - offset)"),
            "split-loses-offset-in-page": ("*base + (at - page)", "*base"),
            "base-not-the-submission": ("    if (submitted.empty()) {", "    if (submitted.empty() || true) {"),
            "gpu-range-not-read": ("            read(from, out.data() + chunk.offset + (from - begin), to - from);\n", ""),
            "resume-not-read": ("                read(*chunk.device, out.data() + chunk.offset, chunk.size);\n", ""),
            "no-clip-at-start": ("(std::max)(start, begin)", "start"),
            "no-clip-at-end": ("(std::min)(stop, end)", "stop"),
            "chunk-offset-ignored": ("out.data() + chunk.offset + (from - begin)", "out.data() + (from - begin)"),
            "consumer-ignores-the-renderer": ("    return policy_cut && renderer_has_consumer;", "    return policy_cut;"),
            "gpu-bytes-not-counted": ("            result.gpu_bytes += to - from;\n", ""),
            # docs/gpu-produced-data-plan.md 15.59 (LW-1): the front's snapshot.
            "snapshot-covers-ignores-a-chunk": ("        for (const Chunk& chunk : chunks) {\n            if (!chunk.device || chunk.size == 0) {",
                                                "        for (const Chunk& chunk : chunks.first(chunks.empty() ? 0 : 1)) {\n            if (!chunk.device || chunk.size == 0) {"),
            "snapshot-covers-ignores-page-end": ("it->begin > first || it->end < last", "it->begin > first || it->end <= first"),
            "snapshot-epoch-not-checked": ("        if (epoch != epoch_now) {", "        if (false) {"),
            "snapshot-generation-not-checked": ("        if (generation != generation_now) {", "        if (false) {"),
            "snapshot-rebuild-keeps-old-pages": ("        runs.clear();\n", ""),
            "snapshot-compose-from-stale-ranges": ("        ranges.clear();\n", ""),
            "snapshot-trusts-input-order": ("                ordered = false;\n                break;", "                break;"),
            "snapshot-read-ignores-range-offset": ("bytes.data() + it->offset + (address - it->begin)", "bytes.data() + (address - it->begin)"),
            "snapshot-bytes-not-read": ("            read(range.begin, bytes.data() + range.offset, range.end - range.begin);\n", ""),
            "snapshot-clear-keeps-valid": ("        bytes.clear();\n        valid = false;\n", "        bytes.clear();\n"),
            # 15.66 (LW-B1): the completion of a CPU write noticed before its store.
            "notice-not-in-flight": ("    NoteCpuOverwrite();\n    CpuOverwriteInFlight() = true;\n", "    NoteCpuOverwrite();\n"),
            "notice-no-bump": ("inline void NoteCpuOverwriteNotice() {\n    NoteCpuOverwrite();\n", "inline void NoteCpuOverwriteNotice() {\n"),
            "complete-never-bumps": ("        in_flight = false;\n        NoteCpuOverwrite();\n", "        in_flight = false;\n"),
            "complete-keeps-in-flight": ("        in_flight = false;\n", ""),
            "complete-always-bumps": ("    if (in_flight) [[unlikely]] {", "    if (true) {"),
            "in-flight-shared-by-threads": ("    thread_local bool in_flight = false;", "    static bool in_flight = false;"),
            # docs/gpu-produced-data-plan.md 15.65 (LW-1c): the decider of gpu_list_reads=auto (rent or buy).
            "decider-never-buys-mid-epoch": ("        return static_cast<double>(rented) >= std::floor(b) ? Decision::Buy : Decision::Rent;", "        return Decision::Rent;"),
            "decider-buys-always": ("        if (plan_buy_first && entries == 0) {", "        if (true) {"),
            "decider-buys-at-ceil-b": ("static_cast<double>(rented) >= std::floor(b)", "static_cast<double>(rented) >= std::ceil(b)"),
            "decider-break-even-ignores-compose": ("        const double margin = e_cost - (c_known ? c_cost : 0.0);", "        const double margin = e_cost;"),
            "decider-break-even-inverted": ("(std::max)(1.0, s_cost / margin)", "(std::max)(1.0, margin / s_cost)"),
            "decider-break-even-unclamped": ("(std::max)(1.0, s_cost / margin)", "s_cost / margin"),
            "decider-break-even-never-infinite": ("        if (margin <= 0.0) {\n            return std::numeric_limits<double>::infinity();", "        if (false) {\n            return std::numeric_limits<double>::infinity();"),
            "decider-no-bootstrap": ("        if (!s_known || !e_known) {\n            return BootstrapBreakEven;", "        if (false) {\n            return BootstrapBreakEven;"),
            "decider-bought-epoch-rents-again": ("        if (bought) {\n            return Decision::Buy;", "        if (false) {\n            return Decision::Buy;"),
            "decider-refresh-rent-missing": ("        if (predicted && epochs_planned % RefreshRentEvery == 0) {", "        if (false) {"),
            "decider-refresh-buy-missing": ("        } else if (!predicted && epochs_planned % RefreshBuyEvery == 0) {", "        } else if (false) {"),
            "decider-n-hat-not-updated": ("n_hat = n_known ? n_hat + (sample - n_hat) * EntriesAlpha : sample;", "n_hat = n_known ? n_hat : sample;"),
            "decider-n-hat-alpha-eighth": ("EntriesAlpha = 1.0 / 4.0", "EntriesAlpha = 1.0 / 8.0"),
            "decider-empty-epoch-counted": ("        if (open && entries != 0) {", "        if (open) {"),
            "decider-cost-not-smoothed": ("average = known ? average + (sample - average) * CostAlpha : sample;", "average = sample;"),
            "decider-retake-not-counted": ("            ++counters.retakes;\n", ""),
            "decider-regime-change-not-counted": ("            ++counters.regime_changes;\n", ""),
            "decider-refresh-not-counted": ("            ++counters.refreshes;\n", ""),
        },
    },
    {
        "name": "registry",
        "header": "video_core/buffer_cache/gpu_written_registry.h",
        "test": "src/tests/video_core/gpu_written_registry.cpp",
        "tag": "[gpu-written-registry]",
        "mutations": {
            "list-piece-not-clipped": ("            list_pages.ForEachInRange(address, size, std::forward<Func>(func));", "            func(address, address + size);"),
            "bits-not-marked": ("            written.bit_words = pages->Mark(address, size);\n", ""),
            "provenance-not-added": ("            gpu_written_words.Add(address, size);\n", ""),
            # The pure stand-in of "a download erases gpu_written_words" (the real download is the contract harness's).
            "provenance-erased-at-registration": ("                list_pages.Add(page, GpuWrittenList::PageSize);\n",
                                                  "                list_pages.Add(page, GpuWrittenList::PageSize);\n                gpu_written_words.Subtract(page, GpuWrittenList::PageSize);\n"),
            # 15.25 item 1: a list page gets the reach again (what 15.13 step 3 did).
            "list-page-gets-the-next-page": ("        if (!words_memo.Seen(address, size)) {\n            gpu_written_words.Add(address, size);",
                                             "        if (!words_memo.Seen(address, size)) {\n            gpu_written_words.Add(address, size + 2 * GpuWrittenList::PageSize);"),
            "bits-memo-keyed-wrong": ("if (!bits_memo.Seen(address, size)) {", "if (!bits_memo.Seen(address, 1)) {"),
            "registered-page-counted-again": ("                if (list_pages.Intersects(page, GpuWrittenList::PageSize)) {\n                    continue;",
                                              "                if (false) {\n                    continue;"),
            "unmapped-chunk-registered": ("            if (!chunk.device || chunk.size == 0) {", "            if (chunk.size == 0) {"),
            "cpu-reuse-outside-list-pages": ("        if (list_pages.Empty() || !list_pages.Intersects(address, size)) {\n            return false;",
                                             "        if (gpu_written_words.Intersects(address, size)) {\n            return true;\n        }\n        if (list_pages.Empty() || !list_pages.Intersects(address, size)) {\n            return false;"),
            "cpu-reuse-any-list-byte": ("if (!hit && gpu_written_words.Intersects(start, end - start)) {", "if (!hit) {"),
            "intervals-from-list-pages": ("return gpu_written_words.IntervalCount();", "return list_pages.IntervalCount();"),
            "clear-keeps-provenance": ("        gpu_written_words.Clear();\n", ""),
            "clear-keeps-bits-memo": ("        bits_memo.Clear();\n", ""),
            "reach-marks-the-written-bits": ("reached.words = reach->Mark(address, size);", "reached.words = pages->Mark(address, size);"),
            "reach-memo-spares-new-sizes": ("if (!reach_memo.Seen(address, size)) {", "if (!reach_memo.Seen(address, 1)) {"),
            "clear-keeps-reach": ("        reach->Clear();\n", ""),
            # 15.36 with 15.38: the retirement by a CPU write the cache applies.
            "retire-not-subtracted": ("                gpu_written_words.Subtract(start, stop - start);\n", ""),
            "retire-outside-list-pages": ("                gpu_written_words.Subtract(start, stop - start);",
                                          "                gpu_written_words.Subtract(begin, end - begin);"),
            "retire-any-list-range-searched": ("return !list_pages.Empty() && size != 0 && list_pages.Intersects(address, size);",
                                               "return !list_pages.Empty() && size != 0;"),
            "retire-partial-first-word": ("const std::uint64_t begin = (address + Word - 1) & ~(Word - 1);",
                                          "const std::uint64_t begin = address & ~(Word - 1);"),
            "retire-partial-last-word": ("const std::uint64_t end = end_byte & ~(Word - 1);",
                                         "const std::uint64_t end = (end_byte + Word - 1) & ~(Word - 1);"),
            "retire-memo-kept": ("        if (retired.removed) {\n            words_memo.Clear();\n        }\n", ""),
            "retire-memo-always-emptied": ("        if (retired.removed) {\n            words_memo.Clear();",
                                           "        if (true) {\n            words_memo.Clear();"),
            "retire-not-reported": ("                retired.removed = true;\n", ""),
        },
    },
    {
        # 15.25 item 3 with 15.27 (CL-D9): ClassifyEntry, tested on the real bits in gpu_written_registry.cpp.
        "name": "classify",
        "header": "video_core/gpu_written_list.h",
        "test": "src/tests/video_core/gpu_written_registry.cpp",
        "tag": "[gpu-written-registry]",
        "mutations": {
            "classify-counts-mixed-entries": ("                return {true, std::nullopt};", "                result.written = true;"),
            "classify-ignores-reach": ("                result.reach_page = *device & ~(PageSize - 1);", "                result.reach_page = std::nullopt;"),
            "classify-reach-page-unaligned": ("                result.reach_page = *device & ~(PageSize - 1);", "                result.reach_page = *device;"),
            "classify-skips-next-pages": ("        at += piece;\n    }\n    return result;", "        break;\n    }\n    return result;"),
        },
    },
    {
        # 15.25 item 2 (CL-B6) through the sequences of 15.24 in gpu_written_registry.cpp.
        "name": "sync-covers-mark",
        "header": "video_core/buffer_cache/storage_buffer_size.h",
        "test": "src/tests/video_core/gpu_written_registry.cpp",
        "tag": "[gpu-written-registry]",
        "mutations": {
            "written-sync-ignores-the-mark": ("        use.sync_now = use.mark;\n", ""),
        },
    },
    {
        # BC3-B7 (32.104): the notice of a guest write behind the CPU dirty bits, per mapped segment.
        "name": "guest-write-notice",
        "header": "video_core/buffer_cache/guest_write_notice.h",
        "test": "src/tests/video_core/guest_write_notice.cpp",
        "tag": "[guest-write-notice]",
        "mutations": {
            "gwn-first-segment-only": ("        if (const auto device_address = memory.GpuToCpuAddress(segment_gpu)) {\n            note(*device_address, segment_size);\n        }",
                                       "        if (const auto device_address = memory.GpuToCpuAddress(segment_gpu)) {\n            note(*device_address, segment_size);\n            break;\n        }"),
            "gwn-notes-the-gpu-address": ("            note(*device_address, segment_size);", "            note(segment_gpu, segment_size);"),
            "gwn-notes-the-whole-size": ("            note(*device_address, segment_size);", "            note(*device_address, size);"),
            "gwn-notes-unmapped-segments": ("        if (const auto device_address = memory.GpuToCpuAddress(segment_gpu)) {\n            note(*device_address, segment_size);\n        }",
                                            "        const auto device_address = memory.GpuToCpuAddress(segment_gpu);\n        note(device_address.value_or(0), segment_size);"),
            "gwn-asks-another-range": ("memory.GetSubmappedRange(gpu_address, size)", "memory.GetSubmappedRange(gpu_address, size + 1)"),
        },
    },
    {
        # docs/draw-path-plan.md 32.42 (LW-2, step a): the producer copies of the list pages.
        "name": "list-page-copies",
        "header": "video_core/buffer_cache/list_page_copies.h",
        "test": "src/tests/video_core/list_page_copies.cpp",
        "tag": "[list-page-copies]",
        "mutations": {
            "lpc-producer-not-queued": ("                if (!entry.queued) {\n                    entry.queued = true;\n                    pending.push_back(page);\n                }", "                (void)pending;"),
            # docs/critical-path-study.md 10.156: the pending-list membership is an entry field (twice: noted again while queued;
            # noreset: TakePending leaves the field set, so a taken page is never queued again).
            "lpc-producer-queued-twice": ("                if (!entry.queued) {", "                if (true) {"),
            "lpc-take-pending-keeps-queued": ("                it->second.queued = false;", "                (void)it;"),
            # docs/critical-path-study.md 10.168 item 2 (DC3, option A): the posted dispatch's question.
            "lpc-has-pending-never": ("        return !pending.empty();", "        return false;"),
            "lpc-has-pending-always": ("        return !pending.empty();", "        return true;"),
            "lpc-other-kind-not-stale": ("                entry.stale = true;\n                entry.stale_kind = kind;", "                entry.stale_kind = kind;"),
            "lpc-stale-kind-lost": ("                entry.stale_kind = kind;\n                if (kind", "                if (kind"),
            "lpc-delete-keeps-staging": ("                if (kind == MutationKind::Delete && entry.has_copy) {\n                    Retire(entry);\n                }", "                (void)entry;"),
            "lpc-record-keeps-stale": ("        entry.stale = false; // a mutation after the producer shows as copy_writes != writes", "        (void)entry;"),
            "lpc-record-copy-writes-current": ("        entry.copy_writes = entry.producer_writes;", "        entry.copy_writes = entry.writes;"),
            "lpc-record-no-retire": ("        if (entry.has_copy) {\n            Retire(entry);\n        }\n        entry.staging = std::move(staging);", "        entry.staging = std::move(staging);"),
            "lpc-record-without-producer": ("        if (it == entries.end() || it->second.producer_writes == 0) {\n            return false;", "        if (it == entries.end()) {\n            return false;"),
            "lpc-ignores-complete": ("        if (!entry.complete || (gpu_words & ~entry.covered).any()) {", "        if ((gpu_words & ~entry.covered).any()) {"),
            "lpc-cpu-keeps-covered": ("                        entry.covered.reset(word);", "                        (void)word;"),
            "lpc-cpu-rounds-inward": ("                const auto word_from = from / 4;\n                const auto word_to = (to + 3) / 4;", "                const auto word_from = (from + 3) / 4;\n                const auto word_to = to / 4;"),
            "lpc-record-ignores-cpu-trims": ("        entry.covered = covered & ~entry.cpu_cleared_since_producer;", "        entry.covered = covered;"),
            "lpc-ignores-covered": ("        if (!entry.complete || (gpu_words & ~entry.covered).any()) {", "        if (!entry.complete) {"),
            "lpc-ignores-copy-writes": ("        if (entry.stale || (entry.has_copy && entry.copy_writes != entry.writes)) {", "        if (entry.stale) {"),
            "lpc-ignores-stale-flag": ("        if (entry.stale || (entry.has_copy && entry.copy_writes != entry.writes)) {", "        if (entry.has_copy && entry.copy_writes != entry.writes) {"),
            "lpc-retire-ignores-tick": ("            if (is_free(retired[i].first)) {", "            if (((void)is_free, true)) {"),
            "lpc-retire-inverted": ("            if (is_free(retired[i].first)) {", "            if (!is_free(retired[i].first)) {"),
            "lpc-tick-open-chunk": ("    return tick < current_tick;", "    return tick <= current_tick;"),
            "lpc-clear-keeps-staging": ("            if (entry.has_copy) {\n                Retire(entry);\n            }\n        }\n        entries.clear();", "            (void)entry;\n        }\n        entries.clear();"),
            # docs/critical-path-study.md 10.144 (HT1): the second reader, the handle table.
            "lpc-accepts-unregistered-reader": ("        const bool registered_for_reader = it != entries.end() && it->second.HasReader(reader);", "        const bool registered_for_reader = it != entries.end();"),
            "lpc-unregistered-list-reader-unnamed": ("            return reader == Reader::List ? Verdict::FallbackNew : Verdict::FallbackUnregistered;", "            return Verdict::FallbackUnregistered;"),
            "lpc-register-leaves-reader-unset": ("            Mark(entries[page], reader);\n            ++result.added;", "            (void)entries[page];\n            ++result.added;"),
            "lpc-register-ignores-limit": ("            if (registered[static_cast<std::size_t>(reader)] >= limit) {", "            if (false) {"),
            "lpc-register-tells-known-pages": ("            if (it != entries.end() && it->second.HasReader(reader)) {\n                continue;\n            }", "            (void)it;"),
            "lpc-note-mutation-no-reader": ("            Mark(entry, reader);\n            if (kind == MutationKind::Cpu) {", "            if (kind == MutationKind::Cpu) {"),
            "lpc-mark-not-counted": ("            ++registered[static_cast<std::size_t>(reader)];", "            (void)reader;"),
            "lpc-clear-keeps-registered": ("        registered.fill(0);", "        (void)registered;"),
        },
    },
    {
        # docs/critical-path-study.md 10.144 (HT1): the decision "is the copy of this table current?", over the page copies.
        "name": "handle-table-copies",
        "header": "video_core/buffer_cache/handle_table_copies.h",
        "test": "src/tests/video_core/handle_table_copies.cpp",
        "tag": "[handle-table-copies]",
        "mutations": {
            "htc-stale-counts-as-current": ("        case C::Verdict::FallbackStale:\n            ++stale;", "        case C::Verdict::FallbackStale:\n            ++hit;"),
            "htc-unregistered-counts-as-current": ("        case C::Verdict::FallbackUnregistered:\n            ++unregistered;", "        case C::Verdict::FallbackUnregistered:\n            ++hit;"),
            "htc-no-copy-counts-as-current": ("        case C::Verdict::FallbackNew:\n            ++no_copy;", "        case C::Verdict::FallbackNew:\n            ++hit;"),
            "htc-incomplete-counts-as-current": ("        case C::Verdict::FallbackIncomplete:\n            ++incomplete;", "        case C::Verdict::FallbackIncomplete:\n            ++hit;"),
            "htc-partial-is-current": ("        if (hit == pages) {", "        if (hit != 0) {"),
            "htc-incomplete-alone-not-partial": ("        if (hit != 0 || incomplete != 0) {", "        if (hit != 0) {"),
            "htc-empty-range-is-current": ("        if (pages == 0) {\n            return Verdict::Unregistered;", "        if (pages == 0) {\n            return Verdict::Current;"),
            "htc-stale-over-no-copy": ("        return no_copy != 0 ? Verdict::NoCopy : Verdict::Stale;", "        return stale != 0 ? Verdict::Stale : Verdict::NoCopy;"),
            "htc-no-copy-over-unregistered": ("        if (unregistered != 0) {", "        if (unregistered != 0 && no_copy == 0) {"),
            "htc-range-skips-last-page": ("        for (std::uint64_t page = first; page <= last; ++page) {\n            tally.Add", "        for (std::uint64_t page = first; page < last; ++page) {\n            tally.Add"),
            "htc-range-asks-the-list-reader": ("            tally.Add(table.CanUseCopy(page, WordsOnPage(address, size, page), C::Reader::HandleTable));", "            tally.Add(table.CanUseCopy(page, WordsOnPage(address, size, page), C::Reader::List));"),
            "htc-range-asks-the-whole-page": ("            tally.Add(table.CanUseCopy(page, WordsOnPage(address, size, page), C::Reader::HandleTable));", "            tally.Add(table.CanUseCopy(page, C::WordSet{}.set(), C::Reader::HandleTable));"),
            "htc-words-round-inward": ("word < (end - page_begin + 3) / 4; ++word) {", "word < (end - page_begin) / 4; ++word) {"),
            "htc-words-start-after-the-first": ("for (std::uint64_t word = (begin - page_begin) / 4;", "for (std::uint64_t word = (begin - page_begin + 3) / 4;"),
            # docs/critical-path-study.md 10.144 (HT2): the comparison with the copies and what it counts.
            "htc-compare-without-current-copy": ("    if (verdict != Verdict::Current) {\n        return {NotComparedOutcome(verdict), 0, 0};", "    if (false) {\n        return {NotComparedOutcome(verdict), 0, 0};"),
            "htc-compare-first-page-only": ("    for (std::uint64_t page = first; page <= last; ++page) {\n        const std::uint8_t* const copy", "    for (std::uint64_t page = first; page <= first; ++page) {\n        const std::uint8_t* const copy"),
            "htc-compare-whole-first-page": ("        const std::uint64_t begin = (std::max)(address, page_begin);", "        const std::uint64_t begin = page_begin;"),
            "htc-compare-whole-last-page": ("        const std::uint64_t end = (std::min)(address + size, page_begin + C::PageSize);", "        const std::uint64_t end = page_begin + C::PageSize;"),
            "htc-compare-never-disagrees": ("        if (differ.first != guest_end) {", "        if (false) {"),
            "htc-compare-disagree-without-place": ("            return {Outcome::Disagree, result.bytes + offset, begin + offset};", "            return {Outcome::Disagree, result.bytes, begin};"),
            "htc-compare-unreadable-agrees": ("            result.outcome = Outcome::Unreadable;\n            return result;", "            return result;"),
            "htc-compare-no-bytes-counted": ("        result.bytes += length;", "        (void)length;"),
            "htc-not-compared-no-copy-as-stale": ("    case Verdict::NoCopy:\n        return Outcome::NoCopy;", "    case Verdict::NoCopy:\n        return Outcome::Stale;"),
            "htc-not-compared-partial-as-stale": ("    case Verdict::Partial:\n        return Outcome::Partial;", "    case Verdict::Partial:\n        return Outcome::Stale;"),
            "htc-count-disagree-not-counted": ("        add(Counter::Disagree, 1);\n", ""),
            "htc-count-disagree-not-compared": ("    case Outcome::Disagree:\n        add(Counter::Compared, 1);", "    case Outcome::Disagree:\n        (void)comparison;"),
            "htc-count-agree-without-bytes": ("        add(Counter::Bytes, comparison.bytes);\n        break;\n    case Outcome::Disagree:", "        break;\n    case Outcome::Disagree:"),
            "htc-count-unreadable-as-compared": ("    case Outcome::Unreadable:\n        add(Counter::Unreadable, 1);", "    case Outcome::Unreadable:\n        add(Counter::Compared, 1);"),
            "htc-count-stale-as-no-copy": ("    case Outcome::Stale:\n        add(Counter::Stale, 1);", "    case Outcome::Stale:\n        add(Counter::NoCopy, 1);"),
        },
    },
]

if __name__ == "__main__":
    argv = sys.argv[1:]
    known = {name for group in GROUPS for name in group["mutations"]}
    unknown = set(argv) - known
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    status = 0
    for group in GROUPS:
        requested = [name for name in argv if name in group["mutations"]]
        if argv and not requested:
            continue
        result = header_mutants.main(ROOT, ROOT / "src" / group["header"], group["header"], ROOT / group["test"],
                                     group["tag"], group["mutations"], OUT / group["name"],
                                     f"gpu written lists mutants ({group['name']})", requested,
                                     warnings=["-Wall", "-Wextra"])
        if result != 0:
            sys.exit(result)
    sys.exit(status)
