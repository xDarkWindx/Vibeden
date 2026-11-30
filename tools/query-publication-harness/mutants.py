# SPDX-License-Identifier: GPL-3.0-or-later
"""7.5.13 mutations of the publication sections and of the atomic flags; the shared executor accepts only normal
CHECK/REQUIRE failures (a signal or an unexpected exception is an executor error, a survivor exits 1).
Usage: python3 -I mutants.py [mutation-name...]"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
TEST = ROOT / "src/tests/video_core/query_publication.cpp"
OUT = Path(os.environ.get("QUERY_PUBLICATION_MUTANTS_OUT", "/tmp/query-publication-mutants"))
PUB = "video_core/query_cache/query_publication.h"
BASE = "video_core/query_cache/query_base.h"
SECTION = """    std::scoped_lock lock{mutex};
    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    Hook::AfterDecision();
    write();
    return true;"""
GROUPS = {
    PUB: {
        "absolute-final-written-again": ("    if (amend != 0) {", "    if (true) {"),
        # R1 decides under no lock and writes under it: R2 can publish in between (the 7.5.12 interleaving).
        "decision-outside-lock": (SECTION, """    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    Hook::AfterDecision();
    std::scoped_lock lock{mutex};
    write();
    return true;"""),
        "deferred-ignores-rewritten": ("True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))",
                                       "True(query.flags & QueryFlagBits::IsInvalidated)"),
        "deferred-ignores-invalidated": ("True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))",
                                         "True(query.flags & QueryFlagBits::IsRewritten)"),
        "early-entry-not-erased": ("        sub_container.erase(it);\n", ""),
        "early-older-not-marked": ("                old_query->flags |= QueryFlagBits::IsRewritten;\n", ""),
        "early-ignores-map": ("    if (page_it != cached_queries.end()) {", "    if (false && page_it != cached_queries.end()) {"),
        "suppressed-skips-accumulation": ("    streamer.SetAccumulationValue(query.value);\n    if (early) {",
                                          "    if (early) {\n        streamer.SetAccumulationValue(query.value);"),
        "not-final-accumulates": ("""    if (False(query.flags & QueryFlagBits::IsFinalValueSynced)) [[unlikely]] {
        return Outcome::NotFinal;
    }
""", ""),
        "invalidated-writes": ("""    if (True(query.flags & QueryFlagBits::IsInvalidated)) {
        return Outcome::Invalidated;
    }
""", ""),
        "early-path-never-taken": ("    if (early) {\n        PublishEarly", "    if (false) {\n        PublishEarly"),
    },
    BASE: {
        # A load/store pair instead of one RMW loses a bit another thread sets in between.
        "flags-or-not-atomic": ("bits.fetch_or(static_cast<u32>(value), std::memory_order_acq_rel);",
                                "bits.store(bits.load(std::memory_order_relaxed) | static_cast<u32>(value), std::memory_order_relaxed);"),
    },
}
# The fence manager, with the stand-ins of stub/: (header, test file, tag, mutations).
FENCE_TEST = ROOT / "src/tests/video_core/fence_manager_deferred.cpp"
FENCE_REL = "video_core/fence_manager.h"
DEFERRED = """        uncommitted_operations.emplace_back(std::move(func));
        coalesced_pending.store(true, std::memory_order_relaxed);
        coalesced_count.fetch_add(1, std::memory_order_relaxed);
    }

    /// Creates the fence that covers pending coalesced signals, if any."""
