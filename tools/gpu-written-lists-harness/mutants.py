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
            "mark-skips-last-page": ("for (std::uint64_t page = first; page <= last;) {",
                                     "for (std::uint64_t page = first; page < last;) {"),
            "mark-word-mask-one-short": ("(std::uint64_t{1} << bits) - 1) << first_bit;",
                                         "(std::uint64_t{1} << bits) - 2) << first_bit;"),
            "mark-whole-word-empty": ("(bits == 64 ? ~std::uint64_t{0} :", "(bits == 64 ? std::uint64_t{0} :"),
            "mark-trusts-load": ("if ((word.load(std::memory_order_relaxed) & mask) != mask) {",
                                 "if ((word.load(std::memory_order_relaxed) & mask) == 0) {"),
            "mark-wrap-not-clamped": ("const std::uint64_t last = end < address ? Pages - 1 :",
                                      "const std::uint64_t last = end < address ? first :"),
            "any-past-space-false": ("        if (last >= Pages) {\n            return true;",
                                     "        if (last >= Pages) {\n            return false;"),
            "any-wrap-false": ("        if (end < address) {\n            return true;\n        }\n        const std::uint64_t last = end >> PageBits;",
                               "        if (end < address) {\n            return false;\n        }\n        const std::uint64_t last = end >> PageBits;"),
            "any-skips-last-page": ("for (std::uint64_t page = first; page <= last; ++page) {",
                                    "for (std::uint64_t page = first; page < last; ++page) {"),
            "mark-words-not-counted": ("            ++read;\n", ""),
            "clear-keeps-bits": ("            word.store(0, std::memory_order_relaxed);\n", ""),
            "memo-matches-address-only": ("if (slot.address == address && slot.size == size) {",
                                          "if (slot.address == address) {"),
            "memo-never-stores": ("        slot.address = address;\n        slot.size = size;\n", ""),
            "memo-clear-keeps": ("        slots.fill(Slot{});\n", ""),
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
            "gpu-bytes-not-counted": ("            result.gpu_bytes += to - from;\n", ""),
        },
    },
    {
        "name": "registry",
        "header": "video_core/buffer_cache/gpu_written_registry.h",
        "test": "src/tests/video_core/gpu_written_registry.cpp",
        "tag": "[gpu-written-registry]",
        "mutations": {
            "bits-get-the-window-only": ("pages->Mark(whole_address, whole_size);", "pages->Mark(known_address, known_size);"),
            # 15.15: the provenance is recorded from the first write, not only on list pages.
            "provenance-only-on-list-pages": ("if (!words_memo.Seen(known_address, known_size)) {",
                                              "if (list_pages.Intersects(known_address, known_size) && !words_memo.Seen(known_address, known_size)) {"),
            # The pure stand-in of "a download erases gpu_written_words" (the real download is the contract harness's).
            "provenance-erased-at-registration": ("                list_pages.Add(page, GpuWrittenList::PageSize);\n",
                                                  "                list_pages.Add(page, GpuWrittenList::PageSize);\n                gpu_written_words.Subtract(page, GpuWrittenList::PageSize);\n"),
            "memo-spares-list-effects": ("if (list_pages.Empty() || !list_pages.Intersects(whole_address, whole_size)) {",
                                         "if (!written.words_added || list_pages.Empty() || !list_pages.Intersects(whole_address, whole_size)) {"),
            "list-piece-not-downloadable": ("            apply(start, end - start);\n", ""),
            "list-piece-not-provenance": ("            gpu_written_words.Add(start, end - start);\n", ""),
            "past-window-not-recorded": ("        NotePastWindow(known_address, known_size, whole_address, whole_size);\n", ""),
            "past-window-left-side-lost": ("        add(whole_address, (std::min)(known_address, whole_end));\n", ""),
            "registered-page-counted-again": ("                if (list_pages.Intersects(page, GpuWrittenList::PageSize)) {\n                    continue;",
                                              "                if (false) {\n                    continue;"),
            "unmapped-chunk-registered": ("            if (!chunk.device || chunk.size == 0) {", "            if (chunk.size == 0) {"),
            "cpu-reuse-outside-list-pages": ("        if (list_pages.Empty() || !list_pages.Intersects(address, size)) {\n            return false;",
                                             "        if (gpu_written_words.Intersects(address, size)) {\n            return true;\n        }\n        if (list_pages.Empty() || !list_pages.Intersects(address, size)) {\n            return false;"),
            "cpu-reuse-any-list-byte": ("if (!hit && gpu_written_words.Intersects(start, end - start)) {", "if (!hit) {"),
            "bit-words-not-reported": ("written.bit_words = pages->Mark(whole_address, whole_size);", "pages->Mark(whole_address, whole_size);"),
            "intervals-from-list-pages": ("return gpu_written_words.IntervalCount();", "return list_pages.IntervalCount();"),
            "clear-keeps-provenance": ("        gpu_written_words.Clear();\n", ""),
            "clear-keeps-bits-memo": ("        bits_memo.Clear();\n", ""),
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
