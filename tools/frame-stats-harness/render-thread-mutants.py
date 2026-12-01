# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 29 (PD-2 E2, policy render_thread): the render thread's ring and hop.

Mutates a COPY of src/video_core/render_thread.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/render_thread.cpp against it and runs every [render-thread] case alone through the
shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: a lend that does not park (the lent code would outlive the caller's stack: undefined behaviour, not a
failed check) and a release-only wake handshake (it hangs, which the executor does not count as a kill); the first is
shown by the exclusion stress case under ThreadSanitizer (frame-stats run.sh), the second by its sleeping round."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RENDER_THREAD_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "render-thread-mutants"))
HEADER = ROOT / "src/video_core/render_thread.h"
TEST = ROOT / "src/tests/video_core/render_thread.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # PD2-E5-D1: E's sleep ticks.
    "d1-sleep-not-added": ("                if (slept != 0) {\n                    Detail::Add(counters.e_sleep_ticks, slept);\n                }\n", ""),
    "d1-sleep-not-returned": ("                return slept;\n            }\n            if (round < spins)", "                return 0;\n            }\n            if (round < spins)"),
    "d1-sleep-start-after": ("                    const std::uint64_t start = clock();\n                    e_wake.wait(seen, std::memory_order_seq_cst);\n                    const std::uint64_t end = clock();",
                             "                    e_wake.wait(seen, std::memory_order_seq_cst);\n                    const std::uint64_t start = clock();\n                    const std::uint64_t end = clock();"),
    "d1-slept-wait-uncounted": ("        Detail::Add(counters.catch_up_waits, 1);\n        return {true, Park(number)};",
                                "        return {true, Park(number)};"),
    # DC3-F1 (docs/critical-path-study.md 10.171 item 3): whether E waited, for the posted dispatch's slot waits.
    "f1-timed-waited-when-played": ("            return {};\n        }\n        Detail::Add(counters.catch_up_waits, 1);\n        return {true",
                                    "            return {true, 0};\n        }\n        Detail::Add(counters.catch_up_waits, 1);\n        return {true"),
    "f1-timed-never-waited": ("        return {true, Park(number)};", "        return {false, Park(number)};"),
    "d1-take-keeps": ("s.e_sleep_ticks = take(e_sleep_ticks);", "s.e_sleep_ticks = e_sleep_ticks.load(std::memory_order_relaxed);"),
    "d1-line-ms-wrong": ("static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds", "static_cast<double>(ticks) / ticks_per_us / seconds"),
    # The ring.
    "ring-full-unchecked": ("if (at - head.load(std::memory_order_acquire) == Capacity) {",
                            "if (at - head.load(std::memory_order_acquire) == Capacity + 1) {"),
    "ring-size-counts-one-more": ("return tail.load(std::memory_order_relaxed) - head.load(std::memory_order_acquire);",
                                  "return tail.load(std::memory_order_relaxed) - head.load(std::memory_order_acquire) + 1;"),
    # The hop.
    "in-place-not-counted": ("            Detail::Add(counters.in_place, 1);\n            function(argument);\n            return;\n",
                             "            function(argument);\n            return;\n"),
    "stop-drops-pending": ("            if (!ring.TryPop(packet)) {\n                if (stopping.load(std::memory_order_seq_cst) && !ring.HasPacket()) {",
                           "            if (stopping.load(std::memory_order_seq_cst) || !ring.TryPop(packet)) {\n                if (stopping.load(std::memory_order_seq_cst)) {"),
    "hop-in-lost": ("Detail::Add(counters.hop_in, start > packet.posted ? start - packet.posted : 0);", "(void)packet.posted;"),
    "rethrow-dropped": ("std::rethrow_exception(std::exchange(kept_error, nullptr));", "kept_error = nullptr;"),
    "second-error-overwrites": ("                if (kept_error == nullptr) {\n                    kept_error = std::current_exception();",
                                "                if (true) {\n                    kept_error = std::current_exception();"),
    # The owner checks.
    "owner-on-r-unchecked": ("            if (!lent_playing) {\n                Detail::Add(counters.owner_on_r, 1);",
                             "            if (false && !lent_playing) {\n                Detail::Add(counters.owner_on_r, 1);"),
    "owner-lender-as-third": ("Detail::Add(on_e ? counters.owner_on_e : counters.owner_third, 1);",
                              "Detail::Add(on_e ? counters.owner_third : counters.owner_on_e, 1);"),
    "playing-not-marked": ("playing.store(packet.number, std::memory_order_relaxed);",
                           "playing.store(0 * packet.number, std::memory_order_relaxed);"),
    # The lent identity.
    "identity-not-applied-on-r": ("                own.Capture();\n                h.carried.Apply();\n", "                own.Capture();\n"),
    "identity-not-back-to-e": ("                        h.carried.Capture();\n                        own.Apply();",
                               "                        own.Apply();"),
    "identity-r-not-restored": ("                        h.carried.Capture();\n                        own.Apply();",
                                "                        h.carried.Capture();"),
    # The counters and the line.
    "high-water-not-kept": ("while (size > seen && !counters.high_water", "while (size < seen && !counters.high_water"),
    "hop-out-lost": ("Detail::Add(counters.hop_out, now > end ? now - end : 0);", "(void)now; (void)end;"),
    "take-keeps-lent": ("s.lent = take(lent);", "s.lent = lent.load(std::memory_order_relaxed);"),
    "take-resets-owner-totals": ("s.owner_third = owner_third.load(std::memory_order_relaxed);", "s.owner_third = take(owner_third);"),
    # E3: the catch-up, the full ring and the lender identity.
    "ring-full-not-counted": ("            Detail::Add(counters.ring_full, 1);\n", ""),
    "wait-played-no-park": ("        Detail::Add(counters.catch_up_waits, 1);\n        Park(number);\n",
                            "        Detail::Add(counters.catch_up_waits, 1);\n"),
    "catch-up-not-counted": ("        Detail::Add(counters.catch_up_waits, 1);\n        Park(number);\n", "        Park(number);\n"),
    "caught-up-off-by-one": ("return played.load(std::memory_order_acquire) >= next_number;",
                             "return played.load(std::memory_order_acquire) > next_number;"),
    # PD2-E4-B1: the shared guard.
    "shared-guard-no-lock": ("return shared ? std::unique_lock<std::mutex>{mutex} : std::unique_lock<std::mutex>{};",
                             "return std::unique_lock<std::mutex>{};"),
    # PD2-E4-B2: one server at a time.
    "server-not-exclusive": ("            if (busy.exchange(true, std::memory_order_seq_cst)) {", "            if (false) {"),
    "server-no-recheck": ("            if (!pending()) {\n                return;\n            }", "            if (true || !pending()) {\n                return;\n            }"),
    # PD2-E4-B3: the submit gate.
    "gate-submit-ignores-preparing": ("        submitting.store(true, std::memory_order_seq_cst);\n        if (preparing.load(std::memory_order_seq_cst)) {",
                                      "        submitting.store(true, std::memory_order_seq_cst);\n        if (false && preparing.load(std::memory_order_seq_cst)) {"),
    "gate-prepare-ignores-submit": ("        while (submitting.load(std::memory_order_seq_cst)) {", "        while (false && submitting.load(std::memory_order_seq_cst)) {"),
    # PD2-E4-B3 (second round): the capped completion.
    "capped-ignores-cap": ("        if (c == 0 || !complete(c)) {\n            return false;", "        if (!complete(tick)) {\n            return false;"),
    "capped-cap-not-complete": ("        if (c == 0 || !complete(c)) {", "        if (c == 0) {"),
    "capped-unstamped-not-free": ("        if (tick == 0) {", "        if (false) {"),
    "capped-moves-back": ("        if (current > newest) {\n            const std::uint64_t n", "        if (current != newest) {\n            const std::uint64_t n"),
    # PD2-E4-B2 (third round): the lock marker.
    "lock-mark-not-counted": ("        ++depth;\n", ""),
    "front-not-marked": ("inline void MarkFrontThread() noexcept {\n    front_thread = true;", "inline void MarkFrontThread() noexcept {\n    front_thread = false;"),
    # render_thread=on: the third-thread check names a thread that is neither E nor R, once E is known, R playing or not.
    "third-includes-lender": ("        if (OnRender() || lender.load(std::memory_order_acquire) == 0 || OnLender()) {",
                              "        if (OnRender() || lender.load(std::memory_order_acquire) == 0) {"),
    "third-only-while-playing": ("        if (OnRender() || lender.load(std::memory_order_acquire) == 0 || OnLender()) {",
                                 "        if (OnRender() || OnLender() || playing.load(std::memory_order_relaxed) == 0) {"),
    "third-without-lender": ("        if (OnRender() || lender.load(std::memory_order_acquire) == 0 || OnLender()) {",
                             "        if (OnRender() || OnLender()) {"),
    # E is the thread that runs the methods: known from the bind, before its first lend or post, and moved when the split
    # starts or stops with the channel unchanged (the old thread is no longer E).
    "adopt-noop": ("        lender.store(Detail::ThreadToken(), std::memory_order_release);\n", ""),
    "adopt-keeps-first": ("        lender.store(Detail::ThreadToken(), std::memory_order_release);\n",
                          "        if (lender.load(std::memory_order_relaxed) == 0) lender.store(Detail::ThreadToken(), std::memory_order_release);\n"),
    "lender-any-thread": ("        return lender.load(std::memory_order_acquire) == Detail::ThreadToken();",
                          "        return lender.load(std::memory_order_acquire) != 0;"),
    "lend-no-adopt": ("            return;\n        }\n        if (!OnLender()) [[unlikely]] {\n            AdoptLender();\n        }\n        const std::uint64_t number = Push",
                      "            return;\n        }\n        const std::uint64_t number = Push"),
    "take-draw-thread-noop": ("        function(hook.context.load(std::memory_order_relaxed));\n", "        (void)function;\n"),
    # Startup under render_thread=on: unarmed completion is the device's; Arm publishes.
    "unarmed-capped": ("        if (Cap() == 0) {\n            // Not armed", "        if (false) {\n            // Not armed"),
    # The cap history (smallest cap above a stamp, the completion mark).
    "cap-above-newest": ("            if (value > tick) {\n                return value;", "            if (value > tick && i + 1 == n) {\n                return value;"),
    "cap-above-at-stamp": ("            if (value > tick) {\n                return value;", "            if (value >= tick) {\n                return value;"),
    "mark-too-loose": ("        if (tick < complete_mark.load(std::memory_order_acquire)) {", "        if (tick <= complete_mark.load(std::memory_order_acquire)) {"),
    "mark-not-raised": ("        NoteComplete(c);\n        return true;", "        return true;"),
    "wait-target-newest": ("        return CapAbove(tick);\n    }", "        return CapAbove(tick) != 0 ? Cap() : 0;\n    }"),
    "history-overflow-index": ("        const std::uint64_t first = n > kHistory ? n - kHistory : 0;", "        const std::uint64_t first = 0;"),
    "advance-arms": ("        if (Cap() != 0) {\n            Publish(current);", "        if (true) {\n            Publish(current);"),
    "arm-no-publish": ("    void Arm(std::uint64_t current) {\n        Publish(current);", "    void Arm(std::uint64_t current) {\n        (void)current;"),
    # PD2-E4-B3 (fourth round): R's cap only after the replay or in a lent body.
    "cap-before-replay": ("        return playing && replay_done && nothing_posted_after;", "        return playing && nothing_posted_after;"),
    "cap-lent-not-restored": ("        ~LentBody() {\n            lent = before;", "        ~LentBody() {\n            (void)before;"),
    "cap-ignores-preparing": ("        if (preparing) {\n            return false;\n        }\n        if (lent) {",
                              "        if (preparing && !lent && !playing) {\n            return false;\n        }\n        if (lent) {"),
    # E4e: the front's drain.
    # The wait loop lives in WaitForPlayed since the guest write mark (WaitForAllPosted calls it). `now != 0` keeps the
    # front-catch-up case (target 1, played 0, waits for FrontWaiters() != 0) from hanging when the wait ends at once.
    "wait-all-posted-early": ("            if (now >= target) {\n                Common::ThreadBudget::SpinEnd(spin);", "            if (now + 1 >= target && now != 0) {\n                Common::ThreadBudget::SpinEnd(spin);"),
    "posted-not-published": ("        posted_published.store(number, std::memory_order_release);\n", ""),
    # PD2-E4-B8: front full-drain interval in CheckThirdThread.
    "front-drain-enter-noop": ("inline void EnterFrontDrain() noexcept {\n    front_drained = true;",
                               "inline void EnterFrontDrain() noexcept {\n    front_drained = false;"),
    "front-drain-leave-noop": ("inline void LeaveFrontDrain() noexcept {\n    front_drained = false;",
                               "inline void LeaveFrontDrain() noexcept {\n    (void)front_drained;"),
    "front-drain-ignores-front-mark": ("    return front_thread && front_drained;",
                                       "    return front_drained;"),
    "front-drain-ignores-drained-flag": ("    return front_thread && front_drained;",
                                         "    return front_thread;"),
    "front-drain-ignores-r-behind": ("            if (done >= posted && playing.load(std::memory_order_relaxed) == 0) {",
                                     "            (void)done; (void)posted; if (true) {"),
    "line-hop-out-as-hop-in": ("\", R end to E resumed \" + timed(us_per_lent(s.hop_out))", "\", R end to E resumed \" + timed(us_per_lent(s.hop_in))"),
    # PD2-E5-S1: RouteStagingRequest and SharedGuard::OnStreamOwner.
    "s1-route-ignores-owner": ("    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {",
                               "    (void)shared;\n    (void)on_stream_owner;\n    if (!deferred && is_upload && size <= region_size) {"),
    "s1-route-allows-deferred": ("    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {",
                                 "    (void)deferred;\n    if (is_upload && size <= region_size && (!shared || on_stream_owner)) {"),
    "s1-route-allows-non-upload": ("    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {",
                                   "    (void)is_upload;\n    if (!deferred && size <= region_size && (!shared || on_stream_owner)) {"),
    "s1-route-allows-oversized": ("    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {",
                                  "    (void)size;\n    (void)region_size;\n    if (!deferred && is_upload && (!shared || on_stream_owner)) {"),
    "s1-route-strict-lt-region": ("    if (!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)) {",
                                  "    if (!deferred && is_upload && size < region_size && (!shared || on_stream_owner)) {"),
    "s1-guard-owner-always-true": ("        return !shared || (is_stream_owner != nullptr && is_stream_owner(owner_context));",
                                   "        return true;"),
    "s1-guard-owner-ignores-unshared": ("        return !shared || (is_stream_owner != nullptr && is_stream_owner(owner_context));",
                                        "        return is_stream_owner != nullptr && is_stream_owner(owner_context);"),
    # docs/critical-path-study.md 10.129 N1: the list cut's wait for R (PlanCutRenderWait).
    "n1-mark-ignored": ("    const std::uint64_t until = played >= mark ? 0 : mark;",
                        "    const std::uint64_t until = played >= mark ? 0 : played * 0;"),
    "n1-mark-strict": ("    const std::uint64_t until = played >= mark ? 0 : mark;",
                       "    const std::uint64_t until = played > mark ? 0 : mark;"),
    "n1-all-not-everything": ("        return {0, true, false};", "        return {0, false, false};"),
    "n1-verify-no-compare": ("    return {until, false, mode == CutRenderWait::Verify};", "    return {until, false, false};"),
    # N1: the mark, the wait up to it and the hook's request.
    "n1-mark-shrinks": ("        if (number > guest_write_mark.load(std::memory_order_relaxed)) {", "        if (true) {"),
    "n1-carried-not-asked": ("                front_asks_carried.store(true, std::memory_order_release);\n                ask.active = true;",
                             "                ask.active = true;"),
    "n1-target-unclamped": ("    const std::uint64_t target = (std::min)(mark, channel.PostedPublished());",
                            "    const std::uint64_t target = (std::max)(mark, channel.PostedPublished());"),
    "n1-wait-past-mark": ("    waited = channel.WaitForPlayed(target) || waited;",
                          "    waited = channel.WaitForPlayed((std::max)(target, channel.PostedPublished())) || waited;"),
    "n1-not-behind": ("    request.behind = pending_carried.load(std::memory_order_acquire) || channel.Played() < channel.PostedPublished();",
                      "    request.behind = pending_carried.load(std::memory_order_acquire) || channel.Played() < channel.Played();"),
    "n1-all-skips-everything": ("    if (plan.everything) {\n        request.behind = false;", "    if (false) {\n        request.behind = false;"),
    "n1-request-not-set": ("    cut_request = &request;\n    return WaitForRenderAtDrain();", "    (void)request;\n    return WaitForRenderAtDrain();"),
    "n1-request-kept": ("            cut_request = nullptr;\n", "            (void)0;\n"),
    # N1: the list cut part of the line.
    "n1-line-all-printed": ("    if (mode == CutRenderWait::All) {\n        return {};\n    }\n    const auto per_s",
                            "    if (false) {\n        return {};\n    }\n    const auto per_s"),
    "n1-take-keeps-disagree": ("        s.disagree = take(disagree);\n        return s;\n    }\n};\ninline CutWaitCounters",
                               "        s.disagree = disagree.load(std::memory_order_relaxed);\n        return s;\n    }\n};\ninline CutWaitCounters"),
    "n1-line-disagree-as-compared": ("\", disagree \" + per_s(s.disagree) + \" (must be 0)\";\n    }\n    return line;\n}\n\n/// N1: a list cut's request",
                                     "\", disagree \" + per_s(s.compared) + \" (must be 0)\";\n    }\n    return line;\n}\n\n/// N1: a list cut's request"),
    # docs/critical-path-study.md 10.129 N2: the cut's target (PlanCutTarget) and which entries are writers
    # (CutWriterEntry). "A register write counted as a writer" stays out: it is equivalent in effect (the cut only waits
    # longer, as sync does; what the front reads is the same).
    "n2-min-as-max": ("    const std::uint64_t writer = (std::min)(write_position, last_writer);",
                      "    const std::uint64_t writer = (std::max)(write_position, last_writer);"),
    "n2-previous-lowered": ("    return (std::max)(previous, writer);", "    return writer + previous * 0;"),
    "n2-writer-as-sync": ("    if (mode != CutTarget::Writer) {\n        return write_position;",
                          "    if (mode != CutTarget::Verify) {\n        return write_position;"),
    "n2-other-engine-not-counted": ("    if (other_engine) {\n        return true;\n    }\n    return kind",
                                    "    if (other_engine && false) {\n        return true;\n    }\n    return kind"),
    "n2-call-not-counted": ("    case CutRingEntry::Call:\n        return true;", "    case CutRingEntry::Call:\n        return false;"),
    "n2-3d-macro-write-pure": ("    return kind != CutRingEntry::Method || executable;", "    return executable;"),
    # N2: the list cut target line.
    "n2-line-sync-printed": ("    if (mode == CutTarget::Sync) {\n        return {};\n    }\n    const auto per_s",
                             "    if (false) {\n        return {};\n    }\n    const auto per_s"),
    "n2-take-keeps-disagree": ("        s.disagree = take(disagree);\n        return s;\n    }\n};\ninline CutTargetCounters",
                               "        s.disagree = disagree.load(std::memory_order_relaxed);\n        return s;\n    }\n};\ninline CutTargetCounters"),
    "n2-line-disagree-as-compared": ("\", disagree \" + per_s(s.disagree) + \" (must be 0)\";\n    }\n    return line;\n}\n\n/// The thread-local",
                                     "\", disagree \" + per_s(s.compared) + \" (must be 0)\";\n    }\n    return line;\n}\n\n/// The thread-local"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/render_thread.h", TEST, "[render-thread]", MUTATIONS,
                                 OUT, "render-thread mutants", sys.argv[1:]))