IMMEDIATE_COUNT = """        func();
        coalesced_pending.store(true, std::memory_order_relaxed);
        coalesced_count.fetch_add(1, std::memory_order_relaxed);
    }
"""
# The delayed branch of the two coalesced paths (10.129 F1), from the head of the function to its first statement after it.
COALESCED_DECISION = """    void SignalFenceCoalesced(std::function<void()>&& func, bool fences_delayed) {
        if (fences_delayed) {
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium fences line (3.38)
                BackStats::Add(BackStats::shared.coalesced_delayed, 1);
            }
            SignalFence(std::move(func), true);
            return;
        }
"""
DEFERRED_DECISION = """    void SignalFenceCoalescedDeferred(std::function<void()>&& func, bool fences_delayed) {
        if (fences_delayed) {
            SignalFence(std::move(func), true);
            return;
        }
"""
# ReleaseThreadFunc from its pop to the end of its loop (V9.1: where a fence leaves the count).
_fence_text = (ROOT / "src" / FENCE_REL).read_text()
_pop = _fence_text.index("                fences.pop();\n                pending_operations.pop_front();\n")
_end = _fence_text.index("    bool ShouldWait() const")
THREAD_POP = _fence_text[_pop:_end]
FENCE_MUTATIONS = {
    # The sample is queued but nothing makes a fence for it: it is never published.
    "deferred-not-marked-pending": (DEFERRED, DEFERRED.replace("        coalesced_pending.store(true, std::memory_order_relaxed);\n", "")),
    # The operation runs before any fence, as SignalFenceCoalesced does.
    "deferred-runs-now": (DEFERRED, DEFERRED.replace("uncommitted_operations.emplace_back(std::move(func));", "func();")),
    "deferred-count-not-advanced": (DEFERRED, DEFERRED.replace("        coalesced_count.fetch_add(1, std::memory_order_relaxed);\n", "")),
    # With the delayed behaviour the operation must ride a fence of its own.
    "deferred-delayed-not-fenced": ("""        if (fences_delayed) {
            SignalFence(std::move(func), true);
            return;
        }
        uncommitted_operations.emplace_back(std::move(func));""", """        if (((void)fences_delayed, false)) {
            SignalFence(std::move(func), true);
            return;
        }
        uncommitted_operations.emplace_back(std::move(func));"""),
    # docs/critical-path-study.md 10.129 F1: the two coalesced paths act on the decision the rasterizer passed. A mutant never
    # drops the use of a parameter (-Werror in the callers' builds): it is cast to void.
    "f1-coalesced-rereads-settings": (COALESCED_DECISION, COALESCED_DECISION.replace(
        "if (fences_delayed) {", "if (((void)fences_delayed, FencesDelayed())) {")),
    "f1-deferred-rereads-settings": (DEFERRED_DECISION, DEFERRED_DECISION.replace(
        "if (fences_delayed) {", "if (((void)fences_delayed, FencesDelayed())) {")),
    # The delayed branch hands the delay to SignalFence; read again there, a fence the wrapper decided was delayed can run its
    # operation at once when the accuracy changed in between.
    "f1-coalesced-delayed-fence-rereads": (COALESCED_DECISION, COALESCED_DECISION.replace(
        "SignalFence(std::move(func), true);", "SignalFence(std::move(func));")),
    "f1-deferred-delayed-fence-rereads": (DEFERRED_DECISION, DEFERRED_DECISION.replace(
        "SignalFence(std::move(func), true);", "SignalFence(std::move(func));")),
    # docs/critical-path-study.md 10.135 F1-B1: the count of the two coalesced signals is one read-modify-write; as a load and a
    # store two threads lose signals (killed by the sum the parallel case checks).
    "f1b1-coalesced-count-not-atomic": (IMMEDIATE_COUNT, IMMEDIATE_COUNT.replace(
        "coalesced_count.fetch_add(1, std::memory_order_relaxed);",
        "coalesced_count.store(coalesced_count.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);")),
    "f1b1-deferred-count-not-atomic": (DEFERRED, DEFERRED.replace(
        "coalesced_count.fetch_add(1, std::memory_order_relaxed);",
        "coalesced_count.store(coalesced_count.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);")),
    # The immediate signal marks nothing: no fence is made for it (the parallel case checks the mark is on after it ran).
    "f1b1-coalesced-not-marked": (IMMEDIATE_COUNT, IMMEDIATE_COUNT.replace(
        "        coalesced_pending.store(true, std::memory_order_relaxed);\n", "")),
    # docs/speed-round.md V9.1: the count of fences in flight that native_acquire_fences=quiet decides with.
    "in-flight-not-counted": ("        fences_in_flight.fetch_add(1, std::memory_order_relaxed);\n", ""),
    # Counted only with the statistics on, as before V9.1 (the stub's BackStats::Enabled() is false).
    "in-flight-only-with-stats": ("        fences_in_flight.fetch_add(1, std::memory_order_relaxed);\n",
                                  "        if (BackStats::Enabled()) fences_in_flight.fetch_add(1, std::memory_order_relaxed);\n"),
    "in-flight-sync-pop-not-counted": ("            fences_in_flight.fetch_sub(1, std::memory_order_release); // after its downloads and operations\n", ""),
    "in-flight-thread-pop-not-counted": ("            fences_in_flight.fetch_sub(1, std::memory_order_release);\n        }\n    }\n\n    bool ShouldWait",
                                         "        }\n    }\n\n    bool ShouldWait"),
    # The fencing thread drops the fence from the count when it pops it, before its operations ran.
    "in-flight-thread-leaves-at-pop": (THREAD_POP, THREAD_POP.replace(
        "                pending_operations.pop_front();\n",
        "                pending_operations.pop_front();\n                fences_in_flight.fetch_sub(1, std::memory_order_release);\n").replace(
        "            fences_in_flight.fetch_sub(1, std::memory_order_release);\n        }\n", "        }\n")),
    # QC-1 (docs/draw-path-plan.md 32.96 item 1): the operation lists are recycled through a bounded pool.
    "qc1-never-recycled": ("        if (list.capacity() == 0 || list.capacity() > kMaxRetainedCapacity || num_spare_operations >= kMaxSpareLists) {\n            return;",
                           "        if (true) {\n            return;"),
    "qc1-never-pulled": ("        if (num_spare_operations != 0) {", "        if (false) {"),
    "qc1-pool-over-cap": ("static constexpr size_t kMaxSpareLists = 16;", "static constexpr size_t kMaxSpareLists = 32;"),
    "qc1-burst-retained": ("list.capacity() > kMaxRetainedCapacity || num_spare_operations >= kMaxSpareLists", "num_spare_operations >= kMaxSpareLists"),
    "qc1-cap-off-by-one": ("static constexpr size_t kMaxSpareLists = 16;", "static constexpr size_t kMaxSpareLists = 17;"),
    "qc1-thread-list-not-cleared": ("            current_operations.clear(); // the callables die here, outside `guard`\n", ""),
    "qc1-sync-list-not-cleared": ("            operations.clear();\n            RecycleOperations(std::move(operations));", "            RecycleOperations(std::move(operations));"),
    "qc1-pulled-list-not-taken": ("        TakeSpareOperations();", "        uncommitted_operations.clear();"),
    # BC4-B5 (32.111): the take constructs no list under `guard` (MSVC debug proxies), in the hot path or the cold one.
    "bc4b5-hot-take-by-exchange": ("            uncommitted_operations.swap(spare_operations[--num_spare_operations]);",
                                   "            uncommitted_operations = std::exchange(spare_operations[--num_spare_operations], OperationList{});"),
    "bc4b5-cold-take-fresh-list": ("        uncommitted_operations.clear(); // moved from", "        uncommitted_operations = OperationList{}; // moved from"),
    "qc1-cold-reserve-propagates": ("                // The next append can grow the list on demand.", "                throw;"),
    "qc1-recycle-allocates": ("        spare_operations[num_spare_operations++] = std::move(list);",
                             "        std::vector<OperationList> staged;\n        staged.push_back(std::move(list));\n"
                             "        spare_operations[num_spare_operations++] = std::move(staged.back());"),
    # BC3-B7 (32.104): the texture download delivered at a fence is told to the buffer cache.
    "bc3-fence-texture-write-not-noted": ("                buffer_cache.NoteGuestWrite(addr, size);\n", ""),
    "bc3-fence-texture-write-wrong-extent": ("                buffer_cache.NoteGuestWrite(addr, size);", "                buffer_cache.NoteGuestWrite(addr, size + 1);"),
    "in-flight-not-read": (".fences_in_flight = fences_in_flight.load(std::memory_order_acquire) != 0,", ".fences_in_flight = false,"),
}
# docs/critical-path-study.md 10.135 F1-B2: the QMD release that adds (src/video_core/engines/kepler_compute.cpp). The test
# reads the source of the lambda (no harness compiles the file), so a mutation is a mutated COPY the test is pointed to
# through VIBEDEN_KEPLER_COMPUTE_SOURCE; the header is the real one.
KEPLER_REL = "video_core/engines/kepler_compute.cpp"
KEPLER_GUARD = "VideoCommon::RenderPages::NoteStreamWrite(&memory_manager, address, sizeof(u32));\n"
KEPLER_UNBOUND = ("                        " + KEPLER_GUARD +
                  "                        // The generation around both translations (the write's and ours): the word published is the\n"
                  "                        // word written, or nothing is published (a remap in between).\n"
                  "                        const u64 generation = memory_manager.CommandMapGeneration();\n"
                  "                        const u32 value = memory_manager.Read<u32>(address) + payload;\n")
