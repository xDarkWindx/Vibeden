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
    "owner-lender-as-third": ("Detail::lender_of == this ? counters.owner_on_e : counters.owner_third",
                              "Detail::lender_of == this ? counters.owner_third : counters.owner_on_e"),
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
    "on-lender-always": ("return Detail::lender_of == this;", "return true;"),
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
    "capped-ignores-cap": ("        return tick < c && complete(c);", "        (void)c; return complete(tick);"),
    "capped-cap-not-complete": ("        return tick < c && complete(c);", "        return tick < c && (complete(c) || true);"),
    "capped-unstamped-not-free": ("        if (tick == 0) {", "        if (false) {"),
    "capped-moves-back": ("while (current > seen && !cap.compare_exchange_weak", "while (current != seen && !cap.compare_exchange_weak"),
    # PD2-E4-B2 (third round): the lock marker.
    "lock-mark-not-counted": ("        ++depth;\n", ""),
    # render_thread=on: the third-thread check names a thread that is neither E nor R, once E is known, R playing or not.
    "third-includes-lender": ("        if (OnRender() || OnLender() || !has_lender.load(std::memory_order_acquire)) {",
                              "        if (OnRender() || !has_lender.load(std::memory_order_acquire)) {"),
    "third-only-while-playing": ("        if (OnRender() || OnLender() || !has_lender.load(std::memory_order_acquire)) {",
                                 "        if (OnRender() || OnLender() || playing.load(std::memory_order_relaxed) == 0) {"),
    "third-without-lender": ("        if (OnRender() || OnLender() || !has_lender.load(std::memory_order_acquire)) {",
                             "        if (OnRender() || OnLender()) {"),
    # E known from the channel bind, before its first lend or post (a Clear right after the bind).
    "adopt-no-identity": ("    void AdoptLender() {\n        Detail::lender_of = this;\n", "    void AdoptLender() {\n"),
    "adopt-not-published": ("        Detail::lender_of = this;\n        has_lender.store(true, std::memory_order_release);\n",
                            "        Detail::lender_of = this;\n"),
    "lend-not-published": ("            return;\n        }\n        Detail::lender_of = this;\n        if (!has_lender.load(std::memory_order_relaxed)) [[unlikely]] {\n            has_lender.store(true, std::memory_order_release);\n",
                           "            return;\n        }\n        Detail::lender_of = this;\n        if (!has_lender.load(std::memory_order_relaxed)) [[unlikely]] {\n"),
    # Startup under render_thread=on: unarmed completion is the device's; Arm publishes.
    "unarmed-capped": ("        if (c == 0) {\n            // Not armed", "        if (false) {\n            // Not armed"),
    "advance-arms": ("        if (Cap() != 0) {\n            Publish(current);", "        if (true) {\n            Publish(current);"),
    "arm-no-publish": ("    void Arm(std::uint64_t current) {\n        Publish(current);", "    void Arm(std::uint64_t current) {\n        (void)current;"),
    # PD2-E4-B3 (fourth round): R's cap only after the replay or in a lent body.
    "cap-before-replay": ("        return playing && replay_done && nothing_posted_after;", "        return playing && nothing_posted_after;"),
    "cap-lent-not-restored": ("        ~LentBody() {\n            lent = before;", "        ~LentBody() {\n            (void)before;"),
    "cap-ignores-preparing": ("        if (preparing) {\n            return false;\n        }\n        if (lent) {",
                              "        if (preparing && !lent && !playing) {\n            return false;\n        }\n        if (lent) {"),
    # E4e: the front's drain.
    "wait-all-posted-early": ("            if (now >= target) {\n                return true;", "            if (now + 1 >= target) {\n                return true;"),
    "posted-not-published": ("        posted_published.store(number, std::memory_order_release);\n", ""),
    "line-hop-out-as-hop-in": ("\", R end to E resumed \" + us_per_lent(s.hop_out)", "\", R end to E resumed \" + us_per_lent(s.hop_in)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/render_thread.h", TEST, "[render-thread]", MUTATIONS,
                                 OUT, "render-thread mutants", sys.argv[1:]))
