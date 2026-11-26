# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 29 (PD-2 E1, policy buffer_commands): the buffer side's command packet.

Mutates a COPY of src/video_core/buffer_commands.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/buffer_commands.cpp against it and runs every [buffer-commands] case alone through
the shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything
else is exit 2.

The encoder and the replay are mutated field by field (a wrong encoding is what verify must catch), the comparator by each
kind of difference, the stager by the order rules (the gate armed and cleared, the scope replayed, the capacity policy)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("BUFFER_COMMANDS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "buffer-commands-mutants"))
HEADER = ROOT / "src/video_core/buffer_commands.h"
TEST = ROOT / "src/tests/video_core/buffer_commands.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # PD2-E4-B2: a grow-only stager never replays a full packet from inside a draw.
    "grow-only-ignored": ("if (packet.Full() && !grow_only) {", "if (packet.Full()) {"),
    # PD2-E1-D2: End closes the scope before its replay.
    "end-closes-after-replay": ("        open = false;\n        ReplayResult result = Replay(executor);",
                                "        ReplayResult result = Replay(executor);\n        open = false;"),
    # PD2-E4-B4: a slot exposes only its own packet's commands.
    "slot-begin-keeps-commands": ("        packet.Clear();\n        generation = number;", "        generation = number;"),
    "slot-for-ignores-generation": ("return generation == number && detached ? packet : empty;", "(void)number; return detached ? packet : empty;"),
    # PD2-E1-D1: a replay that threw keeps its packet (its prefix would be recorded again); E4b: Detach replays or keeps
    # the packet; a replay in progress reads as pending.
    "replay-throw-keeps-packet": ("                if (std::uncaught_exceptions() > exceptions) {",
                                  "                if (false && std::uncaught_exceptions() > exceptions) {"),
    "detach-keeps-packet": ("        std::swap(out, packet);\n        packet.Clear();", "        out = packet;"),
    "pending-while-replaying": ("return !packet.Empty() && !replaying;", "return !packet.Empty();"),
    # The encoder.
    "encode-barrier-dropped": (".flag = static_cast<std::uint8_t>(barrier ? 1 : 0)", ".flag = static_cast<std::uint8_t>(barrier ? 0 : 0)"),
    "encode-copy-src-dst-swapped": ("payload.push_back(copy.src_offset);\n            payload.push_back(copy.dst_offset);",
                                    "payload.push_back(copy.dst_offset);\n            payload.push_back(copy.src_offset);"),
    "encode-clear-value-lost": ("Push({.kind = Kind::ClearBuffer, .word = value,", "Push({.kind = Kind::ClearBuffer, .word = value * 0,"),
    "encode-index-type-lost": ("Push({.kind = Kind::IndexBind, .word = type,", "Push({.kind = Kind::IndexBind, .word = type * 0,"),
    "encode-forget-as-bind": ("Push({.kind = Kind::IndexBindForget,", "Push({.kind = Kind::IndexBind,"),
    "encode-stride-lost": ("Push({.kind = Kind::VertexBufferExt, .index = index, .word = stride,",
                           "Push({.kind = Kind::VertexBufferExt, .index = index, .word = size + stride * 0,"),
    "encode-feedback-size-lost": ("Push({.kind = Kind::TransformFeedback, .index = index, .handle = buffer, .offset = offset, .size = size});",
                                  "Push({.kind = Kind::TransformFeedback, .index = index, .handle = buffer, .offset = offset, .size = offset + size * 0});"),
    "encode-arrays-length-unchecked": ("            if (array.size() != buffers.size()) {", "            if (array.size() != buffers.size() && false) {"),
    "encode-arrays-start-zero": ("        command.payload = static_cast<std::uint32_t>(payload.size());\n        ReservePayload(buffers.size()",
                                 "        command.payload = 0;\n        ReservePayload(buffers.size()"),
    "encode-grows-not-counted": ("        if (commands.size() == commands.capacity()) {\n            ++grows;",
                                 "        if (commands.size() == commands.capacity()) {\n            grows += 0;"),
    # The replay.
    "replay-array-stride-wrong": ("return words.subspan(command.payload + which * command.count, command.count);",
                                  "return words.subspan(command.payload + which, command.count);"),
    "replay-copy-size-wrong": ("copies[i] = Copy{words[at], words[at + 1], words[at + 2]};",
                               "copies[i] = Copy{words[at], words[at + 1], words[at + 1]};"),
    "replay-ext-offset-as-size": ("sink.VertexBufferExt(command.index, command.handle, static_cast<std::uint32_t>(command.offset),\n                                 static_cast<std::uint32_t>(command.size), command.word);",
                                  "sink.VertexBufferExt(command.index, command.handle, static_cast<std::uint32_t>(command.offset),\n                                 static_cast<std::uint32_t>(command.offset), command.word);"),
    "replay-pre-as-post": ("        case Kind::PreCopyBarrier:\n            sink.PreCopyBarrier();\n            break;\n        case Kind::PostCopyBarrier:\n            sink.PostCopyBarrier();\n            break;\n        case Kind::ClearBuffer:\n            sink.ClearBuffer(command.handle",
                           "        case Kind::PreCopyBarrier:\n            sink.PostCopyBarrier();\n            break;\n        case Kind::PostCopyBarrier:\n            sink.PostCopyBarrier();\n            break;\n        case Kind::ClearBuffer:\n            sink.ClearBuffer(command.handle"),
    # The comparator.
    "compare-payload-not-read": ("                if (a + i >= expected.size() || b + i >= got.size() || expected[a + i] != got[b + i]) {",
                                 "                if (a + i >= expected.size() || b + i >= got.size()) {"),
    "compare-missing-not-counted": ("        if (!has_a || !has_b || expected[a] != got[b]) {", "        if (has_a && has_b && expected[a] != got[b]) {"),
    "compare-first-not-kept": ("            result.first[result.kept++] = difference;", "            (void)difference;"),
    # The stager.
    "stage-gate-not-armed": ("        if (packet.Empty()) {\n            executor.Arm();", "        if (false) {\n            executor.Arm();"),
    "replay-gate-not-cleared": ("        executor.Disarm();\n        if (packet.Empty()) {", "        if (packet.Empty()) {"),
    "end-without-replay": ("        open = false;\n        ReplayResult result = Replay(executor);", "        open = false;\n        ReplayResult result;\n        (void)executor;"),
    "full-not-replayed": ("        if (packet.Full() && !grow_only) {\n            result = Flush(FlushReason::Full, executor);", "        if (false) {\n            result = Flush(FlushReason::Full, executor);"),
    "verify-records-packet-on-difference": ("            ReplayLog(direct_log.Log(), executor);", "            BufferCommands::Replay(packet, executor);"),
    "verify-direct-log-not-written": ("        if (mode == Mode::Verify) {\n            call(direct_log);", "        if (mode == Mode::Staged) {\n            call(direct_log);"),
    "forced-reason-miscounted": ("            ++stats.forced[static_cast<std::size_t>(reason)];", "            ++stats.forced[0 * static_cast<std::size_t>(reason)];"),
    "direct-scope-opens": ("        if (mode == Mode::Direct) {\n            return;\n        }\n        open = true;", "        open = true;"),
    # The line.
    "line-take-keeps-scopes": ("        scopes = scopes_staged = commands = bytes = replays = verify_commands = verify_differences = 0;",
                               "        scopes_staged = commands = bytes = replays = verify_commands = verify_differences = 0;"),
    "line-take-resets-total": ("    std::uint64_t verify_differences_total{}; ///< process total, never taken (the alarm)\n    std::uint64_t grows_total{};              ///< process total\n    std::uint64_t dropped_total{}; ///< PD2-E1-D1: packets dropped after their replay threw (process total)\n    [[nodiscard]] Stats Take() {\n        Stats taken = *this;",
                               "    std::uint64_t verify_differences_total{}; ///< process total, never taken (the alarm)\n    std::uint64_t grows_total{};              ///< process total\n    std::uint64_t dropped_total{}; ///< PD2-E1-D1: packets dropped after their replay threw (process total)\n    [[nodiscard]] Stats Take() {\n        Stats taken = *this;\n        verify_differences_total = 0;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/buffer_commands.h", TEST, "[buffer-commands]", MUTATIONS,
                                 OUT, "buffer-commands mutants", sys.argv[1:]))