KEPLER_BOUND = ("                            " + KEPLER_GUARD +
                "                            const u32 bound_value = memory_manager.AddU32AtDevice(target.device, payload);\n")
KEPLER_MUTATIONS = {
    # The unbound form guards where it did before F1-B2: after the read, which sums over the value from before the render.
    "f1b2-unbound-guard-after-read": (KEPLER_UNBOUND, KEPLER_UNBOUND.replace("                        " + KEPLER_GUARD, "").replace(
        "payload;\n", "payload;\n                        " + KEPLER_GUARD)),
    "f1b2-unbound-guard-removed": (KEPLER_UNBOUND, KEPLER_UNBOUND.replace("                        " + KEPLER_GUARD, "")),
    "f1b2-bound-guard-after-add": (KEPLER_BOUND, "                            const u32 bound_value = memory_manager.AddU32AtDevice(target.device, payload);\n"
                                                 "                            " + KEPLER_GUARD),
}


def kepler_mutants(names):
    """Builds the F1-B2 case against the real fence_manager.h and each mutated copy of kepler_compute.cpp."""
    out = OUT / "kepler"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    warnings = ["-Wall", "-Wextra", "-Wno-unused-parameter"]
    try:
        protocol = header_mutants.run_controls(out / "executor-controls", dict(os.environ))
        header_text = (ROOT / "src" / FENCE_REL).read_text()
        source = (ROOT / "src" / KEPLER_REL).read_text()

        def run(directory):
            binary = header_mutants.build(ROOT, FENCE_TEST, FENCE_REL, directory, header_text, warnings, [HERE / "stub"], ["-O2"])
            return header_mutants.exercise(binary, directory, protocol, "[f1b2]")

        os.environ.pop("VIBEDEN_KEPLER_COMPUTE_SOURCE", None)
        total, killed = run(out / "control")
        print(f"== kepler control (no mutation): {len(killed)}/{total} cases failed", flush=True)
        if killed or total == 0:
            raise header_mutants.ExecutorError(f"kepler control: {len(killed)}/{total} failed")
        done = 0
        for name, (old, new) in KEPLER_MUTATIONS.items():
            if names and name not in names:
                continue
            if source.count(old) != 1:
                raise header_mutants.ExecutorError(f"{name}: pattern found {source.count(old)} times")
            directory = out / name
            directory.mkdir(parents=True)
            (directory / "kepler_compute.cpp").write_text(source.replace(old, new))
            os.environ["VIBEDEN_KEPLER_COMPUTE_SOURCE"] = str(directory / "kepler_compute.cpp")
            try:
                total, killed = run(directory)
            finally:
                os.environ.pop("VIBEDEN_KEPLER_COMPUTE_SOURCE", None)
            print(f"== {name}: {len(killed)}/{total} cases killed it (each alone)", flush=True)
            for case in killed:
                print(f"   FAIL  {case}", flush=True)
            if not killed:
                print(f"SURVIVED: {name}", file=sys.stderr, flush=True)
                return 1
            done += 1
        print(f"F1-B2 kepler_compute.cpp: {done} applied, compiled and killed", flush=True)
        return 0
    except (header_mutants.ExecutorError, subprocess.CalledProcessError) as error:
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        return 2


