# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the session lifecycle (docs/critical-path-study.md 10.7, E1 part A): the pure header
src/video_core/session_lifecycle.h, the shutdown steps of src/video_core/host1x/syncpoint_manager.cpp (CancelWaits,
ClearPendingActions, FlushHostActions, the action IDs) and the queue of unmaps held during the shutdown,
src/core/deferred_unmaps.h (10.19, 10.23, 10.32, 10.35). Mutates a COPY of one of the three files (the headers' copies
precede src/ on the include path; the .cpp's copy is compiled in place of the original), builds src/tests/video_core/session_lifecycle.cpp
against it and runs every [session-lifecycle] case alone through the shared Catch2 executor
(tools/common/catch2_executor.py). Only a normal CHECK/REQUIRE failure kills a mutant; signals, unexpected exceptions
and hangs are executor errors (exit 2), a mutant nobody kills is a survivor (exit 1).

Usage: python3 -I tools/frame-stats-harness/session-lifecycle-mutants.py [mutant ...] [--controls]
Env:   SESSION_LIFECYCLE_MUTANTS_OUT  output directory (default ${TMPDIR:-/tmp}/session-lifecycle-mutants)"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
from catch2_executor import ExecutorError, case_spec, list_cases, run_case, run_controls  # noqa: E402

OUT = Path(os.environ.get("SESSION_LIFECYCLE_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "session-lifecycle-mutants"))
HEADER_REL = "video_core/session_lifecycle.h"
SOURCE_REL = "video_core/host1x/syncpoint_manager.cpp"
DEFERRED_REL = "core/deferred_unmaps.h"
TEST = ROOT / "src/tests/video_core/session_lifecycle.cpp"
TAG = "[session-lifecycle]"

H = HEADER_REL
C = SOURCE_REL
D = DEFERRED_REL
# name: (file, pattern, replacement). Each pattern must occur exactly once in its file.
MUTATIONS = {
    # State machine.
    "reset-any-state": (H, "        if (current != SessionState::Idle && current != SessionState::Stopped) {",
                        "        if (false) {"),
    "reset-keeps-discards": (H, "            discard.store(0, std::memory_order_relaxed);\n", "            (void)discard;\n"),
    "reset-keeps-phase-times": (H, "        phase_ns = {};\n", ""),
    "reset-keeps-hooks": (H, "            DisarmFrontBack();\n            DisarmRender();\n        }\n        phase_ns",
                          "        }\n        phase_ns"),
    "begin-any-state": (H, "        if (current != SessionState::Idle) {\n            Violation(\"Begin",
                        "        if (false) {\n            Violation(\"Begin"),
    "begin-no-running": (H, "        state.store(SessionState::Running, std::memory_order_release);\n", ""),
    "shutdown-repeats-from-stopped": (H, "        if (current == SessionState::Stopped) {", "        if (false) {"),
    "shutdown-reentrant": (H, "        if (current != SessionState::Idle && current != SessionState::Running) {\n"
                              "            Violation(\"Shutdown",
                           "        if (false) {\n            Violation(\"Shutdown"),
    "phases-2-3-swapped": (H, "        RunPhase(1, SessionState::StoppingFrontBack, stop_front_back);",
                           "        RunPhase(1, SessionState::StoppingFrontBack, stop_render_fences);\n"
                           "        (void)stop_front_back;"),
    "phase-3-wrong-state": (H, "        RunPhase(2, SessionState::StoppingRenderFences, stop_render_fences);",
                            "        RunPhase(2, SessionState::StoppingFrontBack, stop_render_fences);"),
    "phase-4-skipped": (H, "        RunPhase(3, SessionState::DrainingWorker, drain_worker);\n", "        (void)drain_worker;\n"),
    "phase-time-not-kept": (H, "        phase_ns[index] = Now() - start;\n", "        (void)index;\n        (void)start;\n"),
    "phase-time-wrong-slot": (H, "        phase_ns[index] = Now() - start;", "        phase_ns[0] = Now() - start;\n        (void)index;"),
    "clock-ignored": (H, "now != nullptr) {\n            return now();", "false) {\n            return now();"),
    "stopped-not-set": (H, "        state.store(SessionState::Stopped, std::memory_order_release);\n        return true;",
                        "        return true;"),
    "started-from-not-kept": (H, "        started_from = current;\n", ""),
    # Hooks and their phases.
    "no-check-after-phase-2": (H, "        if (FrontBackArmed()) {", "        if (false) {"),
    "no-check-after-phase-3": (H, "        if (hooks.render_pages.load(std::memory_order_acquire) != nullptr) {\n"
                                  "            Violation(\"render hook",
                               "        if (false) {\n            Violation(\"render hook"),
    "clear-front-back-any-state": (H, "        if (State() != SessionState::StoppingFrontBack) {", "        if (false) {"),
    "clear-render-any-state": (H, "        if (State() != SessionState::StoppingRenderFences) {", "        if (false) {"),
    "clear-front-back-noop": (H, "        DisarmFrontBack();\n    }\n\n    /// Phase 3", "    }\n\n    /// Phase 3"),
    "clear-front-back-clears-render": (H, "        DisarmFrontBack();\n    }\n\n    /// Phase 3",
                                       "        DisarmFrontBack();\n        DisarmRender();\n    }\n\n    /// Phase 3"),
    "clear-render-noop": (H, "        DisarmRender();\n    }\n\n    /// The owner's", "    }\n\n    /// The owner's"),
    "disarm-keeps-draw-thread": (H, "        hooks.draw_thread.function.store(nullptr, std::memory_order_release);\n", ""),
    "disarm-keeps-flush-carried": (H, "        hooks.flush_carried.function.store(nullptr, std::memory_order_release);\n",
                                   ""),
    "front-back-armed-misses-front-drain": (H, "hooks.stream_write.Armed() || hooks.front_drain.Armed() ||",
                                            "hooks.stream_write.Armed() ||"),
    "owner-ignored": (H, "owner.load(std::memory_order_relaxed) != by || ", ""),
    "owner-fallback-uncounted": (H, "        owner_fallbacks.fetch_add(1, std::memory_order_relaxed);\n", ""),
    "owner-fallback-silent": (H, "        Report(Level::Warning, \"[SessionLifecycle] hooks disarmed by their owner's",
                              "        if (false) Report(Level::Warning, \"[SessionLifecycle] hooks disarmed by their owner's"),
    "owner-fallback-repeats": (H, " || !AnyArmed()) {\n            return false;", ") {\n            return false;"),
    "owner-fallback-keeps-render": (H, "        DisarmFrontBack();\n        DisarmRender();\n        owner.store(nullptr",
                                    "        DisarmFrontBack();\n        owner.store(nullptr"),
    "register-any-state": (H, "        if (current != SessionState::Idle && current != SessionState::Running) {\n"
                              "            Violation(\"hook",
                           "        if (false) {\n            Violation(\"hook"),
    "arm-no-function": (H, "        hook.function.store(function, std::memory_order_release);\n", "        (void)function;\n"),
    "arm-render-no-store": (H, "        hooks.render_pages.store(marks, std::memory_order_release);\n", "        (void)marks;\n"),
    "arm-no-owner": (H, "        owner.store(by, std::memory_order_relaxed);\n        // The context first",
                     "        (void)by;\n        // The context first"),
    "arm-no-context": (H, "        hook.context.store(context, std::memory_order_relaxed);\n", "        (void)context;\n"),
    # Not silent.
    "violation-uncounted": (H, "        violations.fetch_add(1, std::memory_order_relaxed);\n", ""),
    "violation-silent": (H, "        Report(Level::Error, prefixed, args...);\n", "        ((void)args, ...);\n"),
    "discards-gate-inverted": (H, "        if (count != 0) {\n            discards", "        if (count == 0) {\n            discards"),
    "summary-fences-ring-swapped": (H, "static_cast<unsigned long long>(Discards(SessionDiscard::Fences)),\n"
                                       "                      static_cast<unsigned long long>(Discards(SessionDiscard::Ring)),",
                                    "static_cast<unsigned long long>(Discards(SessionDiscard::Ring)),\n"
                                    "                      static_cast<unsigned long long>(Discards(SessionDiscard::Fences)),"),
    # E1-A-B4: the GPU thread's commands left unrun.
    "unrun-ignores-taken": (H, "    std::uint64_t dropped = taken_not_run ? 1 : 0;", "    std::uint64_t dropped = 0;\n    (void)taken_not_run;"),
    "unrun-ignores-queue": (H, "    while (queue.TryPop(scratch)) {\n        ++dropped;\n    }",
                            "    while (queue.TryPop(scratch)) {\n    }"),
    "unrun-keeps-queue": (H, "    while (queue.TryPop(scratch)) {\n        ++dropped;\n    }",
                          "    if (queue.TryPop(scratch)) {\n        ++dropped;\n    }"),
    "summary-front-queue-missing": (H, "                      static_cast<unsigned long long>(Discards(SessionDiscard::FrontQueue)),\n",
                                    "                      0ULL,\n"),
    # SyncpointManager's shutdown steps.
    "cancel-no-flag": (C, "        waits_cancelled.store(true, std::memory_order_release);\n", ""),
    "cancel-no-host-notify": (C, "    wait_host_cv.notify_all();\n}\n\nvoid SyncpointManager::FlushHostActions",
                              "}\n\nvoid SyncpointManager::FlushHostActions"),
    "cancel-no-guest-notify": (C, "    wait_guest_cv.notify_all();\n    wait_host_cv", "    wait_host_cv"),
    "wait-ignores-cancel": (C, " ||\n               waits_cancelled.load(std::memory_order_acquire);", ";"),
    "clear-uncounted": (C, "            dropped += guest_action_storage[i].size() + host_action_storage[i].size();\n", ""),
    "clear-counts-guest-only": (C, "dropped += guest_action_storage[i].size() + host_action_storage[i].size();",
                                "dropped += guest_action_storage[i].size();"),
    "clear-keeps-host": (C, "            dropped_host[i].swap(host_action_storage[i]);\n", ""),
    "clear-keeps-guest": (C, "            dropped_guest[i].swap(guest_action_storage[i]);\n", ""),
    # E1-A-B3: the cancel stays (an ioctl on its way to WaitHost after phase 1 cancelled).
    "cancel-not-sticky": (C, "    wait_host_cv.notify_all();\n}\n\nvoid SyncpointManager::FlushHostActions",
                          "    wait_host_cv.notify_all();\n    waits_cancelled.store(false, std::memory_order_release);\n}\n\n"
                          "void SyncpointManager::FlushHostActions"),
    # E1-A-B1: the barrier nvhost_ctrl takes before its events go.
    "flush-no-guard": (C, "    std::scoped_lock lk(guard);\n}\n\nu64", "}\n\nu64"),
    # E1-A-B1 (10.18): actions are named by a stable ID, never by a node a later registration may reuse.
    "deregister-any-id": (C, "        if (it->id == handle.id) {", "        (void)handle;\n        if (true) {"),
    "action-id-not-advanced": (C, "    const u64 id = ++last_action_id;", "    const u64 id = last_action_id;"),
    "handle-without-id": (C, "    return ActionHandle{id};", "    return ActionHandle{};"),
    "deregister-keeps-action": (C, "            action_storage.erase(it);\n            return true;",
                                "            return true;"),
    "deregister-reports-absent-found": (C, "    }\n    return false;\n}\n\nbool SyncpointManager::DeregisterGuestAction",
                                        "    }\n    return true;\n}\n\nbool SyncpointManager::DeregisterGuestAction"),
    # E1-A-B2 (10.19): the unmap window and the held requests.
    "unmap-window-any-state": (H, "        if (State() != SessionState::StoppingProducers) {", "        if (false) {"),
    "unmap-window-not-opened": (H, "        defer_unmaps.store(true, std::memory_order_seq_cst);\n", ""),
    "unmap-window-not-closed": (H, "        defer_unmaps.store(false, std::memory_order_release);\n"
                                   "        block_map_requests.store(false, std::memory_order_release);\n    }\n\n    /// Read",
                                "        block_map_requests.store(false, std::memory_order_release);\n    }\n\n    /// Read"),
    "unmap-window-end-silent": (H, "        if (State() != SessionState::DrainingWorker) {\n            Violation(\"EndUnmapDeferral",
                                "        if (false) {\n            Violation(\"EndUnmapDeferral"),
    "unmap-window-left-open": (H, "        if (IsDeferringUnmaps()) {\n            Violation(\"unmap deferral still on",
                               "        if (false) {\n            Violation(\"unmap deferral still on"),
    "summary-deferred-missing": (H, "                      static_cast<unsigned long long>(Discards(SessionDiscard::DeferredUnmaps)),\n",
                                 "                      0ULL,\n"),
    # 10.23: the entry ignores the open window (the old "never defer").
    "defer-never": (H, "        if (defer_unmaps.load(std::memory_order_seq_cst)) {\n            LeaveUnmapBody();",
                    "        if (false) {\n            LeaveUnmapBody();"),
    "defer-uncounted": (D, "                lifecycle->NoteDiscards(VideoCommon::SessionDiscard::DeferredUnmaps, 1);\n", ""),
    "defer-held-but-run": (D, "                return {};\n", "                return VideoCommon::UnmapBody{lifecycle};\n"),
    "drain-keeps-queue": (D, "            taken.swap(requests);", "            taken = requests;"),
    "drain-reversed": (D, "        for (const Request& request : taken) {\n            run(request);",
                       "        for (auto it = taken.rbegin(); it != taken.rend(); ++it) {\n            run(*it);"),
    "drain-runs-none": (D, "            run(request);\n", "            (void)request;\n            (void)run;\n"),
    "dropped-uncounted": (D, "        lifecycle->NoteDiscards(VideoCommon::SessionDiscard::DroppedUnmaps, requests.size());\n", ""),
    "owners-remove-noop": (D, "        owners.erase(std::remove(owners.begin(), owners.end(), owner), owners.end());\n",
                           "        (void)owner;\n"),
    "owners-drain-first-only": (D, "            total += drain_one(*owner);\n", "            total += drain_one(*owner);\n            break;\n"),
    # 10.23 item 2: a heap mapper destroyed in the window drops its held requests (its destructor unmaps the ranges).
    "discard-noop": (D, "        requests.clear();\n", ""),
    # 10.23 item 3: the in-flight barrier at phase 1's entry.
    "begin-no-wait": (H, "            in_flight_unmaps.wait(running, std::memory_order_seq_cst);\n", "            break;\n"),
    "enter-not-counted": (H, "        in_flight_unmaps.fetch_add(1, std::memory_order_seq_cst);\n",
                          "        (void)in_flight_unmaps.load(std::memory_order_seq_cst);\n"),
    "held-entry-stays-counted": (H, "            LeaveUnmapBody();\n            return UnmapBody{};", "            return UnmapBody{};"),
    "leave-no-decrement": (H, "        if (in_flight_unmaps.fetch_sub(1, std::memory_order_seq_cst) == 1 &&",
                           "        if (in_flight_unmaps.load(std::memory_order_seq_cst) == 1 &&"),
    "leave-no-notify": (H, "            in_flight_unmaps.notify_all();\n", ""),
    # 10.23 item 3: the shutdown's null-access guard.
    "null-read-outside-window": (H, "        if (!IsDeferringUnmaps()) {\n            return false;\n        }\n        std::memset",
                                 "        std::memset"),
    "null-write-outside-window": (H, "    [[nodiscard]] bool AbsorbNullWrite() noexcept {\n        if (!IsDeferringUnmaps()) {",
                                  "    [[nodiscard]] bool AbsorbNullWrite() noexcept {\n        if (false) {"),
    "null-read-not-zeroed": (H, "        std::memset(dest, 0, size);\n", "        (void)dest;\n        (void)size;\n"),
    "null-read-uncounted": (H, "        std::memset(dest, 0, size);\n        NoteDiscards(SessionDiscard::NullAccesses, 1);",
                            "        std::memset(dest, 0, size);"),
    "summary-null-missing": (H, "                      static_cast<unsigned long long>(Discards(SessionDiscard::NullAccesses)),\n",
                             "                      0ULL,\n"),
    # 10.32 (closes 10.26): maps and reservations over a held request are refused in the window.
    "refuse-never": (D, "        if (!lifecycle->IsDeferringUnmaps()) [[likely]] {", "        if (true) {"),
    "refuse-outside-window": (D, "        if (!lifecycle->IsDeferringUnmaps()) [[likely]] {", "        if (false) {"),
    "refuse-any-held": (D, "            if (std::none_of(requests.begin(), requests.end(), overlaps)) {",
                        "            if (requests.empty() && std::none_of(requests.begin(), requests.end(), overlaps)) {"),
    "refuse-unnoted": (D, "        lifecycle->NoteRefusedRemap(where, address, size);\n",
                       "        (void)where;\n        (void)address;\n        (void)size;\n"),
    "overlap-inclusive": (D, "a < b + b_size && b < a + a_size", "a <= b + b_size && b <= a + a_size"),
    "refused-uncounted": (H, ".fetch_add(1, std::memory_order_relaxed) + 1;", ".load(std::memory_order_relaxed) + 1;"),
    "refused-silent": (H, "        if ((count & (count - 1)) == 0) {", "        if (false) {"),
    "refused-not-rate-limited": (H, "        if ((count & (count - 1)) == 0) {", "        if (true) {"),
    # 10.35: a batch refused whole when an entry maps over a range an earlier entry releases.
    "batch-releases-ignored": (D, "        if (released == nullptr || !released->Overlaps(address, size)) {",
                               "        if (released == nullptr || true) {"),
    "batch-always-refused": (D, "        if (released == nullptr || !released->Overlaps(address, size)) {",
                             "        if (released == nullptr) {"),
    "batch-skips-held": (D, "        if (released == nullptr || !released->Overlaps(address, size)) {",
                         "        if (released != nullptr && !released->Overlaps(address, size)) {\n"
                         "            return false;\n        }\n        if (released == nullptr) {"),
    "batch-release-not-added": (D, "            ranges.push_back({address, size});", "            (void)address;"),
    "batch-no-prepass": (D, "        return lifecycle->IsDeferringUnmaps();", "        return false;"),
    "summary-refused-missing": (H, "                      static_cast<unsigned long long>(Discards(SessionDiscard::RefusedRemaps)),\n",
                                "                      0ULL,\n"),
    # 10.38: the barrier in two steps for map and remap requests.
    "map-barrier-no-wait": (H, "        for (std::uint32_t running = in_flight_map_requests.load(std::memory_order_seq_cst); running != 0;",
                            "        for (std::uint32_t running = 0; running != 0;"),
    "map-barrier-window-first": (H, "        block_map_requests.store(true, std::memory_order_seq_cst);\n",
                                 "        block_map_requests.store(true, std::memory_order_seq_cst);\n"
                                 "        defer_unmaps.store(true, std::memory_order_seq_cst);\n"),
    "map-enter-ignores-block": (H, "        if (block_map_requests.load(std::memory_order_seq_cst)) {\n            LeaveMapRequest();",
                                "        if (false) {\n            LeaveMapRequest();"),
    "map-end-keeps-block": (H, "        defer_unmaps.store(false, std::memory_order_release);\n"
                               "        block_map_requests.store(false, std::memory_order_release);\n    }",
                            "        defer_unmaps.store(false, std::memory_order_release);\n    }"),
    "map-leave-no-notify": (H, "            in_flight_map_requests.notify_all();\n", ""),
    "map-refused-keeps-count": (H, "            LeaveMapRequest();\n            return MapRequestGuard{};",
                                "            return MapRequestGuard{};"),
    "map-shutdown-keeps-block": (H, "            defer_unmaps.store(false, std::memory_order_release);\n"
                                    "            block_map_requests.store(false, std::memory_order_release);\n",
                                 "            defer_unmaps.store(false, std::memory_order_release);\n"),
}


def build(directory, header_text, source_text, deferred_text):
    header = directory / HEADER_REL
    header.parent.mkdir(parents=True, exist_ok=True)
    header.write_text(header_text)
    deferred = directory / DEFERRED_REL
    deferred.parent.mkdir(parents=True, exist_ok=True)
    deferred.write_text(deferred_text)
    source = directory / "syncpoint_manager.cpp"
    source.write_text(source_text)
    binary = directory / "bin"
    binary.unlink(missing_ok=True)
    with (directory / "build.log").open("w") as log:
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1",
                        "-I", str(directory), "-I", str(ROOT / "src"), str(TEST), str(source), "-lCatch2Main",
                        "-lCatch2", "-o", str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def exercise(binary, directory, protocol):
    env = dict(os.environ)
    killed = []
    names = list_cases(binary, TAG, env)
    for index, name in enumerate(names):
        try:
            outcome = run_case(binary, case_spec(name), env, directory / f"case-{index:02d}.log", protocol)
        except ExecutorError as error:
            raise ExecutorError(f"{name}: {error}") from error
        if outcome == "kill":
            killed.append(name)
    return len(names), killed


def run(argv):
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    protocol = run_controls(OUT / "executor-controls", dict(os.environ))
    if argv == ["--controls"]:
        return 0
    texts = {H: (ROOT / "src" / HEADER_REL).read_text(), C: (ROOT / "src" / SOURCE_REL).read_text(),
             D: (ROOT / "src" / DEFERRED_REL).read_text()}
    directory = OUT / "control"
    total, killed = exercise(build(directory, texts[H], texts[C], texts[D]), directory, protocol)
    print(f"== control (no mutation): {len(killed)}/{total} cases failed", flush=True)
    if killed:
        raise ExecutorError(f"control failed cases: {killed}")
    requested = set(argv)
    if requested - set(MUTATIONS):
        raise ExecutorError(f"unknown mutation: {requested - set(MUTATIONS)}")
    done = 0
    survivors = []
    for name, (target, old, new) in MUTATIONS.items():
        if requested and name not in requested:
            continue
        if texts[target].count(old) != 1:
            raise ExecutorError(f"{name}: pattern found {texts[target].count(old)} times in {target}")
        mutated = dict(texts)
        mutated[target] = texts[target].replace(old, new)
        directory = OUT / name
        total, killed = exercise(build(directory, mutated[H], mutated[C], mutated[D]), directory, protocol)
        print(f"== {name}: {len(killed)}/{total} cases killed it (each alone)", flush=True)
        for case in killed:
            print(f"   FAIL  {case}", flush=True)
        if not killed:
            print(f"SURVIVED: {name}", file=sys.stderr, flush=True)
            survivors.append(name)
        else:
            done += 1
    if survivors:
        print(f"session-lifecycle mutants: {len(survivors)} survived: {survivors}", file=sys.stderr, flush=True)
        return 1
    print(f"session-lifecycle mutants: {done} applied, compiled and killed", flush=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(run(sys.argv[1:]))
    except (ExecutorError, subprocess.CalledProcessError) as error:
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        sys.exit(2)