if __name__ == "__main__":
    names = set(sys.argv[1:])
    shutdown = {"shutdown-stop-outside-guard": ("        std::scoped_lock lock{guard};", "        /* stop outside guard */")}
    known = {m for g in GROUPS.values() for m in g} | set(FENCE_MUTATIONS) | set(shutdown) | set(KEPLER_MUTATIONS)
    if names - known:
        print(f"EXECUTOR ERROR: unknown: {names - known}", file=sys.stderr)
        raise SystemExit(2)
    if not names or names & set(KEPLER_MUTATIONS):
        code = kepler_mutants(names)
        if code:
            raise SystemExit(code)
    sel_shutdown = [m for m in shutdown if not names or m in names]
    if sel_shutdown:
        code = header_mutants.main(ROOT, ROOT / "src/video_core/fence_shutdown.h",
                                   "video_core/fence_shutdown.h", ROOT / "src/tests/video_core/fence_shutdown.cpp",
                                   "[fence-shutdown]", shutdown, OUT / "shutdown", "fence shutdown", sel_shutdown,
                                   warnings=["-Wall", "-Wextra", "-Wno-unused-parameter"], compile_args=["-O2"])
        if code:
            raise SystemExit(code)
    sel = [m for m in FENCE_MUTATIONS if not names or m in names]
    if sel:
        code = header_mutants.main(ROOT, ROOT / "src" / FENCE_REL, FENCE_REL, FENCE_TEST, "[fence-deferred]", FENCE_MUTATIONS,
                                   OUT / "fence_manager", "7.5.11 fence_manager.h", sel,
                                   warnings=["-Wall", "-Wextra", "-Wno-unused-parameter"], compile_args=["-O2"],
                                   extra_includes=[HERE / "stub"])
        if code:
            raise SystemExit(code)
    for rel, mutations in GROUPS.items():
        sel = [m for m in mutations if not names or m in names]
        if not sel:
            continue
        code = header_mutants.main(ROOT, ROOT / "src" / rel, rel, TEST, "[query-publication]", mutations,
                                   OUT / Path(rel).stem, "7.5.13 " + Path(rel).name, sel,
                                   warnings=["-Wall", "-Wextra", "-Wno-unused-parameter"], compile_args=["-O2"])
        if code:
            raise SystemExit(code)
