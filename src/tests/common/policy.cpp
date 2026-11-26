// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <map>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/policy.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/policy_registry.h"
#include "tests/common/policy_legacy_l4.h"
#include "tests/common/policy_session_peer.h"
#include "video_core/held_write_merge.h"

namespace P = Core::Policy;
namespace M = Common::Policy;

namespace {
using Env = std::map<std::string, std::string>;
auto Reader(const Env& env) {
    return [&env](std::string_view key) -> std::optional<std::string> {
        const auto it = env.find(std::string{key});
        return it == env.end() ? std::nullopt : std::optional{it->second};
    };
}
P::Snapshot Resolve(const Env& env = {}) {
    return P::Resolve(Reader(env));
}
const P::StartSettings settings{"High", "Default", false, "Vulkan"};
// The third policy (docs/gpu-contract-inventory.md 7.10.18) at its default, as every effective line ends.
const std::string contained_text =
    "experimental: mitigation: bytes of a discarded image that the new target does not cover are "
    "not written back; a read of them through the GPU caches or as a command logs an error; "
    "boundary: process)";
// The fourth (docs/ocarina-walk-design.md 9.1, P-1) at its default ends every effective line after the third.
const std::string native_time_text =
    "experimental: new default; A/B against legacy-ticks owed before main; boundary: process)";
// The sixth (docs/native-shader-gaps.md S15.22) at its default ends every effective line.
const std::string barrier_noop_text =
    "experimental: mitigation: programs the token model refuses at a barrier run with BSSY/BSYNC/BREAK as no-ops; lane "
    "reconvergence there is not proven; move the shader disk cache away when changing the mode; boundary: process)";
// The seventh (docs/native-shader-gaps.md S15.21) at its default ends every effective line.
const std::string float_arm_text =
    "experimental: mitigation: if the unproven arm runs, the use samples the other arms' handle instead of what the arm's "
    "bits would name; move the shader disk cache away when changing the mode; boundary: process)";
// The eighth (docs/gpu-contract-inventory.md 7.9.42) and the ninth (docs/native-shader-gaps.md S16.14) at their
// defaults end every effective line.
const std::string form_bits_text =
    "experimental: mitigation: a native instruction with a bit or field its form does not model is lowered as the form "
    "it matches and a warning names it; move the shader disk cache away when changing the mode; boundary: process)";
// The tenth (docs/native-shader-gaps.md S16.37, alias_copy_upload) at its default ends every effective line.
const std::string alias_copy_text = "experimental: new default; A/B against upload owed before main; boundary: process)";
// The eleventh (S16.37, front_instance_loop) at its default ends every effective line.
const std::string instance_loop_text = "experimental: new default; A/B against off owed before main; boundary: process)";
// The fifteenth (docs/speed-round.md V3.1 item 4, vk_pipeline_cache) at its default ends every effective line.
const std::string pipeline_cache_text =
    "experimental: new default: driver on the NVIDIA and AMD proprietary drivers, app on the others; A/B against app owed "
    "before main; boundary: process)";
// The sixteenth (docs/gpu-produced-data-plan.md 15.13, gpu_written_lists): cut (the default from 15.58 to draw-path-plan.md
// 32.215) and indirect (the default since 32.215, which ends every effective line).
const std::string gpu_lists_text =
    "experimental: the default until draw-path-plan.md 32.215; GPU bytes past a binding's mark are not consumed "
    "(counted; exact: EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0); boundary: process)";
const std::string gpu_lists_indirect_text =
    "experimental: default since draw-path-plan.md 32.215, SL-5: cut, with the entries of the kinds it carries not read "
    "back (only the Vulkan backend carries them; elsewhere they fall back to cut, counted); boundary: process)";
// The seventeenth (docs/draw-path-plan.md 11 and 15, held_write_answer) at its default (mirror) is the last on every line.
const std::string held_answer_text =
    "experimental: new default: a held answer comes from a lock-free page bitmap, not from the buffer cache lock; A/B "
    "against lock owed before main; boundary: process)";
const std::string held_answer_default = ", held_write_answer=mirror (origin: default; " + held_answer_text;
// The eighteenth (docs/draw-path-plan.md 14 and 14.4, macro_memory_reads) at its default (snapshot) comes before the last.
// The thirty-first (docs/draw-path-plan.md 27, C-3 relaxed, acquire_answer) at its default (noted, flipped by 30.7) comes
// before the last on every line.
// The forty-fifth (docs/draw-path-plan.md 32.199, inline_upload_runs) at its default (run since 32.215, word before) comes
// before the last (draw_handoff, the forty-fifth before it, is gone: 32.214).
const std::string inline_upload_runs_run_text =
    "experimental: default since draw-path-plan.md 32.215: a compute macro's upload words that follow each other in the "
    "ring are written as one inline upload per 4 KiB page; boundary: process)";
// The forty-sixth (docs/critical-path-study.md 10.3, diag_ceiling) at its default (off) is the last on every line.
const std::string diag_ceiling_default = ", diag_ceiling=off (origin: default; compat; boundary: process)";
const std::string inline_upload_runs_default =
    ", inline_upload_runs=run (origin: default; " + inline_upload_runs_run_text + diag_ceiling_default;
// The forty-fourth (docs/draw-path-plan.md 32.182, native_read_back) at its default (trap-early since 32.215, fence
// before) comes before it.
const std::string native_read_back_early_text =
    "experimental: default since draw-path-plan.md 32.215: as trap-async, the GPU writes over pages read before are "
    "copied back after their dispatch and at frame end (native channels only); boundary: process)";
const std::string native_read_back_default =
    ", native_read_back=trap-early (origin: default; " + native_read_back_early_text + inline_upload_runs_default;
// The forty-third (experiment QR-1, qmd_read) at its default (inline since 32.215, flush before) comes before it.
const std::string qmd_read_inline_text =
    "experimental: default since draw-path-plan.md 32.215, QR-1, exact: the QMD an inline launch has just written is "
    "served from the engine's registers, other QMDs flush as before; boundary: process)";
const std::string qmd_read_default =
    ", qmd_read=inline (origin: default; " + qmd_read_inline_text + native_read_back_default;
// The forty-second (docs/critical-path-study.md 8.6, SL-4, front_release_notes) at its default (all since 32.215, inline
// before) comes before it.
const std::string front_release_notes_all_text =
    "experimental: default since draw-path-plan.md 32.215, SL-4: the front also notes 3D reports, copy semaphores and the "
    "releases of QMDs launched by PCAS signals; boundary: process)";
const std::string front_release_notes_default =
    ", front_release_notes=all (origin: default; " + front_release_notes_all_text + qmd_read_default;
// The forty-first (docs/critical-path-study.md 8.6, SL-3, acquire_equal) at its default (latched since 32.215, drain
// before) comes before it.
const std::string acquire_equal_latched_text =
    "experimental: default since draw-path-plan.md 32.215, SL-3: an equal acquire is not drained for: a suspended one "
    "waits for the latch of the landing write, a fresh one met by the published word and memory goes on; boundary: "
    "process)";
const std::string acquire_equal_default =
    ", acquire_equal=latched (origin: default; " + acquire_equal_latched_text + front_release_notes_default;
// The fortieth (docs/critical-path-study.md 8.6, SL-2, release_landing) at its default (at-once) comes before it.
const std::string release_landing_default =
    ", release_landing=at-once (origin: default; compat; boundary: process)" + acquire_equal_default;
// The thirty-ninth (docs/critical-path-study.md 8.6, SL-1, front_wake) at its default (event since 32.215, sleep before)
// comes before it.
const std::string front_wake_event_text =
    "experimental: default since draw-path-plan.md 32.215, SL-1: the front waits on an event (new command, landed write "
    "on a waited word) and polls in short slices for guest CPU stores; boundary: process)";
const std::string front_wake_default =
    ", front_wake=event (origin: default; " + front_wake_event_text + release_landing_default;
// The thirty-eighth (docs/gpu-contract-inventory.md 7.10.43, VM-1, collector_reach) at its default (skip-free) comes before it.
const std::string collector_reach_skip_free_text =
    "experimental: mitigation: the collector's pass does not spend its cap of images looked at on images it may not "
    "take, and a cap of 4096 images walked bounds its cost; who may be deleted does not change; A/B against legacy owed "
    "before main; boundary: process)";
const std::string collector_reach_default =
    ", collector_reach=skip-free (origin: default; " + collector_reach_skip_free_text + front_wake_default;
// The thirty-seventh (docs/draw-path-plan.md 32.30 item 2, geometry_bind_memo) at its default (on) comes before it.
const std::string geometry_bind_memo_on_text =
    "experimental: new default, exact: a vertex or index binding is kept for the same registers, mapping and buffers, "
    "and a clean range (vertex, index or storage window) is not synchronized again until a CPU bit is set; counted; A/B "
    "against off owed before main; boundary: process)";
const std::string geometry_bind_memo_default =
    ", geometry_bind_memo=on (origin: default; " + geometry_bind_memo_on_text + collector_reach_default;
// The thirty-sixth (docs/draw-path-plan.md 32.30 item 1, uniform_stream_reuse) at its default (off, BC-U1-R) comes before it.
const std::string uniform_stream_reuse_on_text =
    "experimental: exact: a small uniform buffer whose guest bytes equal an earlier stream copy of the same "
    "tick rebinds that copy; counted; A/B against off owed before main; boundary: process)";
const std::string uniform_stream_reuse_default =
    ", uniform_stream_reuse=off (origin: default; compat; boundary: process)" + geometry_bind_memo_default;
// The thirty-fifth (docs/draw-path-plan.md 32.20 item 3, macro_query_reads) at its default (stale since 32.215, exact
// before) comes before it.
const std::string macro_query_reads_stale_text =
    "experimental: default since draw-path-plan.md 32.215, relaxed, declared: a macro's read of a counter report does "
    "not catch the render thread up when only reports touched its page (render_thread=on; inactive otherwise, said in "
    "the log); counted; boundary: process)";
const std::string macro_query_reads_default =
    ", macro_query_reads=stale (origin: default; " + macro_query_reads_stale_text + uniform_stream_reuse_default;
// The thirty-fourth (docs/measurement.md 5, capture_compat) at its default (off) comes before it.
const std::string capture_compat_default =
    ", capture_compat=off (origin: default; compat; boundary: process)" + macro_query_reads_default;
// The thirty-third (docs/draw-path-plan.md 34, gpu_thread_placement) at its default (pin since 32.215, off before) comes
// before it.
const std::string gpu_thread_placement_pin_text =
    "experimental: default since draw-path-plan.md 32.215: the GPU threads get a physical core each and the guest cores "
    "keep off them (Windows; elsewhere nothing is placed, said in the log); boundary: process)";
const std::string gpu_thread_placement_default =
    ", gpu_thread_placement=pin (origin: default; " + gpu_thread_placement_pin_text + capture_compat_default;
// The thirty-second (video_core/ring_publish.h, front_publish) at its default (back-idle, flipped by 30.7) comes before it.
const std::string front_publish_idle_text =
    "experimental: new default: publish once 8 words are held while the back waits for them; A/B against batch owed "
    "before main; boundary: process)";
const std::string front_publish_default =
    ", front_publish=back-idle (origin: default; " + front_publish_idle_text + gpu_thread_placement_default;
const std::string acquire_answer_noted_text =
    "experimental: new default, relaxed, declared: a gequal acquire is answered from the last release sent to its word "
    "or from memory, without the drain; a busy poll drains at most once per 1 ms; counted; A/B against drain owed "
    "before main; boundary: process)";
const std::string acquire_answer_default =
    ", acquire_answer=noted (origin: default; " + acquire_answer_noted_text + front_publish_default;
// The thirtieth (docs/draw-path-plan.md 29, PD-2 E2, render_thread) at its default (on since 32.215, off before) comes
// before it.
const std::string render_thread_on_text =
    "experimental: default since draw-path-plan.md 32.215, relaxed, declared: plain draws posted to the render thread, "
    "the rest lent; reads ahead of the stream counted; Vulkan only (elsewhere it runs as off, said in the log); boundary: "
    "process)";
const std::string render_thread_default =
    ", render_thread=on (origin: default; " + render_thread_on_text + acquire_answer_default;
// The twenty-ninth (docs/draw-path-plan.md 29, buffer_commands) at its default (direct) comes before it.
const std::string buffer_commands_default =
    ", buffer_commands=direct (origin: default; compat; boundary: process)" + render_thread_default;
// The twenty-eighth (video_core/macro_on_back.h, macro_on_back) at its default (on) comes before it.
const std::string macro_on_back_on_text =
    "experimental: new default; A/B against off owed before main; boundary: process)";
const std::string macro_on_back_default =
    ", macro_on_back=on (origin: default; " + macro_on_back_on_text + buffer_commands_default;
// The twenty-seventh (docs/gpu-contract-inventory.md 7.10.37, superseded_targets) at its default (sweep) comes before it.
const std::string superseded_sweep_text =
    "experimental: mitigation: bytes of a superseded render target are not written back; a read of them through the GPU "
    "caches or as a command logs an error; boundary: process)";
const std::string superseded_default =
    ", superseded_targets=sweep (origin: default; " + superseded_sweep_text + macro_on_back_default;
// The twenty-sixth (docs/gpu-produced-data-plan.md 15.59 and 15.65, gpu_list_reads) at its default (auto) comes before it.
const std::string gpu_list_reads_cut_text = "experimental: forces the snapshot at every cut; boundary: process)";
const std::string gpu_list_reads_auto_text =
    "experimental: new default: per cut, rent (read per entry) or buy (the snapshot) by the measured break-even (15.65); "
    "boundary: process)";
const std::string gpu_list_reads_default =
    ", gpu_list_reads=auto (origin: default; " + gpu_list_reads_auto_text + superseded_default;
// The twenty-fifth (docs/draw-path-plan.md 24.3 and 25.1, draw_sides) at its default (split) comes before it.
const std::string draw_sides_split_text = "experimental: new default; A/B against legacy owed before main; boundary: process)";
const std::string draw_sides_default = ", draw_sides=split (origin: default; " + draw_sides_split_text + gpu_list_reads_default;
// The twenty-fourth (docs/draw-path-plan.md 23, ring_shortcuts) at its default (on) comes before it.
const std::string ring_shortcuts_text = "experimental: new default; A/B against off owed before main; boundary: process)";
const std::string ring_shortcuts_default =
    ", ring_shortcuts=on (origin: default; " + ring_shortcuts_text + draw_sides_default;
// The twenty-third (docs/draw-path-plan.md 20.1, quiet_invalidations) at its default (on) comes before it.
const std::string quiet_invalidations_text = "experimental: new default; A/B against off owed before main; boundary: process)";
const std::string quiet_invalidations_default =
    ", quiet_invalidations=on (origin: default; " + quiet_invalidations_text + ring_shortcuts_default;
// The twenty-second (docs/draw-path-plan.md 19.1, guest_counter_read) at its default (plain) comes before it.
const std::string guest_counter_text = "experimental: new default; A/B against fenced owed before main; boundary: process)";
const std::string guest_counter_default =
    ", guest_counter_read=plain (origin: default; " + guest_counter_text + quiet_invalidations_default;
// The twenty-first (docs/draw-path-plan.md 18.2, draw_shortcuts) at its default (on) comes before it; the string runs to the
// end of the line.
const std::string draw_shortcuts_text = "experimental: new default; A/B against off owed before main; boundary: process)";
const std::string draw_shortcuts_default = ", draw_shortcuts=on (origin: default; " + draw_shortcuts_text + guest_counter_default;
// The twentieth (docs/draw-path-plan.md 16.1, diag_skip) at its default (off) comes before it.
const std::string diag_skip_default =
    ", diag_skip=off (origin: default; compat; boundary: process)" + draw_shortcuts_default;
// The nineteenth (docs/unified-memory-plan.md 4, guest_memory_import) at its default (off) comes before it.
const std::string guest_import_default =
    ", guest_memory_import=off (origin: default; compat; boundary: process)" + diag_skip_default;
const std::string guest_import_probe_text =
    "experimental: experiment: diagnostic only; imports the emulated physical memory as a buffer once at start-up to see "
    "whether the driver accepts it, then destroys it; nothing renders from it; boundary: process)";
const std::string diag_skip_draws_text =
    "experimental: experiment: diagnostic only; Draw and DrawIndirect return at entry; the image is wrong on purpose; "
    "boundary: process)";
const std::string macro_reads_verify_text =
    "experimental: experiment: the front decides each macro memory read as snapshot would, but still drains and returns the "
    "drained words; differences are counted; boundary: process)";
const std::string macro_reads_snapshot_text =
    "experimental: new default: a macro memory read is answered without the drain when nothing sent since the last drained "
    "read can have changed it; A/B against drain and verify on the other three games owed before main; boundary: process)";
const std::string macro_reads_default = ", macro_memory_reads=snapshot (origin: default; " + macro_reads_snapshot_text;
const std::string gpu_lists_default = ", gpu_written_lists=indirect (origin: default; " + gpu_lists_indirect_text +
                                      held_answer_default + macro_reads_default + guest_import_default;
const std::string pipeline_cache_default =
    ", vk_pipeline_cache=auto (origin: default; " + pipeline_cache_text + gpu_lists_default;
// The fourteenth (docs/speed-round.md V1.2, native_acquire_fences) at its default (idle since draw-path-plan.md 32.215;
// quiet from 30.7; force from V1.5) comes before it.
const std::string acquire_fences_text =
    "experimental: default since draw-path-plan.md 32.215: in effect only on native channels with native_read_back other "
    "than fence (read traps deliver GPU-written data); elsewhere in effect as quiet, as without traps the data arrives "
    "late (Ocarina: the brightness varies); boundary: process)";
// V9.1: the mode quiet.
const std::string acquire_fences_quiet_text =
    "experimental: mitigation: no forced fence wait at an unmet acquire when no fence work is pending (nothing to "
    "deliver); the default until draw-path-plan.md 32.215, and what idle is in effect as where read traps do not arm; "
    "boundary: process)";
// The default since draw-path-plan.md 32.215, as it is said in the effective line.
const std::string acquire_fences_default =
    ", native_acquire_fences=idle (origin: default; " + acquire_fences_text + pipeline_cache_default;
// The thirteenth (S16.44, compute_write_order) at its default comes before it.
const std::string compute_order_text = "experimental: new default; A/B against legacy owed before main; boundary: process)";
const std::string compute_order_default =
    ", compute_write_order=barrier (origin: default; " + compute_order_text + acquire_fences_default;
// The twelfth (S16.37, buffer_table_depth_compare) at its default comes before it.
const std::string depth_compare_default =
    ", buffer_table_depth_compare=bind (origin: default; compat; boundary: process)" + compute_order_default;
const std::string depth_compare_text =
    "experimental: bisection: depth-compare descriptors of buffer-backed texture tables sample the null view; boundary: "
    "process)";
const std::string instance_loop_default =
    ", front_instance_loop=on (origin: default; " + instance_loop_text + depth_compare_default;
const std::string alias_copy_default = ", alias_copy_upload=skip (origin: default; " + alias_copy_text + instance_loop_default;
const std::string form_bits_default = ", native_form_bits=warn (origin: default; " + form_bits_text + alias_copy_default;
const std::string table_pointers_text =
    "experimental: new default; A/B against off owed before main; move the shader disk cache away when changing the "
    "mode; boundary: process)";
const std::string table_pointers_default =
    ", native_table_pointers=bind (origin: default; " + table_pointers_text + form_bits_default;
const std::string float_arm_default =
    ", texture_handle_float_arm=accept (origin: default; " + float_arm_text + table_pointers_default;
const std::string barrier_noop_default = ", barrier_noop_fallback=on (origin: default; " + barrier_noop_text + float_arm_default;
// The fifth (docs/native-shader-gaps.md S13.47) at its default ends every effective line after the fourth.
const std::string depth_on_color_default =
    ", buffer_table_depth_on_color=null (origin: default; compat; boundary: process)" + barrier_noop_default;
const std::string depth_on_color_text =
    "experimental: mitigation: a depth-compare descriptor samples a colour view, undefined by Vulkan (VUID 06479); the "
    "exact comparison would be in the shader; boundary: process)";
const std::string native_time_default =
    ", native_gpu_time=nanoseconds (origin: default; " + native_time_text + depth_on_color_default;
const std::string contained_default =
    ", contained_images=discard (origin: default; " + contained_text + native_time_default;
const std::string effective_default =
    "[Policy] effective: held_write_grain=grain-4 (origin: default; experimental: mitigation: G "
    "below 4 B or misaligned remains; boundary: process), held_write_merge=on (origin: default; "
    "compat; boundary: process)" +
    contained_default;
const std::string settings_default =
    "[Policy] settings at start: gpu_accuracy=High, dma_accuracy=Default, "
    "disable_buffer_reorder=false, renderer_backend=Vulkan; the split and the accuracy level can "
    "change while the game runs";

void Reject(std::string raw, std::string_view reason) {
    const auto s = Resolve({{"EDEN_POLICY", raw}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
    CHECK(s.held_write_merge);
    REQUIRE(s.resolution.problems.size() == 1);
    const auto& error = s.resolution.problems.front();
    CHECK(error.level == M::Level::Error);
    CHECK(error.text.find("EDEN_POLICY='" + raw + "'") != std::string::npos);
    CHECK(error.text.find(reason) != std::string::npos);
    CHECK(error.text.find("accepted:") != std::string::npos);
    CHECK(error.text.ends_with("EDEN_POLICY NOT applied"));
}

void SetEnv(const char* name, const char* value) {
#ifdef _WIN32
    REQUIRE(_putenv_s(name, value) == 0);
#else
    REQUIRE(setenv(name, value, 1) == 0);
#endif
}
} // namespace

TEST_CASE("policy: defaults and production metadata", "[policy-pure]") {
    const auto s = Resolve();
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Default);
    CHECK(s.held_write_merge);
    CHECK(s.resolution.problems.empty());
    for (const auto& entry : P::kEntries) {
        CHECK(entry.boundary == M::Boundary::Process);
        CHECK(entry.requirements.empty());
    }
    CHECK(M::ValidateRegistry(P::kEntries).empty());
}

TEST_CASE("policy: grain aliases select both implemented modes", "[policy-pure]") {
    for (const auto* raw : {"4", "64"}) {
        const auto s = Resolve({{"EDEN_DIRTY_GRAIN", raw}});
        CHECK(Core::DirtyGrainBytes(s.held_write_grain.grain) == std::stoul(raw));
        CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Alias);
        CHECK(s.resolution.problems.empty());
    }
}

TEST_CASE("policy: merge aliases are exact 0 and 1", "[policy-pure]") {
    for (const auto* raw : {"0", "1"}) {
        const auto s = Resolve({{"EDEN_HELD_WRITE_MERGE", raw}});
        CHECK(s.held_write_merge == (raw[0] == '1'));
        CHECK(P::Sel(s.resolution, "held_write_merge").origin == M::Origin::Alias);
        CHECK(s.resolution.problems.empty());
    }
}

TEST_CASE("policy: transaction selects typed grain and merge", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_POLICY", "held_write_grain=legacy-64,held_write_merge=off"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Policy);
    CHECK_FALSE(s.held_write_merge);
    CHECK(P::Sel(s.resolution, "held_write_merge").origin == M::Origin::Policy);
    CHECK(s.resolution.problems.empty());
}

TEST_CASE("policy: conflicting alias is overridden with warning", "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_DIRTY_GRAIN", "64"}, {"EDEN_POLICY", "held_write_grain=grain-4"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Policy);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0] ==
          M::Message{M::Level::Warning, "[Policy] EDEN_POLICY overrides EDEN_DIRTY_GRAIN=64"});
}

TEST_CASE("policy: agreeing alias remains Policy with info", "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_DIRTY_GRAIN", "4"}, {"EDEN_POLICY", "held_write_grain=grain-4"}});
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Policy);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0] ==
          M::Message{M::Level::Info, "[Policy] EDEN_POLICY is redundant with EDEN_DIRTY_GRAIN=4"});
}

TEST_CASE("policy grammar: empty variable", "[policy-pure]") {
    Reject("", "empty item");
}
TEST_CASE("policy grammar: empty middle item", "[policy-pure]") {
    Reject("held_write_merge=off,,held_write_grain=legacy-64", "empty item");
}
TEST_CASE("policy grammar: trailing comma", "[policy-pure]") {
    Reject("held_write_merge=off,", "empty item");
}
TEST_CASE("policy grammar: missing equal", "[policy-pure]") {
    Reject("held_write_merge", "lacks '='");
}
TEST_CASE("policy grammar: unknown name", "[policy-pure]") {
    Reject("split=2", "unknown policy 'split'");
}
TEST_CASE("policy grammar: unknown mode", "[policy-pure]") {
    Reject("held_write_grain=grain-8", "unknown mode 'grain-8'");
}
TEST_CASE("policy grammar: repeated name", "[policy-pure]") {
    Reject("held_write_merge=off,held_write_merge=on", "repeated policy");
}
TEST_CASE("policy grammar: repeated agreeing name", "[policy-pure]") {
    Reject("held_write_merge=off,held_write_merge=off", "repeated policy");
}
TEST_CASE("policy grammar: spaces are rejected", "[policy-pure]") {
    Reject("held_write_merge= off", "unknown mode");
}
TEST_CASE("policy grammar: case is exact", "[policy-pure]") {
    Reject("Held_write_merge=off", "unknown policy");
}
TEST_CASE("policy grammar: obsolete experimental name", "[policy-pure]") {
    Reject("held_write_grain=experimental-4", "unknown mode");
}
TEST_CASE("policy grammar: extra equal", "[policy-pure]") {
    Reject("held_write_merge=off=on", "unknown mode");
}

TEST_CASE("policy: bad transaction rolls back to aliases", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"},
                            {"EDEN_POLICY", "held_write_grain=grain-8,held_write_merge=off"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Alias);
    CHECK(s.held_write_merge);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0].level == M::Level::Error);
}

TEST_CASE("policy: transaction reports every rejected item", "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_POLICY", "split=2,held_write_merge=oops,held_write_merge=off,"}});
    REQUIRE(s.resolution.problems.size() == 1);
    const auto& text = s.resolution.problems[0].text;
    for (const auto* reason : {"unknown policy", "unknown mode", "repeated policy", "empty item"}) {
        CHECK(text.find(reason) != text.npos);
    }
}

TEST_CASE("policy: invalid grain alias preserves valid merge alias", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "8"}, {"EDEN_HELD_WRITE_MERGE", "0"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
    CHECK(P::Sel(s.resolution, "held_write_grain").origin == M::Origin::Default);
    CHECK_FALSE(s.held_write_merge);
    CHECK(P::Sel(s.resolution, "held_write_merge").origin == M::Origin::Alias);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0].level == M::Level::Error);
}

TEST_CASE("policy: invalid merge alias preserves valid grain alias", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"}, {"EDEN_HELD_WRITE_MERGE", "00"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Alias);
    CHECK(s.held_write_merge);
    CHECK(P::Sel(s.resolution, "held_write_merge").origin == M::Origin::Default);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0].level == M::Level::Error);
}

TEST_CASE("policy: invalid grain alias and valid Policy have separate provenance",
          "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_DIRTY_GRAIN", "8"}, {"EDEN_POLICY", "held_write_grain=legacy-64"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Policy);
    CHECK(Core::HeldWriteGrainOriginName(s.held_write_grain.origin) == std::string{"EDEN_POLICY"});
    CHECK_FALSE(Core::IsHeldWriteGrainError(s.held_write_grain));
    CHECK(P::LegacyGrainLine(s) ==
          M::Message{M::Level::Info, "held_write_grain = legacy-64 (origin: EDEN_POLICY; grain 64 "
                                     "B, transformation 2048 B)"});
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0] ==
          M::Message{M::Level::Error, "[Policy] EDEN_DIRTY_GRAIN='8': invalid value (accepted: 4 "
                                      "or 64); EDEN_DIRTY_GRAIN NOT applied"});
}

TEST_CASE("policy: invalid merge alias and valid Policy have separate provenance",
          "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_HELD_WRITE_MERGE", "00"}, {"EDEN_POLICY", "held_write_merge=off"}});
    CHECK_FALSE(s.held_write_merge);
    CHECK(P::Sel(s.resolution, "held_write_merge").origin == M::Origin::Policy);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0] ==
          M::Message{M::Level::Error, "[Policy] EDEN_HELD_WRITE_MERGE='00': invalid value "
                                      "(accepted: 0 or 1); EDEN_HELD_WRITE_MERGE NOT applied"});
}

TEST_CASE("policy: snapshot owns reader values and errors", "[policy-pure]") {
    Env env{{"EDEN_DIRTY_GRAIN", "8"}, {"EDEN_POLICY", "held_write_merge=oops"}};
    const auto s = Resolve(env);
    env.clear();
    CHECK(P::Sel(s.resolution, "held_write_grain").alias_raw == "8");
    CHECK(s.resolution.policy_raw == "held_write_merge=oops");
    CHECK(s.held_write_grain.rejected == "8");
    REQUIRE(s.resolution.problems.size() == 2);
    CHECK(s.resolution.problems[1].text.find("'oops'") != std::string::npos);
}

TEST_CASE("policy legacy: grain effect and text are byte identical", "[policy-pure]") {
    for (const char* raw :
         {static_cast<const char*>(nullptr), "4", "64", "8", "", " 4", "04", "0x4", "64 "}) {
        INFO((raw == nullptr ? "absent" : raw));
        Env env;
        if (raw) {
            env["EDEN_DIRTY_GRAIN"] = raw;
        }
        const auto s = Resolve(env);
        const auto old = PolicyLegacyL4::ResolveHeldWriteGrain(raw);
        CHECK(Core::HeldWriteGrainName(s.held_write_grain.grain) ==
              std::string{PolicyLegacyL4::HeldWriteGrainName(old.grain)});
        CHECK(Core::DescribeHeldWriteGrain(s.held_write_grain) ==
              PolicyLegacyL4::DescribeHeldWriteGrain(old));
        CHECK(P::LegacyGrainLine(s).level ==
              (PolicyLegacyL4::IsHeldWriteGrainError(old) ? M::Level::Error : M::Level::Info));
    }
}

TEST_CASE("policy legacy: merge D1 class and strict diagnostics", "[policy-pure]") {
    for (const char* raw : {static_cast<const char*>(nullptr), "0", "1", "00", "0abc", "0 ", "0x0",
                            "00000", "off", "no", "2", "", " 0", "1x"}) {
        INFO((raw == nullptr ? "absent" : raw));
        Env env;
        if (raw) {
            env["EDEN_HELD_WRITE_MERGE"] = raw;
        }
        const auto s = Resolve(env);
        const bool d1 = raw && raw[0] == '0' && std::string{raw} != "0";
        CHECK((s.held_write_merge != PolicyLegacyL4::ResolveHeldWriteMerge(raw)) == d1);
        const bool invalid = raw && std::string{raw} != "0" && std::string{raw} != "1";
        CHECK(Core::ResolveHeldWriteMerge(raw).invalid == invalid);
        // Fatal on purpose: a mutant that drops the problem must fail here, not index an empty vector below.
        REQUIRE(s.resolution.problems.size() == (invalid ? std::size_t{1} : std::size_t{0}));
        if (invalid) {
            CHECK(s.resolution.problems[0].level == M::Level::Error);
        }
    }
}

namespace {
constexpr std::array<M::Mode, 2> modes{{{"off", "compat", ""}, {"on", "compat", ""}}};
constexpr std::array<size_t, 1> allowed{{1}};
constexpr std::array<M::Requirement, 1> requirements{{{1, 1, allowed}}};
constexpr std::array<M::Entry, 2> synthetic{{
    {"a", modes, 0, M::Boundary::Process, "", nullptr, "", requirements},
    {"b", modes, 0, M::Boundary::Process, "", nullptr, "", {}},
}};
} // namespace

TEST_CASE("policy requires: complete candidate accepts both textual orders", "[policy-pure]") {
    for (const auto* raw : {"a=on,b=on", "b=on,a=on"}) {
        const Env env{{"EDEN_POLICY", raw}};
        const auto r = M::Resolve(synthetic, Reader(env));
        CHECK(r.registry_errors.empty());
        CHECK(r.problems.empty());
        REQUIRE(r.selected.size() == 2);
        CHECK(P::Sel(r, "held_write_grain").mode == 1);
        CHECK(P::Sel(r, "held_write_merge").mode == 1);
    }
}

TEST_CASE("policy requires: violation rolls back entire transaction", "[policy-pure]") {
    const Env env{{"EDEN_POLICY", "a=on,b=off"}};
    const auto r = M::Resolve(synthetic, Reader(env));
    REQUIRE(r.selected.size() == 2);
    CHECK(P::Sel(r, "held_write_grain").mode == 0);
    CHECK(P::Sel(r, "held_write_merge").mode == 0);
    REQUIRE(r.problems.size() == 1);
    CHECK(r.problems[0] == M::Message{M::Level::Error,
                                      "[Policy] EDEN_POLICY='a=on,b=off': a=on requires b "
                                      "(accepted: on); EDEN_POLICY NOT applied"});
}

TEST_CASE("policy metadata: unsupported boundary yields no snapshot", "[policy-pure]") {
    auto entries = synthetic;
    entries[0].boundary = M::Boundary::Game;
    const Env env;
    const auto r = M::Resolve(entries, Reader(env));
    CHECK_FALSE(r.registry_errors.empty());
    CHECK(r.selected.empty());
    CHECK(M::Effective(entries, r).level == M::Level::Error);
}

TEST_CASE("policy metadata: invalid defaults modes and references are rejected", "[policy-pure]") {
    for (int defect = 0; defect < 8; ++defect) {
        auto entries = synthetic;
        std::array<M::Requirement, 1> req = requirements;
        std::array<size_t, 1> refs{{9}};
        switch (defect) {
        case 0:
            entries[0].default_mode = 8;
            break;
        case 1:
            entries[0].modes = {};
            break;
        case 2:
            req[0].policy = 7;
            entries[0].requirements = req;
            break;
        case 3:
            req[0].mode = 7;
            entries[0].requirements = req;
            break;
        case 4:
            req[0].allowed = refs;
            entries[0].requirements = req;
            break;
        case 5:
            entries[0].default_mode = 1;
            break; // defaults violate requires
        case 6:
            entries[1].name = "a";
            break;
        case 7:
            entries[0].alias = "BAD";
            break;
        }
        const Env env;
        const auto r = M::Resolve(entries, Reader(env));
        INFO(defect);
        CHECK_FALSE(r.registry_errors.empty());
        CHECK(r.selected.empty());
    }
}

TEST_CASE("policy contained_images: discard by default, keep selectable, both said in the effective line",
          "[policy-pure]") {
    CHECK(Resolve().discard_contained_images);
    {
        const auto s = Resolve({{"EDEN_POLICY", "contained_images=keep"}});
        CHECK_FALSE(s.discard_contained_images);
        CHECK(s.resolution.problems.empty());
        // The other two keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text ==
              "[Policy] effective: held_write_grain=grain-4 (origin: default; experimental: "
              "mitigation: G below 4 B or misaligned remains; boundary: process), held_write_merge=on "
              "(origin: default; compat; boundary: process), contained_images=keep (origin: "
              "EDEN_POLICY; compat; boundary: process)" + native_time_default);
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "contained_images=discard"}});
        CHECK(s.discard_contained_images);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", contained_images=discard (origin: EDEN_POLICY; " +
                                      contained_text + native_time_default));
    }
    {
        // With the other two in the same input, in another order.
        const auto s = Resolve(
            {{"EDEN_POLICY", "contained_images=keep,held_write_merge=off,held_write_grain=legacy-64"}});
        CHECK_FALSE(s.discard_contained_images);
        CHECK_FALSE(s.held_write_merge);
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    }
}

TEST_CASE("policy contained_images: an unknown mode is an error and the default stays", "[policy-pure]") {
    for (const char* raw : {"contained_images=off", "contained_images=", "contained_images=Keep",
                            "contained_images=keep,contained_images=discard"}) {
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.discard_contained_images);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    // One bad item drops the whole input: a valid keep beside it does not apply.
    const auto s = Resolve({{"EDEN_POLICY", "contained_images=keep,held_write_merge=oops"}});
    CHECK(s.discard_contained_images);
    CHECK(s.held_write_merge);
}

TEST_CASE("policy contained_images: it has no alias, and the old aliases do not move it", "[policy-pure]") {
    CHECK(P::kEntries[P::IndexOf("contained_images")].name == "contained_images");
    CHECK(P::kEntries[P::IndexOf("contained_images")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("contained_images")].parse_alias == nullptr);
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"}, {"EDEN_HELD_WRITE_MERGE", "0"}});
    CHECK(s.discard_contained_images);
}

TEST_CASE("policy native_gpu_time: nanoseconds by default, legacy-ticks selectable, said in the effective line",
          "[policy-pure]") {
    CHECK(Resolve().native_gpu_nanoseconds);
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=legacy-ticks"}});
        CHECK_FALSE(s.native_gpu_nanoseconds);
        CHECK(s.resolution.problems.empty());
        // The other three keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(
            ", native_gpu_time=legacy-ticks (origin: EDEN_POLICY; compat; boundary: process)" + depth_on_color_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=nanoseconds"}});
        CHECK(s.native_gpu_nanoseconds);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_gpu_time=nanoseconds (origin: EDEN_POLICY; " + native_time_text +
                                      depth_on_color_default));
    }
    {
        // With the others in the same input, in another order.
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=legacy-ticks,contained_images=keep,"
                                                "held_write_merge=off"}});
        CHECK_FALSE(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.discard_contained_images);
        CHECK_FALSE(s.held_write_merge);
    }
}

TEST_CASE("policy native_gpu_time: an unknown mode is an error and the default stays", "[policy-pure]") {
    for (const char* raw : {"native_gpu_time=ticks", "native_gpu_time=", "native_gpu_time=Nanoseconds",
                            "native_gpu_time=legacy-ticks,native_gpu_time=nanoseconds"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_gpu_nanoseconds);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    // One bad item drops the whole input: a valid legacy-ticks beside it does not apply.
    const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=legacy-ticks,contained_images=oops"}});
    CHECK(s.native_gpu_nanoseconds);
}

TEST_CASE("policy native_gpu_time: it has no alias, and the old aliases do not move it", "[policy-pure]") {
    CHECK(P::kEntries[P::IndexOf("native_gpu_time")].name == "native_gpu_time");
    CHECK(P::kEntries[P::IndexOf("native_gpu_time")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_gpu_time")].parse_alias == nullptr);
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"}, {"EDEN_HELD_WRITE_MERGE", "0"}});
    CHECK(s.native_gpu_nanoseconds);
}

TEST_CASE("policy buffer_table_depth_on_color: null by default, bind selectable, said in the effective line",
          "[policy-pure]") {
    CHECK_FALSE(Resolve().buffer_table_depth_on_color_bind);
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_on_color=bind"}});
        CHECK(s.buffer_table_depth_on_color_bind);
        CHECK(s.resolution.problems.empty());
        // The other four keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", buffer_table_depth_on_color=bind (origin: EDEN_POLICY; " + depth_on_color_text +
                                      barrier_noop_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_on_color=null"}});
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", buffer_table_depth_on_color=null (origin: EDEN_POLICY; compat; boundary: process)" +
                                      barrier_noop_default));
    }
    {
        // With the others in the same input, in another order.
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=legacy-ticks,buffer_table_depth_on_color=bind,"
                                                "contained_images=keep"}});
        CHECK(s.buffer_table_depth_on_color_bind);
        CHECK_FALSE(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.discard_contained_images);
    }
}

TEST_CASE("policy buffer_table_depth_on_color: an unknown mode is an error and the default stays; no alias",
          "[policy-pure]") {
    for (const char* raw : {"buffer_table_depth_on_color=on", "buffer_table_depth_on_color=", "buffer_table_depth_on_color=Bind",
                            "buffer_table_depth_on_color=bind,buffer_table_depth_on_color=null"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_on_color=bind,native_gpu_time=oops"}});
    CHECK_FALSE(s.buffer_table_depth_on_color_bind);
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_on_color")].name == "buffer_table_depth_on_color");
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_on_color")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_on_color")].parse_alias == nullptr);
}

TEST_CASE("policy barrier_noop_fallback: on by default, off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().barrier_noop_fallback);
    {
        const auto s = Resolve({{"EDEN_POLICY", "barrier_noop_fallback=off"}});
        CHECK_FALSE(s.barrier_noop_fallback);
        CHECK(s.resolution.problems.empty());
        // The other five keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", barrier_noop_fallback=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      float_arm_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "barrier_noop_fallback=on"}});
        CHECK(s.barrier_noop_fallback);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", barrier_noop_fallback=on (origin: EDEN_POLICY; " + barrier_noop_text +
                                      float_arm_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_on_color=bind,barrier_noop_fallback=off"}});
        CHECK_FALSE(s.barrier_noop_fallback);
        CHECK(s.buffer_table_depth_on_color_bind);
    }
    for (const char* raw : {"barrier_noop_fallback=1", "barrier_noop_fallback=", "barrier_noop_fallback=Off",
                            "barrier_noop_fallback=off,barrier_noop_fallback=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.barrier_noop_fallback);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("barrier_noop_fallback")].name == "barrier_noop_fallback");
    CHECK(P::kEntries[P::IndexOf("barrier_noop_fallback")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("barrier_noop_fallback")].parse_alias == nullptr);
}

TEST_CASE("policy texture_handle_float_arm: accept by default, refuse selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().texture_handle_float_arm_accept);
    {
        const auto s = Resolve({{"EDEN_POLICY", "texture_handle_float_arm=refuse"}});
        CHECK_FALSE(s.texture_handle_float_arm_accept);
        CHECK(s.resolution.problems.empty());
        // The other six keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", texture_handle_float_arm=refuse (origin: EDEN_POLICY; compat; boundary: process)" +
                                      table_pointers_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "texture_handle_float_arm=accept"}});
        CHECK(s.texture_handle_float_arm_accept);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", texture_handle_float_arm=accept (origin: EDEN_POLICY; " + float_arm_text +
                                      table_pointers_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "barrier_noop_fallback=off,texture_handle_float_arm=refuse"}});
        CHECK_FALSE(s.texture_handle_float_arm_accept);
        CHECK_FALSE(s.barrier_noop_fallback);
    }
    for (const char* raw : {"texture_handle_float_arm=on", "texture_handle_float_arm=", "texture_handle_float_arm=Refuse",
                            "texture_handle_float_arm=refuse,texture_handle_float_arm=accept"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.texture_handle_float_arm_accept);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("texture_handle_float_arm")].name == "texture_handle_float_arm");
    CHECK(P::kEntries[P::IndexOf("texture_handle_float_arm")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("texture_handle_float_arm")].parse_alias == nullptr);
}

TEST_CASE("policy native_table_pointers: bind by default, direct and off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().native_table_pointers == P::NativeTablePointers::Bind);
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_table_pointers=off"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Off);
        CHECK(s.resolution.problems.empty());
        // The other eight keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_table_pointers=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      form_bits_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_table_pointers=bind"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_table_pointers=bind (origin: EDEN_POLICY; " + table_pointers_text +
                                      form_bits_default));
    }
    {
        // Inventory 7.9.46: phase 1 only, for bisection and the A/B arm of phase 2.
        const auto s = Resolve({{"EDEN_POLICY", "native_table_pointers=direct"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Direct);
        CHECK(s.resolution.problems.empty());
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(
            ", native_table_pointers=direct (origin: EDEN_POLICY; experimental: phase 1 only (no pointer arrays nor "
            "dynamic tables); move the shader disk cache away when changing the mode; boundary: process)" +
            form_bits_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "texture_handle_float_arm=refuse,native_table_pointers=off"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Off);
        CHECK_FALSE(s.texture_handle_float_arm_accept);
    }
    for (const char* raw : {"native_table_pointers=on", "native_table_pointers=", "native_table_pointers=Off",
                            "native_table_pointers=Direct", "native_table_pointers=off,native_table_pointers=bind"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].name == "native_table_pointers");
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].parse_alias == nullptr);
}

TEST_CASE("policy native_form_bits: warn by default, refuse selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().native_form_bits_warn);
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_form_bits=refuse"}});
        CHECK_FALSE(s.native_form_bits_warn);
        CHECK(s.resolution.problems.empty());
        // The other eight keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_form_bits=refuse (origin: EDEN_POLICY; compat; boundary: process)" +
                                      alias_copy_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_form_bits=warn"}});
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_form_bits=warn (origin: EDEN_POLICY; " + form_bits_text +
                                      alias_copy_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "texture_handle_float_arm=refuse,native_form_bits=refuse"}});
        CHECK_FALSE(s.native_form_bits_warn);
        CHECK_FALSE(s.texture_handle_float_arm_accept);
    }
    for (const char* raw : {"native_form_bits=on", "native_form_bits=", "native_form_bits=Refuse",
                            "native_form_bits=refuse,native_form_bits=warn"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_form_bits_warn);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_form_bits")].name == "native_form_bits");
    CHECK(P::kEntries[P::IndexOf("native_form_bits")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_form_bits")].parse_alias == nullptr);
}

TEST_CASE("policy alias_copy_upload: skip by default, upload selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/native-shader-gaps.md S16.37: P-2a can be turned back for bisection.
    CHECK(Resolve().alias_copy_upload_skip);
    {
        const auto s = Resolve({{"EDEN_POLICY", "alias_copy_upload=upload"}});
        CHECK_FALSE(s.alias_copy_upload_skip);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", alias_copy_upload=upload (origin: EDEN_POLICY; compat; boundary: process)" +
                                      instance_loop_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "alias_copy_upload=skip"}});
        CHECK(s.alias_copy_upload_skip);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", alias_copy_upload=skip (origin: EDEN_POLICY; " + alias_copy_text +
                                      instance_loop_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_form_bits=refuse,alias_copy_upload=upload"}});
        CHECK_FALSE(s.alias_copy_upload_skip);
        CHECK_FALSE(s.native_form_bits_warn);
    }
    for (const char* raw : {"alias_copy_upload=on", "alias_copy_upload=", "alias_copy_upload=Upload",
                            "alias_copy_upload=upload,alias_copy_upload=skip"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.alias_copy_upload_skip);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("alias_copy_upload")].name == "alias_copy_upload");
    CHECK(P::kEntries[P::IndexOf("alias_copy_upload")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("alias_copy_upload")].parse_alias == nullptr);
}

TEST_CASE("policy front_instance_loop: on by default, off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/native-shader-gaps.md S16.37: C-2 can be turned back for bisection.
    CHECK(Resolve().front_instance_loop);
    {
        const auto s = Resolve({{"EDEN_POLICY", "front_instance_loop=off"}});
        CHECK_FALSE(s.front_instance_loop);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.alias_copy_upload_skip);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", front_instance_loop=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      depth_compare_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "front_instance_loop=on"}});
        CHECK(s.front_instance_loop);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", front_instance_loop=on (origin: EDEN_POLICY; " + instance_loop_text +
                                      depth_compare_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "alias_copy_upload=upload,front_instance_loop=off"}});
        CHECK_FALSE(s.front_instance_loop);
        CHECK_FALSE(s.alias_copy_upload_skip);
    }
    for (const char* raw : {"front_instance_loop=skip", "front_instance_loop=", "front_instance_loop=Off",
                            "front_instance_loop=off,front_instance_loop=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.front_instance_loop);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("front_instance_loop")].name == "front_instance_loop");
    CHECK(P::kEntries[P::IndexOf("front_instance_loop")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("front_instance_loop")].parse_alias == nullptr);
}

TEST_CASE("policy buffer_table_depth_compare: bind by default, null selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/native-shader-gaps.md S16.37: the depth-compare descriptors of buffer-backed tables, for bisection.
    CHECK_FALSE(Resolve().buffer_table_depth_compare_null);
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_compare=null"}});
        CHECK(s.buffer_table_depth_compare_null);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults, buffer_table_depth_on_color among them (a different policy).
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.alias_copy_upload_skip);
        CHECK(s.front_instance_loop);
        CHECK(s.compute_write_order_barrier);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", buffer_table_depth_compare=null (origin: EDEN_POLICY; " + depth_compare_text +
                                      compute_order_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_compare=bind"}});
        CHECK_FALSE(s.buffer_table_depth_compare_null);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", buffer_table_depth_compare=bind (origin: EDEN_POLICY; compat; boundary: process)" +
                                      compute_order_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_on_color=bind,buffer_table_depth_compare=null"}});
        CHECK(s.buffer_table_depth_compare_null);
        CHECK(s.buffer_table_depth_on_color_bind);
    }
    for (const char* raw : {"buffer_table_depth_compare=off", "buffer_table_depth_compare=", "buffer_table_depth_compare=Null",
                            "buffer_table_depth_compare=null,buffer_table_depth_compare=bind"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK_FALSE(s.buffer_table_depth_compare_null);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_compare")].name == "buffer_table_depth_compare");
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_compare")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("buffer_table_depth_compare")].parse_alias == nullptr);
}

TEST_CASE("policy compute_write_order: barrier by default, legacy selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/native-shader-gaps.md S16.44: the order of compute writes on the Vulkan backend.
    CHECK(Resolve().compute_write_order_barrier);
    CHECK(P::Sel(Resolve().resolution, "compute_write_order").origin == M::Origin::Default);
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_write_order=legacy"}});
        CHECK_FALSE(s.compute_write_order_barrier);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.alias_copy_upload_skip);
        CHECK(s.front_instance_loop);
        CHECK_FALSE(s.buffer_table_depth_compare_null);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", compute_write_order=legacy (origin: EDEN_POLICY; compat; boundary: process)" +
                                      acquire_fences_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_write_order=barrier"}});
        CHECK(s.compute_write_order_barrier);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", compute_write_order=barrier (origin: EDEN_POLICY; " + compute_order_text +
                                      acquire_fences_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_table_depth_compare=null,compute_write_order=legacy"}});
        CHECK_FALSE(s.compute_write_order_barrier);
        CHECK(s.buffer_table_depth_compare_null);
    }
    for (const char* raw : {"compute_write_order=off", "compute_write_order=", "compute_write_order=Legacy",
                            "compute_write_order=legacy,compute_write_order=barrier"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.compute_write_order_barrier);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("compute_write_order")].name == "compute_write_order");
    CHECK(P::kEntries[P::IndexOf("compute_write_order")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("compute_write_order")].parse_alias == nullptr);
}

TEST_CASE("policy native_acquire_fences: idle by default (32.215), quiet and force selectable, said in the effective line; "
          "no alias",
          "[policy-pure]") {
    // docs/speed-round.md V1.2: when the front waits for the host GPU on an unmet native semaphore acquire. Idle is the
    // default since draw-path-plan.md 32.215 (quiet from 30.7); the puller makes it quiet where read traps do not arm.
    CHECK(Resolve().native_acquire_fences == P::NativeAcquireFences::Idle);
    CHECK(P::Sel(Resolve().resolution, "native_acquire_fences").origin == M::Origin::Default);
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=idle"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.alias_copy_upload_skip);
        CHECK(s.front_instance_loop);
        CHECK_FALSE(s.buffer_table_depth_compare_null);
        CHECK(s.compute_write_order_barrier);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", compute_write_order=barrier (origin: default; " + compute_order_text +
                                      ", native_acquire_fences=idle (origin: EDEN_POLICY; " + acquire_fences_text +
                                      pipeline_cache_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=force"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Force);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_acquire_fences=force (origin: EDEN_POLICY; compat; boundary: process)" +
                                      pipeline_cache_default));
    }
    {
        // V9.1: quiet is a third mode; the first two keep their indices (idle 0, force 1).
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=quiet"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Quiet);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "native_acquire_fences").mode == 2);
        CHECK(P::Sel(s.resolution, "native_acquire_fences").origin == M::Origin::Policy);
        CHECK(s.compute_write_order_barrier);
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_acquire_fences=quiet (origin: EDEN_POLICY; " +
                                      acquire_fences_quiet_text + pipeline_cache_default));
    }
    {
        CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].modes.size() == 3);
        CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].modes[0].name == "idle");
        CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].modes[1].name == "force");
        CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].modes[2].name == "quiet");
        CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].default_mode == 0);
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_write_order=legacy,native_acquire_fences=quiet"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Quiet);
        CHECK_FALSE(s.compute_write_order_barrier);
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_write_order=legacy,native_acquire_fences=idle"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK_FALSE(s.compute_write_order_barrier);
    }
    for (const char* raw : {"native_acquire_fences=off", "native_acquire_fences=", "native_acquire_fences=Force",
                            "native_acquire_fences=Quiet", "native_acquire_fences=force,native_acquire_fences=idle",
                            "native_acquire_fences=quiet,native_acquire_fences=force"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].name == "native_acquire_fences");
    CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_acquire_fences")].parse_alias == nullptr);
}

TEST_CASE("policy vk_pipeline_cache: auto by default, driver and app selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/speed-round.md V3.1 item 4: who keeps the cache of built pipelines on Vulkan.
    CHECK(Resolve().vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
    CHECK(P::Sel(Resolve().resolution, "vk_pipeline_cache").origin == M::Origin::Default);
    {
        const auto s = Resolve({{"EDEN_POLICY", "vk_pipeline_cache=app"}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::App);
        CHECK(s.resolution.problems.empty());
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.buffer_table_depth_on_color_bind);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.alias_copy_upload_skip);
        CHECK(s.front_instance_loop);
        CHECK_FALSE(s.buffer_table_depth_compare_null);
        CHECK(s.compute_write_order_barrier);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_acquire_fences=idle (origin: default; " + acquire_fences_text +
                                      ", vk_pipeline_cache=app (origin: EDEN_POLICY; compat; boundary: process)" +
                                      gpu_lists_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "vk_pipeline_cache=driver"}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Driver);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", vk_pipeline_cache=driver (origin: EDEN_POLICY; experimental: no VkPipelineCache "
                                      "of the emulator on any driver; boundary: process)" +
                                      gpu_lists_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "vk_pipeline_cache=auto"}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", vk_pipeline_cache=auto (origin: EDEN_POLICY; " + pipeline_cache_text +
                                      gpu_lists_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=idle,vk_pipeline_cache=driver"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Driver);
    }
    for (const char* raw : {"vk_pipeline_cache=off", "vk_pipeline_cache=", "vk_pipeline_cache=App",
                            "vk_pipeline_cache=app,vk_pipeline_cache=driver"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].name == "vk_pipeline_cache");
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].parse_alias == nullptr);
}

TEST_CASE("policy gpu_written_lists: indirect by default (32.215), cut and off selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/gpu-produced-data-plan.md 15.13 step 7: the consumer of command lists the GPU writes, stage 1; cut by
    // default from 15.58 (user, 2026-11-16) to draw-path-plan.md 32.215, indirect (cut with the carried kinds) since;
    // off stays selectable.
    CHECK(Resolve().gpu_written_lists_cut);
    CHECK(P::Sel(Resolve().resolution, "gpu_written_lists").mode == 2);
    CHECK(P::Sel(Resolve().resolution, "gpu_written_lists").origin == M::Origin::Default);
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=off"}});
        CHECK_FALSE(s.gpu_written_lists_cut);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_written_lists").mode == 1);
        CHECK(P::Sel(s.resolution, "gpu_written_lists").origin == M::Origin::Policy);
        // The others keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.held_write_merge);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", vk_pipeline_cache=auto (origin: default; " + pipeline_cache_text +
                                      ", gpu_written_lists=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      held_answer_default + macro_reads_default + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=cut"}});
        CHECK(s.gpu_written_lists_cut);
        CHECK(P::Sel(s.resolution, "gpu_written_lists").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", gpu_written_lists=cut (origin: EDEN_POLICY; " + gpu_lists_text +
                                      held_answer_default + macro_reads_default + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "vk_pipeline_cache=app,gpu_written_lists=off"}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::App);
        CHECK_FALSE(s.gpu_written_lists_cut);
        CHECK_FALSE(s.gpu_written_lists_indirect);
    }
    // docs/critical-path-study.md 8.6 (SL-5): indirect is cut with the carried kinds on top; cut and off never carry.
    CHECK(Resolve().gpu_written_lists_indirect);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "gpu_written_lists=cut"}}).gpu_written_lists_indirect);
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=indirect"}});
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.gpu_written_lists_indirect);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_written_lists").mode == 2);
        CHECK(P::Sel(s.resolution, "gpu_written_lists").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.find(", gpu_written_lists=indirect (origin: EDEN_POLICY; " + gpu_lists_indirect_text) !=
              std::string::npos);
    }
    // Not "exact" (15.12): the name of the default does not claim it.
    for (const char* raw : {"gpu_written_lists=exact", "gpu_written_lists=", "gpu_written_lists=Cut",
                            "gpu_written_lists=copy", "gpu_written_lists=off,gpu_written_lists=cut"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (indirect since 32.215), with an error.
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.gpu_written_lists_indirect);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].name == "gpu_written_lists");
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].modes[0].name == "cut");
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].modes[1].name == "off");
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].modes[2].name == "indirect");
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].default_mode == 2);
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("gpu_written_lists")].parse_alias == nullptr);
}

TEST_CASE("policy held_write_answer: mirror by default, lock selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 11 (E2a) and 15: mirror is the default; lock is the behaviour before.
    CHECK(Resolve().held_write_answer_mirror);
    CHECK(P::Sel(Resolve().resolution, "held_write_answer").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "held_write_answer").mode == 1);
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=mirror"}});
        CHECK(s.held_write_answer_mirror);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "held_write_answer").mode == 1);
        CHECK(P::Sel(s.resolution, "held_write_answer").origin == M::Origin::Policy);
        // The others keep their defaults.
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", held_write_answer=mirror (origin: EDEN_POLICY; " + held_answer_text +
                                      macro_reads_default + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=lock"}});
        CHECK_FALSE(s.held_write_answer_mirror);
        CHECK(P::Sel(s.resolution, "held_write_answer").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", held_write_answer=lock (origin: EDEN_POLICY; compat; boundary: process)" +
                                      macro_reads_default + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=cut,held_write_answer=mirror"}});
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.held_write_answer_mirror);
    }
    for (const char* raw : {"held_write_answer=Mirror", "held_write_answer=", "held_write_answer=on",
                            "held_write_answer=mirror,held_write_answer=lock"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (mirror), with an error.
        CHECK(s.held_write_answer_mirror);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].name == "held_write_answer");
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].modes[0].name == "lock");
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].modes[1].name == "mirror");
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("held_write_answer")].parse_alias == nullptr);
    CHECK(P::kEntries.size() == 46);
}

TEST_CASE("policy macro_memory_reads: snapshot by default, drain and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 14.4: snapshot is the default; drain is the behaviour before.
    CHECK(Resolve().macro_memory_reads == P::MacroMemoryReads::Snapshot);
    CHECK(P::Sel(Resolve().resolution, "macro_memory_reads").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "macro_memory_reads").mode == 2);
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_memory_reads=verify"}});
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "macro_memory_reads").origin == M::Origin::Policy);
        CHECK(s.held_write_answer_mirror);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", macro_memory_reads=verify (origin: EDEN_POLICY; " + macro_reads_verify_text + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_memory_reads=snapshot,held_write_answer=mirror"}});
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        CHECK(s.held_write_answer_mirror);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", macro_memory_reads=snapshot (origin: EDEN_POLICY; " + macro_reads_snapshot_text + guest_import_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_memory_reads=drain"}});
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Drain);
        CHECK(P::Sel(s.resolution, "macro_memory_reads").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        CHECK(lines[0].text.ends_with(", macro_memory_reads=drain (origin: EDEN_POLICY; compat; boundary: process)" + guest_import_default));
    }
    for (const char* raw : {"macro_memory_reads=Snapshot", "macro_memory_reads=", "macro_memory_reads=on",
                            "macro_memory_reads=verify,macro_memory_reads=snapshot"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (snapshot), with an error.
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].name == "macro_memory_reads");
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].modes[0].name == "drain");
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].modes[1].name == "verify");
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].modes[2].name == "snapshot");
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].default_mode == 2);
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("macro_memory_reads")].parse_alias == nullptr);
}

TEST_CASE("policy guest_memory_import: off by default, probe selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/unified-memory-plan.md 4 (UM-0): a diagnostic experiment whose default changes nothing.
    CHECK_FALSE(Resolve().guest_memory_import_probe);
    CHECK(P::Sel(Resolve().resolution, "guest_memory_import").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "guest_memory_import").mode == 0);
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_memory_import=probe"}});
        CHECK(s.guest_memory_import_probe);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "guest_memory_import").origin == M::Origin::Policy);
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(macro_reads_default + ", guest_memory_import=probe (origin: EDEN_POLICY; " +
                                      guest_import_probe_text + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_memory_import=off,macro_memory_reads=verify"}});
        CHECK_FALSE(s.guest_memory_import_probe);
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Verify);
        CHECK(P::Sel(s.resolution, "guest_memory_import").origin == M::Origin::Policy);
    }
    for (const char* raw : {"guest_memory_import=Probe", "guest_memory_import=", "guest_memory_import=on",
                            "guest_memory_import=probe,guest_memory_import=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (off), with an error.
        CHECK_FALSE(s.guest_memory_import_probe);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].name == "guest_memory_import");
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].modes[1].name == "probe");
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("guest_memory_import")].parse_alias == nullptr);
}

TEST_CASE("policy diag_skip: off by default, the three skips selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 16.1: a diagnostic whose default changes nothing and says nothing.
    CHECK(Resolve().diag_skip == P::DiagSkip::Off);
    CHECK(P::Sel(Resolve().resolution, "diag_skip").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "diag_skip").mode == 0);
    const std::pair<const char*, P::DiagSkip> skip_modes[] = {{"draw-calls", P::DiagSkip::DrawCalls},
                                                         {"draws", P::DiagSkip::Draws},
                                                         {"draws-dispatches", P::DiagSkip::DrawsDispatches}};
    for (const auto& [name, expected] : skip_modes) {
        INFO(name);
        const auto s = Resolve({{"EDEN_POLICY", std::string{"diag_skip="} + name}});
        CHECK(s.diag_skip == expected);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "diag_skip").origin == M::Origin::Policy);
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.find(std::string{", diag_skip="} + name + " (origin: EDEN_POLICY; experimental: experiment: "
                                                                      "diagnostic only; ") != std::string::npos);
        CHECK(lines[0].text.ends_with("the image is wrong on purpose; boundary: process)" + draw_shortcuts_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_skip=draws"}});
        CHECK(Resolve({{"EDEN_POLICY", "diag_skip=draws"}}).diag_skip == P::DiagSkip::Draws);
        const auto lines = P::Describe(s, {}, settings);
        CHECK(lines[0].text.ends_with(", diag_skip=draws (origin: EDEN_POLICY; " + diag_skip_draws_text +
                                      draw_shortcuts_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_skip=off"}});
        CHECK(s.diag_skip == P::DiagSkip::Off);
        CHECK(P::Sel(s.resolution, "diag_skip").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", diag_skip=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                                             draw_shortcuts_default));
    }
    for (const char* raw : {"diag_skip=Draws", "diag_skip=", "diag_skip=on", "diag_skip=draws+dispatches",
                            "diag_skip=draws,diag_skip=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (off), with an error.
        CHECK(s.diag_skip == P::DiagSkip::Off);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("diag_skip")].name == "diag_skip");
    CHECK(P::kEntries[P::IndexOf("diag_skip")].modes.size() == 4);
    CHECK(P::kEntries[P::IndexOf("diag_skip")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("diag_skip")].modes[1].name == "draw-calls");
    CHECK(P::kEntries[P::IndexOf("diag_skip")].modes[2].name == "draws");
    CHECK(P::kEntries[P::IndexOf("diag_skip")].modes[3].name == "draws-dispatches");
    CHECK(P::kEntries[P::IndexOf("diag_skip")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("diag_skip")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("diag_skip")].parse_alias == nullptr);
}

TEST_CASE("policy draw_shortcuts: on by default, off selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 18.2: "off" does every cut of the draw path as before.
    CHECK(Resolve().draw_shortcuts_on);
    CHECK(P::Sel(Resolve().resolution, "draw_shortcuts").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "draw_shortcuts").mode == 0);
    CHECK(Resolve().diag_skip == P::DiagSkip::Off);
    {
        const auto s = Resolve({{"EDEN_POLICY", "draw_shortcuts=off"}});
        CHECK_FALSE(s.draw_shortcuts_on);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "draw_shortcuts").origin == M::Origin::Policy);
        CHECK(s.diag_skip == P::DiagSkip::Off);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", draw_shortcuts=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      guest_counter_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "draw_shortcuts=on"}});
        CHECK(s.draw_shortcuts_on);
        CHECK(P::Sel(s.resolution, "draw_shortcuts").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", draw_shortcuts=on (origin: EDEN_POLICY; " +
                                                             draw_shortcuts_text + guest_counter_default));
    }
    for (const char* raw : {"draw_shortcuts=On", "draw_shortcuts=", "draw_shortcuts=1", "draw_shortcuts=auto",
                            "draw_shortcuts=off,draw_shortcuts=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.draw_shortcuts_on);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].name == "draw_shortcuts");
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].modes[0].name == "on");
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].modes[1].name == "off");
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("draw_shortcuts")].parse_alias == nullptr);
}

TEST_CASE("policy guest_counter_read: plain by default, fenced selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 19.1: "fenced" is the read of before (two lfence around rdtsc).
    CHECK(Resolve().guest_counter_plain);
    CHECK(P::Sel(Resolve().resolution, "guest_counter_read").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "guest_counter_read").mode == 0);
    CHECK(Resolve().draw_shortcuts_on);
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_counter_read=fenced"}});
        CHECK_FALSE(s.guest_counter_plain);
        CHECK(s.draw_shortcuts_on);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "guest_counter_read").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", guest_counter_read=fenced (origin: EDEN_POLICY; compat; boundary: process)" +
                                      quiet_invalidations_default));
    }
    {
        // docs/draw-path-plan.md 34 (JIT-CLOCK): inline is plain with the JIT's inline read; its fallback reads plain.
        const auto s = Resolve({{"EDEN_POLICY", "guest_counter_read=inline"}});
        CHECK(s.guest_counter_plain);
        CHECK(s.guest_counter_inline);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "guest_counter_read").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", guest_counter_read=inline (origin: EDEN_POLICY; experimental: experiment: the 64-bit JIT reads the "
            "counter inline (x86-64); A/B against plain owed; boundary: process)" + quiet_invalidations_default));
    }
    CHECK_FALSE(Resolve().guest_counter_inline);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "guest_counter_read=fenced"}}).guest_counter_inline);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "guest_counter_read=plain"}}).guest_counter_inline);
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_counter_read=plain"}});
        CHECK(s.guest_counter_plain);
        CHECK(P::Sel(s.resolution, "guest_counter_read").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", guest_counter_read=plain (origin: EDEN_POLICY; " +
                                                             guest_counter_text + quiet_invalidations_default));
    }
    for (const char* raw : {"guest_counter_read=Plain", "guest_counter_read=", "guest_counter_read=on",
                            "guest_counter_read=unfenced", "guest_counter_read=fenced,guest_counter_read=plain"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (plain), with an error.
        CHECK(s.guest_counter_plain);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].name == "guest_counter_read");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[0].name == "plain");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[1].name == "fenced");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[2].name == "inline");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[2].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].parse_alias == nullptr);
}

TEST_CASE("policy quiet_invalidations: on by default, off selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 20.1: "off" allocates no map and every invalidation takes the cache locks as before.
    CHECK(Resolve().quiet_invalidations_on);
    CHECK(P::Sel(Resolve().resolution, "quiet_invalidations").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "quiet_invalidations").mode == 0);
    CHECK(Resolve().guest_counter_plain);
    {
        const auto s = Resolve({{"EDEN_POLICY", "quiet_invalidations=off"}});
        CHECK_FALSE(s.quiet_invalidations_on);
        CHECK(s.guest_counter_plain);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "quiet_invalidations").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", quiet_invalidations=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      ring_shortcuts_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "quiet_invalidations=on"}});
        CHECK(s.quiet_invalidations_on);
        CHECK(P::Sel(s.resolution, "quiet_invalidations").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", quiet_invalidations=on (origin: EDEN_POLICY; " +
                                                             quiet_invalidations_text + ring_shortcuts_default));
    }
    for (const char* raw : {"quiet_invalidations=On", "quiet_invalidations=", "quiet_invalidations=1",
                            "quiet_invalidations=auto", "quiet_invalidations=off,quiet_invalidations=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.quiet_invalidations_on);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].name == "quiet_invalidations");
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].modes[0].name == "on");
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].modes[1].name == "off");
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("quiet_invalidations")].parse_alias == nullptr);
}

TEST_CASE("policy ring_shortcuts: on by default, off selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 23 (RR1): "off" does the three register-write cuts of the back thread as before.
    CHECK(Resolve().ring_shortcuts_on);
    CHECK(P::Sel(Resolve().resolution, "ring_shortcuts").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "ring_shortcuts").mode == 0);
    CHECK(Resolve().quiet_invalidations_on);
    {
        const auto s = Resolve({{"EDEN_POLICY", "ring_shortcuts=off"}});
        CHECK_FALSE(s.ring_shortcuts_on);
        CHECK(s.quiet_invalidations_on);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "ring_shortcuts").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", ring_shortcuts=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      draw_sides_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "ring_shortcuts=on"}});
        CHECK(s.ring_shortcuts_on);
        CHECK(P::Sel(s.resolution, "ring_shortcuts").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", ring_shortcuts=on (origin: EDEN_POLICY; " +
                                                             ring_shortcuts_text + draw_sides_default));
    }
    for (const char* raw : {"ring_shortcuts=On", "ring_shortcuts=", "ring_shortcuts=1", "ring_shortcuts=auto",
                            "ring_shortcuts=off,ring_shortcuts=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.ring_shortcuts_on);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].name == "ring_shortcuts");
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].modes[0].name == "on");
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].modes[1].name == "off");
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("ring_shortcuts")].parse_alias == nullptr);
}

TEST_CASE("policy draw_sides: split by default, legacy and parallel selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 24.3 (PD-1a): "split" prepares a draw as pre-step, texture side, buffer side, join; the
    // default since 25.1.
    CHECK(Resolve().draw_sides_split);
    CHECK(P::Sel(Resolve().resolution, "draw_sides").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "draw_sides").mode == 1);
    CHECK(Resolve().ring_shortcuts_on);
    {
        const auto s = Resolve({{"EDEN_POLICY", "draw_sides=split"}});
        CHECK(s.draw_sides_split);
        CHECK(s.ring_shortcuts_on);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "draw_sides").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "draw_sides").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", draw_sides=split (origin: EDEN_POLICY; " + draw_sides_split_text +
                                      gpu_list_reads_default));
    }
    {
        // render_thread=on (the default since draw-path-plan.md 32.215) implies the split draw: legacy needs it off.
        CHECK(Resolve({{"EDEN_POLICY", "draw_sides=legacy"}}).draw_sides_split);
        const auto s = Resolve({{"EDEN_POLICY", "draw_sides=legacy,render_thread=off"}});
        CHECK_FALSE(s.draw_sides_split);
        CHECK(P::Sel(s.resolution, "draw_sides").origin == M::Origin::Policy);
        CHECK(P::Describe(Resolve({{"EDEN_POLICY", "draw_sides=legacy"}}), {}, settings)[0].text.ends_with(
            ", draw_sides=legacy (origin: EDEN_POLICY; compat; boundary: process)" + gpu_list_reads_default));
        CHECK_FALSE(s.draw_sides_parallel);
    }
    // docs/draw-path-plan.md 26 (PD-1b): "parallel" is "split" with the texture side on the helper thread; opt-in.
    CHECK_FALSE(Resolve().draw_sides_parallel);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "draw_sides=split"}}).draw_sides_parallel);
    {
        const auto s = Resolve({{"EDEN_POLICY", "draw_sides=parallel"}});
        CHECK(s.draw_sides_split);
        CHECK(s.draw_sides_parallel);
        CHECK(s.ring_shortcuts_on);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "draw_sides").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "draw_sides").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", draw_sides=parallel (origin: EDEN_POLICY; experimental: opt-in experiment, A/B against split; boundary: process)" +
            gpu_list_reads_default));
    }
    for (const char* raw : {"draw_sides=Split", "draw_sides=", "draw_sides=1", "draw_sides=on", "draw_sides=split,draw_sides=legacy",
                            "draw_sides=Parallel", "draw_sides=parallel,draw_sides=split"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (split), with an error.
        CHECK(s.draw_sides_split);
        CHECK_FALSE(s.draw_sides_parallel);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("draw_sides")].name == "draw_sides");
    CHECK(P::kEntries[P::IndexOf("draw_sides")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("draw_sides")].modes[0].name == "legacy");
    CHECK(P::kEntries[P::IndexOf("draw_sides")].modes[1].name == "split");
    CHECK(P::kEntries[P::IndexOf("draw_sides")].modes[2].name == "parallel");
    CHECK(P::kEntries[P::IndexOf("draw_sides")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("draw_sides")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("draw_sides")].parse_alias == nullptr);
}

TEST_CASE("policy gpu_list_reads: auto by default, entry, cut and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): cut drains once per cut; entry is the behaviour before. 15.65 (LW-1c):
    // auto rents or buys per cut, the default.
    CHECK(Resolve().gpu_list_reads == P::GpuListReads::Auto);
    CHECK(P::Sel(Resolve().resolution, "gpu_list_reads").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "gpu_list_reads").mode == 3);
    CHECK(Resolve().draw_sides_split);
    CHECK_FALSE(Resolve().draw_sides_parallel);
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=entry"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Entry);
        CHECK(s.draw_sides_split);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_list_reads").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(draw_sides_split_text +
                                      ", gpu_list_reads=entry (origin: EDEN_POLICY; compat; boundary: process)" +
                                      superseded_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=cut"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Cut);
        CHECK(P::Sel(s.resolution, "gpu_list_reads").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", gpu_list_reads=cut (origin: EDEN_POLICY; " +
                                                             gpu_list_reads_cut_text + superseded_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=verify"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Verify);
        CHECK(s.draw_sides_split);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_list_reads").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", gpu_list_reads=verify (origin: EDEN_POLICY; experimental: experiment: decides as cut, reads as entry, counts "
            "the entries that differ; boundary: process)" +
            superseded_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=auto"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Auto);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_list_reads").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "gpu_list_reads").mode == 3);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", gpu_list_reads=auto (origin: EDEN_POLICY; " +
                                                             gpu_list_reads_auto_text + superseded_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    CHECK(Resolve({{"EDEN_POLICY", "draw_sides=legacy"}}).gpu_list_reads == P::GpuListReads::Auto);
    CHECK(Resolve({{"EDEN_POLICY", "gpu_list_reads=entry"}}).draw_sides_split);
    for (const char* raw : {"gpu_list_reads=Auto", "gpu_list_reads=Cut", "gpu_list_reads=", "gpu_list_reads=1", "gpu_list_reads=off",
                            "gpu_list_reads=entry,gpu_list_reads=cut"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (auto), with an error.
        CHECK(s.gpu_list_reads == P::GpuListReads::Auto);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].name == "gpu_list_reads");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes.size() == 4);
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[0].name == "entry");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[1].name == "cut");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[3].name == "auto");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].default_mode == 3);
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].parse_alias == nullptr);
}

TEST_CASE("policy native_acquire_answer: removed (draw-path-plan.md 28.2, C3-B1); naming it is an error, never a default",
          "[policy-pure]") {
    // Its verify mode read the semaphore word before the drain. An item that names it is an unknown policy: the whole
    // EDEN_POLICY is refused with an error, as for any unknown name, and the other items in it are not applied either.
    for (const char* raw : {"native_acquire_answer=verify", "native_acquire_answer=drain",
                            "superseded_targets=keep,native_acquire_answer=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
        CHECK(s.resolution.problems.front().text.find("unknown policy 'native_acquire_answer'") != std::string::npos);
        CHECK(s.resolution.problems.front().text.ends_with("; EDEN_POLICY NOT applied"));
        CHECK(s.superseded_targets_sweep);
        CHECK(P::Sel(s.resolution, "superseded_targets").origin == M::Origin::Default);
    }
    for (const auto& entry : P::kEntries) {
        CHECK(entry.name != "native_acquire_answer");
    }
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.find("native_acquire_answer") == std::string::npos);
}

TEST_CASE("policy superseded_targets: sweep by default, keep selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/gpu-contract-inventory.md 7.10.37: sweep is a declared mitigation (no download); keep is the exact behaviour.
    CHECK(Resolve().superseded_targets_sweep);
    CHECK(P::Sel(Resolve().resolution, "superseded_targets").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "superseded_targets").mode == 0);
    {
        const auto s = Resolve({{"EDEN_POLICY", "superseded_targets=keep"}});
        CHECK_FALSE(s.superseded_targets_sweep);
        CHECK(s.discard_contained_images);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "superseded_targets").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "superseded_targets").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(gpu_list_reads_auto_text +
                                      ", superseded_targets=keep (origin: EDEN_POLICY; compat; boundary: process)" +
                                      macro_on_back_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "superseded_targets=sweep"}});
        CHECK(s.superseded_targets_sweep);
        CHECK(P::Sel(s.resolution, "superseded_targets").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            gpu_list_reads_auto_text + ", superseded_targets=sweep (origin: EDEN_POLICY; " + superseded_sweep_text +
            macro_on_back_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    CHECK(Resolve({{"EDEN_POLICY", "contained_images=keep"}}).superseded_targets_sweep);
    CHECK(Resolve({{"EDEN_POLICY", "gpu_list_reads=entry"}}).superseded_targets_sweep);
    CHECK(Resolve({{"EDEN_POLICY", "superseded_targets=keep"}}).discard_contained_images);
    for (const char* raw : {"superseded_targets=Keep", "superseded_targets=", "superseded_targets=off",
                            "superseded_targets=0", "superseded_targets=keep,superseded_targets=sweep"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (sweep), with an error.
        CHECK(s.superseded_targets_sweep);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].name == "superseded_targets");
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].modes[0].name == "sweep");
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].modes[1].name == "keep");
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].modes[0].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].modes[1].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("superseded_targets")].parse_alias == nullptr);
}

TEST_CASE("policy macro_on_back: on by default, off and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // video_core/macro_on_back.h: the new default (docs/performance-roadmap.md 0); off is the path of before (the front
    // runs every macro and drains for its reads).
    CHECK(Resolve().macro_on_back == P::MacroOnBack::On);
    CHECK(P::Sel(Resolve().resolution, "macro_on_back").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "macro_on_back").mode == 1);
    const std::string& on_text = macro_on_back_on_text;
    const std::string verify_text = "experimental: experiment: as on, and one call in four is checked against a dry run "
                                    "on the front between two drains; differences are counted and logged; boundary: "
                                    "process)";
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_on_back=on"}});
        CHECK(s.macro_on_back == P::MacroOnBack::On);
        CHECK(s.superseded_targets_sweep);
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "macro_on_back").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "macro_on_back").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", superseded_targets=sweep (origin: default; " + superseded_sweep_text +
                                      ", macro_on_back=on (origin: EDEN_POLICY; " + on_text + buffer_commands_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_on_back=verify"}});
        CHECK(s.macro_on_back == P::MacroOnBack::Verify);
        CHECK(P::Sel(s.resolution, "macro_on_back").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(superseded_sweep_text +
                                                             ", macro_on_back=verify (origin: EDEN_POLICY; " + verify_text +
                                                             buffer_commands_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_on_back=off"}});
        CHECK(s.macro_on_back == P::MacroOnBack::Off);
        CHECK(P::Sel(s.resolution, "macro_on_back").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            superseded_sweep_text + ", macro_on_back=off (origin: EDEN_POLICY; compat; boundary: process)" +
            buffer_commands_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    CHECK(Resolve({{"EDEN_POLICY", "macro_memory_reads=drain"}}).macro_on_back == P::MacroOnBack::On);
    CHECK(Resolve({{"EDEN_POLICY", "superseded_targets=keep"}}).macro_on_back == P::MacroOnBack::On);
    CHECK(Resolve({{"EDEN_POLICY", "macro_on_back=on"}}).macro_memory_reads == P::MacroMemoryReads::Snapshot);
    CHECK(Resolve({{"EDEN_POLICY", "macro_on_back=verify"}}).superseded_targets_sweep);
    for (const char* raw : {"macro_on_back=On", "macro_on_back=", "macro_on_back=drain", "macro_on_back=1",
                            "macro_on_back=on,macro_on_back=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.macro_on_back == P::MacroOnBack::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].name == "macro_on_back");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[1].name == "on");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].modes[2].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("macro_on_back")].parse_alias == nullptr);
}

TEST_CASE("policy buffer_commands: direct by default, staged and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 29 (PD-2 E1): an experiment; direct is the path without the render thread (the runtime
    // records into the scheduler). render_thread=on, the default since draw-path-plan.md 32.215, runs a direct selection
    // staged (the rasterizer says so); with render_thread=off the selection is what runs.
    CHECK(Resolve().buffer_commands == P::BufferCommands::Staged);
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off"}}).buffer_commands == P::BufferCommands::Direct);
    CHECK(P::Sel(Resolve().resolution, "buffer_commands").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "buffer_commands").mode == 0);
    const std::string staged_text = "experimental: experiment: the buffer side of a draw is recorded from a packet replayed "
                                    "in order; A/B against direct owed; boundary: process)";
    const std::string verify_text = "experimental: experiment: as staged, and every replayed packet is compared with the "
                                    "direct calls; differences are counted and logged and the direct result is recorded; "
                                    "boundary: process)";
    const std::string before = ", macro_on_back=on (origin: default; " + macro_on_back_on_text;
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_commands=staged"}});
        CHECK(s.buffer_commands == P::BufferCommands::Staged);
        CHECK(s.macro_on_back == P::MacroOnBack::On);
        CHECK(s.draw_sides_split);
        CHECK_FALSE(s.draw_sides_parallel);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "buffer_commands").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "buffer_commands").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(before + ", buffer_commands=staged (origin: EDEN_POLICY; " + staged_text +
                                      render_thread_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_commands=verify"}});
        CHECK(s.buffer_commands == P::BufferCommands::Verify);
        CHECK(P::Sel(s.resolution, "buffer_commands").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(before + ", buffer_commands=verify (origin: EDEN_POLICY; " +
                                                             verify_text + render_thread_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_commands=direct"}});
        CHECK(s.buffer_commands == P::BufferCommands::Staged);
        CHECK(Resolve({{"EDEN_POLICY", "buffer_commands=direct,render_thread=off"}}).buffer_commands ==
              P::BufferCommands::Direct);
        CHECK(P::Sel(s.resolution, "buffer_commands").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", buffer_commands=direct (origin: EDEN_POLICY; compat; boundary: process)" + render_thread_default));
    }
    // Another entry's mode does not move this one, nor this one another. The refusal of draw_sides=parallel is the
    // runtime's (buffer_commands.h EffectiveMode): the registry keeps both as selected.
    CHECK(Resolve({{"EDEN_POLICY", "macro_on_back=on,render_thread=off"}}).buffer_commands == P::BufferCommands::Direct);
    CHECK(Resolve({{"EDEN_POLICY", "draw_sides=parallel,render_thread=off"}}).buffer_commands ==
          P::BufferCommands::Direct);
    CHECK(Resolve({{"EDEN_POLICY", "buffer_commands=verify"}}).macro_on_back == P::MacroOnBack::On);
    {
        const auto s = Resolve({{"EDEN_POLICY", "buffer_commands=staged,draw_sides=parallel"}});
        CHECK(s.buffer_commands == P::BufferCommands::Staged);
        CHECK(s.draw_sides_parallel);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"buffer_commands=Staged", "buffer_commands=", "buffer_commands=on", "buffer_commands=1",
                            "buffer_commands=staged,buffer_commands=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (direct, run staged by the default render_thread=on), with an error.
        CHECK(P::Sel(s.resolution, "buffer_commands").mode == 0);
        CHECK(s.buffer_commands == P::BufferCommands::Staged);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].name == "buffer_commands");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[0].name == "direct");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[1].name == "staged");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].modes[2].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("buffer_commands")].parse_alias == nullptr);
}

TEST_CASE("policy render_thread: on by default (32.215), off, lent and verify selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 29 (PD-2 E2): on is the default since draw-path-plan.md 32.215; off is the path before (the
    // thread that prepares draws runs them).
    CHECK(Resolve().render_thread == P::RenderThread::On);
    CHECK(P::Sel(Resolve().resolution, "render_thread").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "render_thread").mode == 3);
    const std::string lent_text = "experimental: experiment: every draw runs on the render thread while the preparing "
                                  "thread is parked; A/B against off owed; boundary: process)";
    const std::string verify_text = "experimental: experiment: as lent, and the owner checks of the hand-off run; "
                                    "violations are counted and logged; boundary: process)";
    const std::string before = ", buffer_commands=direct (origin: default; compat; boundary: process)";
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=lent"}});
        CHECK(s.render_thread == P::RenderThread::Lent);
        CHECK(s.buffer_commands == P::BufferCommands::Direct);
        CHECK(s.draw_sides_split);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "render_thread").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "render_thread").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(before + ", render_thread=lent (origin: EDEN_POLICY; " + lent_text +
                                      acquire_answer_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=verify"}});
        CHECK(s.render_thread == P::RenderThread::Verify);
        CHECK(P::Sel(s.resolution, "render_thread").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(before + ", render_thread=verify (origin: EDEN_POLICY; " +
                                                             verify_text + acquire_answer_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=off"}});
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK(P::Sel(s.resolution, "render_thread").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", render_thread=off (origin: EDEN_POLICY; compat; boundary: process)" + acquire_answer_default));
    }
    // Another entry's mode does not move this one, nor this one another. The refusal of draw_sides=parallel is the
    // rasterizer's: the registry keeps both as selected. Every buffer_commands mode goes with every render_thread mode.
    CHECK(Resolve({{"EDEN_POLICY", "buffer_commands=staged"}}).render_thread == P::RenderThread::On);
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=lent"}}).macro_on_back == P::MacroOnBack::On);
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=lent,buffer_commands=verify"}});
        CHECK(s.render_thread == P::RenderThread::Lent);
        CHECK(s.buffer_commands == P::BufferCommands::Verify);
        CHECK(s.resolution.problems.empty());
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=verify,draw_sides=parallel"}});
        CHECK(s.render_thread == P::RenderThread::Verify);
        CHECK(s.draw_sides_parallel);
        CHECK(s.resolution.problems.empty());
    }
    {
        // E4: on implies the split draw and the staged buffer side (a direct buffer_commands runs staged); an explicit
        // verify stays verify.
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=on,draw_sides=legacy"}});
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(P::Sel(s.resolution, "render_thread").mode == 3);
        CHECK(s.buffer_commands == P::BufferCommands::Staged);
        CHECK(s.draw_sides_split);
        CHECK_FALSE(s.draw_sides_parallel);
        CHECK(s.resolution.problems.empty());
        CHECK(Resolve({{"EDEN_POLICY", "render_thread=on,buffer_commands=verify"}}).buffer_commands ==
              P::BufferCommands::Verify);
        CHECK(Resolve({{"EDEN_POLICY", "draw_sides=legacy,render_thread=off"}}).draw_sides_split == false);
        CHECK(Resolve({{"EDEN_POLICY", "render_thread=lent,draw_sides=legacy"}}).draw_sides_split == false);
    }
    for (const char* raw : {"render_thread=Lent", "render_thread=", "render_thread=On", "render_thread=1",
                            "render_thread=lent,render_thread=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.render_thread == P::RenderThread::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("render_thread")].name == "render_thread");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes.size() == 4);
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[1].name == "lent");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[3].name == "on");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[2].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[3].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("render_thread")].default_mode == 3);
    CHECK(P::kEntries[P::IndexOf("render_thread")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("render_thread")].parse_alias == nullptr);
}

TEST_CASE("policy acquire_answer: noted by default (30.7), drain and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 27 (C-3 relaxed) and 30.7: noted is the declared relaxation and the default on the dev;
    // drain is the exact answer (the back drained before the word is read), selectable; verify behaves as drain and
    // counts what noted would have answered.
    CHECK(Resolve().acquire_answer == P::AcquireAnswer::Noted);
    CHECK(P::Sel(Resolve().resolution, "acquire_answer").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "acquire_answer").mode == 1);
    const std::string& noted_text = acquire_answer_noted_text;
    const std::string verify_text =
        "experimental: experiment: as drain, and what noted would answer is checked against the drained word; late, "
        "unlanded and wrong answers are counted and logged; boundary: process)";
    const std::string before = ", render_thread=on (origin: default; " + render_thread_on_text;
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=noted"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Noted);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "acquire_answer").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "acquire_answer").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(before + ", acquire_answer=noted (origin: EDEN_POLICY; " + noted_text +
                                      front_publish_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=verify"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Verify);
        CHECK(P::Sel(s.resolution, "acquire_answer").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(before + ", acquire_answer=verify (origin: EDEN_POLICY; " +
                                                             verify_text + front_publish_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=drain"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Drain);
        CHECK(P::Sel(s.resolution, "acquire_answer").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", acquire_answer=drain (origin: EDEN_POLICY; compat; boundary: process)" + front_publish_default));
    }
    // Another entry's mode does not move this one, nor this one another; the old name stays an unknown policy.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=lent"}}).acquire_answer == P::AcquireAnswer::Noted);
    CHECK(Resolve({{"EDEN_POLICY", "acquire_answer=drain"}}).front_publish == P::FrontPublish::BackIdle);
    CHECK(Resolve({{"EDEN_POLICY", "acquire_answer=noted"}}).render_thread == P::RenderThread::On);
    CHECK(Resolve({{"EDEN_POLICY", "acquire_answer=noted"}}).native_acquire_fences == P::NativeAcquireFences::Idle);
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=noted,native_acquire_fences=quiet"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Noted);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Quiet);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"acquire_answer=Noted", "acquire_answer=", "acquire_answer=snapshot", "acquire_answer=1",
                            "acquire_answer=noted,acquire_answer=verify", "native_acquire_answer=noted"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (noted), with an error.
        CHECK(s.acquire_answer == P::AcquireAnswer::Noted);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].name == "acquire_answer");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[0].name == "drain");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[1].name == "noted");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].modes[2].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("acquire_answer")].parse_alias == nullptr);
}

TEST_CASE("policy front_publish: back-idle by default (30.7), batch selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // video_core/ring_publish.h and 30.7: back-idle (the default on the dev) also publishes 8 words to a back that
    // waits; batch is the former behaviour, selectable.
    CHECK(Resolve().front_publish == P::FrontPublish::BackIdle);
    CHECK(P::Sel(Resolve().resolution, "front_publish").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "front_publish").mode == 1);
    const std::string& idle_text = front_publish_idle_text;
    const std::string before = ", acquire_answer=noted (origin: default; " + acquire_answer_noted_text;
    {
        const auto s = Resolve({{"EDEN_POLICY", "front_publish=back-idle"}});
        CHECK(s.front_publish == P::FrontPublish::BackIdle);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "front_publish").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "front_publish").mode == 1);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(before + ", front_publish=back-idle (origin: EDEN_POLICY; " + idle_text +
                                      gpu_thread_placement_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "front_publish=batch"}});
        CHECK(s.front_publish == P::FrontPublish::Batch);
        CHECK(P::Sel(s.resolution, "front_publish").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", front_publish=batch (origin: EDEN_POLICY; compat; boundary: process)" + gpu_thread_placement_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    CHECK(Resolve({{"EDEN_POLICY", "acquire_answer=drain"}}).front_publish == P::FrontPublish::BackIdle);
    CHECK(Resolve({{"EDEN_POLICY", "front_publish=batch"}}).acquire_answer == P::AcquireAnswer::Noted);
    for (const char* raw : {"front_publish=Back-idle", "front_publish=", "front_publish=idle", "front_publish=1",
                            "front_publish=batch,front_publish=back-idle"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (back-idle), with an error.
        CHECK(s.front_publish == P::FrontPublish::BackIdle);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("front_publish")].name == "front_publish");
    CHECK(P::kEntries[P::IndexOf("front_publish")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("front_publish")].modes[0].name == "batch");
    CHECK(P::kEntries[P::IndexOf("front_publish")].modes[1].name == "back-idle");
    CHECK(P::kEntries[P::IndexOf("front_publish")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("front_publish")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("front_publish")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("front_publish")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("front_publish")].parse_alias == nullptr);
}

TEST_CASE("policy gpu_thread_placement: pin by default (32.215), off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 34: off leaves the threads to the system; pin is the default since draw-path-plan.md 32.215
    // (Windows only: elsewhere the placement says once that nothing is placed).
    CHECK(Resolve().gpu_thread_placement_pin);
    CHECK(P::Sel(Resolve().resolution, "gpu_thread_placement").mode == 1);
    CHECK(P::Sel(Resolve().resolution, "gpu_thread_placement").origin == M::Origin::Default);
    const std::string before = ", front_publish=back-idle (origin: default; " + front_publish_idle_text;
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_thread_placement=pin"}});
        CHECK(s.gpu_thread_placement_pin);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_thread_placement").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "gpu_thread_placement").mode == 1);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", gpu_thread_placement=pin (origin: EDEN_POLICY; " + gpu_thread_placement_pin_text +
            capture_compat_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_thread_placement=off"}});
        CHECK_FALSE(s.gpu_thread_placement_pin);
        CHECK(P::Sel(s.resolution, "gpu_thread_placement").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", gpu_thread_placement=off (origin: EDEN_POLICY; compat; boundary: process)" +
            capture_compat_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    CHECK(Resolve({{"EDEN_POLICY", "front_publish=batch"}}).gpu_thread_placement_pin);
    CHECK(Resolve({{"EDEN_POLICY", "gpu_thread_placement=pin"}}).front_publish == P::FrontPublish::BackIdle);
    CHECK(Resolve({{"EDEN_POLICY", "gpu_thread_placement=off"}}).render_thread == P::RenderThread::On);
    for (const char* raw : {"gpu_thread_placement=Pin", "gpu_thread_placement=", "gpu_thread_placement=on",
                            "gpu_thread_placement=1", "gpu_thread_placement=pin,gpu_thread_placement=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.gpu_thread_placement_pin); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].name == "gpu_thread_placement");
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].modes[1].name == "pin");
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("gpu_thread_placement")].parse_alias == nullptr);
}

TEST_CASE("policy capture_compat: off by default, on overrides multi-thread policies; no alias", "[policy-pure]") {
    // docs/measurement.md 5: off changes nothing; on disables capture-conflicting features and multi-thread modes.
    CHECK_FALSE(Resolve().capture_compat);
    CHECK(P::Sel(Resolve().resolution, "capture_compat").origin == M::Origin::Default);
    const std::string before = ", gpu_thread_placement=pin (origin: default; " + gpu_thread_placement_pin_text;
    {
        const auto s = Resolve({{"EDEN_POLICY", "capture_compat=on"}});
        CHECK(s.capture_compat);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "capture_compat").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "capture_compat").mode == 1);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", capture_compat=on (origin: EDEN_POLICY; experimental: diagnostic: disables fastmem, "
                     "descriptor_buffer, aftermath, validation, async_presentation, async_shaders, vk_pipeline_cache, "
                     "render_thread, draw_sides=parallel and gpu_thread_placement=pin for capture; boundary: process)" +
            macro_query_reads_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "capture_compat=off"}});
        CHECK_FALSE(s.capture_compat);
        CHECK(P::Sel(s.resolution, "capture_compat").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", capture_compat=off (origin: EDEN_POLICY; compat; boundary: process)" + macro_query_reads_default));
    }
    // capture_compat=on forces render_thread=Off, draw_sides_parallel=false (keeping split), and gpu_thread_placement_pin=false;
    // also over the defaults (render_thread=on and gpu_thread_placement=pin since draw-path-plan.md 32.215).
    {
        const auto s = Resolve({{"EDEN_POLICY", "capture_compat=on"}});
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK(s.buffer_commands == P::BufferCommands::Direct);
        CHECK_FALSE(s.gpu_thread_placement_pin);
    }
    {
        const auto s = Resolve({
            {"EDEN_POLICY", "capture_compat=on,render_thread=on,draw_sides=parallel,gpu_thread_placement=pin"},
        });
        CHECK(s.capture_compat);
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK(s.buffer_commands == P::BufferCommands::Direct);
        CHECK(s.draw_sides_split);
        CHECK_FALSE(s.draw_sides_parallel);
        CHECK_FALSE(s.gpu_thread_placement_pin);
    }
    for (const char* raw : {"capture_compat=On", "capture_compat=", "capture_compat=1",
                            "capture_compat=on,capture_compat=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK_FALSE(s.capture_compat); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("capture_compat")].name == "capture_compat");
    CHECK(P::kEntries[P::IndexOf("capture_compat")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("capture_compat")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("capture_compat")].modes[1].name == "on");
    CHECK(P::kEntries[P::IndexOf("capture_compat")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("capture_compat")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("capture_compat")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("capture_compat")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("capture_compat")].parse_alias == nullptr);
}

TEST_CASE("policy macro_query_reads: stale by default (32.215), exact selectable; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 32.20 item 3 (PD2-E5-M1): stale is the relaxed read of a counter report by a macro, the
    // default since draw-path-plan.md 32.215 (with render_thread=on, the only mode it acts with).
    CHECK(Resolve().macro_query_reads_stale);
    CHECK(P::Sel(Resolve().resolution, "macro_query_reads").mode == 1);
    CHECK(P::Sel(Resolve().resolution, "macro_query_reads").origin == M::Origin::Default);
    const std::string before = ", capture_compat=off (origin: default; compat; boundary: process)";
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_query_reads=stale"}});
        CHECK(s.macro_query_reads_stale);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "macro_query_reads").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "macro_query_reads").mode == 1);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", macro_query_reads=stale (origin: EDEN_POLICY; " + macro_query_reads_stale_text +
            uniform_stream_reuse_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_query_reads=exact"}});
        CHECK_FALSE(s.macro_query_reads_stale);
        CHECK(P::Sel(s.resolution, "macro_query_reads").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", macro_query_reads=exact (origin: EDEN_POLICY; compat; boundary: process)" +
            uniform_stream_reuse_default));
    }
    // It moves no other entry, and no other entry moves it (not even capture_compat: the rasterizer says it is inactive).
    CHECK(Resolve({{"EDEN_POLICY", "macro_query_reads=exact"}}).render_thread == P::RenderThread::On);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "render_thread=on,macro_query_reads=exact"}}).macro_query_reads_stale);
    // render_thread=off leaves stale selected; the rasterizer says it is inactive and the reads stay exact.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off"}}).macro_query_reads_stale);
    CHECK(Resolve({{"EDEN_POLICY", "capture_compat=on,macro_query_reads=stale"}}).macro_query_reads_stale);
    for (const char* raw : {"macro_query_reads=Stale", "macro_query_reads=", "macro_query_reads=on",
                            "macro_query_reads=stale,macro_query_reads=exact"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.macro_query_reads_stale); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].name == "macro_query_reads");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[0].name == "exact");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[1].name == "stale");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].parse_alias == nullptr);
}

TEST_CASE("policy uniform_stream_reuse: off by default, four selectable modes; no alias", "[policy-pure]") {
    CHECK(Resolve().uniform_stream_reuse == P::UniformStreamReuse::Off);
    CHECK(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=keep"}}).uniform_stream_reuse ==
          P::UniformStreamReuse::Keep);
    CHECK(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=keep-verify"}}).uniform_stream_reuse ==
          P::UniformStreamReuse::KeepVerify);
    CHECK(P::Sel(Resolve().resolution, "uniform_stream_reuse").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=on"}}).uniform_stream_reuse == P::UniformStreamReuse::On);
    CHECK(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=verify"}}).uniform_stream_reuse ==
          P::UniformStreamReuse::Verify);
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_stream_reuse=on"}});
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "uniform_stream_reuse").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", uniform_stream_reuse=on (origin: EDEN_POLICY; " +
                                                             uniform_stream_reuse_on_text + geometry_bind_memo_default));
    }
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=verify"}}), {}, settings)[0].text.ends_with(
        ", uniform_stream_reuse=verify (origin: EDEN_POLICY; experimental: diagnostic: binds as off and compares what on "
        "would reuse with the guest's bytes; boundary: process)" +
        geometry_bind_memo_default));
    // Another entry's mode does not move this one.
    CHECK(Resolve({{"EDEN_POLICY", "macro_query_reads=stale"}}).uniform_stream_reuse == P::UniformStreamReuse::Off);
    for (const char* raw : {"uniform_stream_reuse=On", "uniform_stream_reuse=", "uniform_stream_reuse=1",
                            "uniform_stream_reuse=on,uniform_stream_reuse=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.uniform_stream_reuse == P::UniformStreamReuse::Off); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].name == "uniform_stream_reuse");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes.size() == 5);
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[1].name == "on");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[3].name == "keep");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[4].name == "keep-verify");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("uniform_stream_reuse")].parse_alias == nullptr);
}

TEST_CASE("policy geometry_bind_memo: on by default, off and verify selectable; no alias", "[policy-pure]") {
    CHECK(Resolve().geometry_bind_memo == P::GeometryBindMemo::On);
    CHECK(P::Sel(Resolve().resolution, "geometry_bind_memo").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "geometry_bind_memo=off"}}).geometry_bind_memo == P::GeometryBindMemo::Off);
    CHECK(Resolve({{"EDEN_POLICY", "geometry_bind_memo=verify"}}).geometry_bind_memo == P::GeometryBindMemo::Verify);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "geometry_bind_memo=off"}}), {}, settings)[0].text.ends_with(
        ", geometry_bind_memo=off (origin: EDEN_POLICY; compat; boundary: process)" + collector_reach_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "geometry_bind_memo=verify"}}), {}, settings)[0].text.ends_with(
        ", geometry_bind_memo=verify (origin: EDEN_POLICY; experimental: diagnostic: computes as off and compares what "
        "on would keep or skip; boundary: process)" + collector_reach_default));
    CHECK(Resolve({{"EDEN_POLICY", "uniform_stream_reuse=on"}}).geometry_bind_memo == P::GeometryBindMemo::On);
    CHECK(Resolve({{"EDEN_POLICY", "geometry_bind_memo=off"}}).uniform_stream_reuse == P::UniformStreamReuse::Off);
    for (const char* raw : {"geometry_bind_memo=On", "geometry_bind_memo=", "geometry_bind_memo=1",
                            "geometry_bind_memo=on,geometry_bind_memo=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.geometry_bind_memo == P::GeometryBindMemo::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].name == "geometry_bind_memo");
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].modes[2].name == "verify");
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("geometry_bind_memo")].alias.empty());
}

TEST_CASE("policy collector_reach: skip-free by default, legacy selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().collector_reach_skip_free);
    CHECK(P::Sel(Resolve().resolution, "collector_reach").origin == M::Origin::Default);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}).collector_reach_skip_free);
    CHECK(Resolve({{"EDEN_POLICY", "collector_reach=skip-free"}}).collector_reach_skip_free);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}), {}, settings)[0].text.ends_with(
        ", collector_reach=legacy (origin: EDEN_POLICY; compat; boundary: process)" + front_wake_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "collector_reach=skip-free"}}), {}, settings)[0].text.ends_with(
        ", collector_reach=skip-free (origin: EDEN_POLICY; " + collector_reach_skip_free_text + front_wake_default));
    // Another entry's mode does not move this one, and this one does not move another.
    CHECK(Resolve({{"EDEN_POLICY", "geometry_bind_memo=off"}}).collector_reach_skip_free);
    CHECK(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}).geometry_bind_memo == P::GeometryBindMemo::On);
    for (const char* raw : {"collector_reach=Legacy", "collector_reach=", "collector_reach=1",
                            "collector_reach=legacy,collector_reach=skip-free"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.collector_reach_skip_free);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("collector_reach")].name == "collector_reach");
    CHECK(P::kEntries[P::IndexOf("collector_reach")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("collector_reach")].modes[0].name == "skip-free");
    CHECK(P::kEntries[P::IndexOf("collector_reach")].modes[1].name == "legacy");
    CHECK(P::kEntries[P::IndexOf("collector_reach")].modes[0].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("collector_reach")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("collector_reach")].alias.empty());
}

TEST_CASE("policy messages: exact default block and levels", "[policy-pure]") {
    CHECK(P::Describe(Resolve(), {}, settings) ==
          std::vector<M::Message>{
              {M::Level::Info, effective_default},
              {M::Level::Info, settings_default},
              {M::Level::Info,
               "[Policy] changing a policy needs a restart of the process (boundary: process)"}});
}

TEST_CASE("policy messages: alias selection and preference", "[policy-pure]") {
    const auto lines = P::Describe(
        Resolve({{"EDEN_DIRTY_GRAIN", "64"}, {"EDEN_HELD_WRITE_MERGE", "0"}}), {}, settings);
    REQUIRE(lines.size() == 5);
    CHECK(lines[0] ==
          M::Message{M::Level::Info,
                     "[Policy] effective: held_write_grain=legacy-64 (origin: EDEN_DIRTY_GRAIN; "
                     "compat: known neighbour-byte loss; boundary: process), held_write_merge=off "
                     "(origin: EDEN_HELD_WRITE_MERGE; compat; boundary: process)" +
                         contained_default});
    CHECK(lines[1] == M::Message{M::Level::Info, "[Policy] EDEN_DIRTY_GRAIN is an alias; prefer "
                                                 "EDEN_POLICY=held_write_grain=legacy-64"});
    CHECK(
        lines[2] ==
        M::Message{
            M::Level::Info,
            "[Policy] EDEN_HELD_WRITE_MERGE is an alias; prefer EDEN_POLICY=held_write_merge=off"});
}

TEST_CASE("policy messages: Policy provenance and new grain text", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_POLICY", "held_write_grain=grain-4,held_write_merge=off"}});
    const auto lines = P::Describe(s, {}, settings);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] ==
          M::Message{
              M::Level::Info,
              "[Policy] effective: held_write_grain=grain-4 (origin: EDEN_POLICY; experimental: "
              "mitigation: G below 4 B or misaligned remains; boundary: process), "
              "held_write_merge=off (origin: EDEN_POLICY; compat; boundary: process)" +
                  contained_default});
    CHECK(P::LegacyGrainLine(s) ==
          M::Message{M::Level::Info,
                     "held_write_grain = grain-4 (origin: EDEN_POLICY; grain 4 B, transformation "
                     "128 B; mitigation: G below 4 B or misaligned remains)"});
}

TEST_CASE("policy messages: rejected alias stays ERROR with a Policy override", "[policy-pure]") {
    const auto lines = P::Describe(
        Resolve({{"EDEN_DIRTY_GRAIN", "8"}, {"EDEN_POLICY", "held_write_grain=legacy-64"}}), {},
        settings);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].level == M::Level::Error);
    CHECK(lines[0].text.find("EDEN_DIRTY_GRAIN='8'") != std::string::npos);
    CHECK(lines[1].text == "[Policy] effective: held_write_grain=legacy-64 (origin: EDEN_POLICY; "
                           "compat: known neighbour-byte loss; boundary: process), "
                           "held_write_merge=on (origin: default; compat; boundary: process)" +
                               contained_default);
    for (const auto& line : lines) {
        CHECK(line.text.find("default kept") == std::string::npos);
    }
}

TEST_CASE("policy messages: observed raw flags the removed experiment",
          "[policy-pure]") {
    const Env env{{"EDEN_GPU_SPLIT", "x"},
                  {"EDEN_FLUSH_DRAWS", "256"},
                  {"EDEN_CPU_WRITE_PAGES", "8"},
                  {"EDEN_GPU_SPLITT", "2"}};
    const auto lines = P::Describe(Resolve(), P::CollectObserved(Reader(env)), settings);
    REQUIRE(lines.size() == 4);
    CHECK(lines[1] ==
          M::Message{M::Level::Info,
                     "[Policy] observed (raw values, effect not interpreted; not owned by "
                     "registry): EDEN_GPU_SPLIT=x, EDEN_FLUSH_DRAWS=256, EDEN_CPU_WRITE_PAGES=8 "
                     "(removed rejected experiment; no effect)"});
}

TEST_CASE("policy messages: raw empty and trailing space keep observation order", "[policy-pure]") {
    const Env env{{"EDEN_GPU_SPLIT", ""}, {"EDEN_FLUSH_DRAWS", " "}, {"EDEN_MME_JIT", "0"}};
    const auto lines = P::Describe(Resolve(), P::CollectObserved(Reader(env)), settings);
    REQUIRE(lines.size() == 4);
    CHECK(lines[1].text == "[Policy] observed (raw values, effect not interpreted; not owned by "
                           "registry): EDEN_GPU_SPLIT=, EDEN_FLUSH_DRAWS= , EDEN_MME_JIT=0");
}

TEST_CASE("policy messages: second game changes observations and Settings only", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_POLICY", "held_write_grain=legacy-64"}});
    const auto first = P::Describe(s, {}, settings);
    const auto second = P::Describe(s, {{"EDEN_GPU_SPLIT", "0"}}, {"Low", "Safe", true, "Null"});
    CHECK(first[0] == second[0]);
    REQUIRE(second.size() == 4);
    CHECK(second[2] ==
          M::Message{M::Level::Info,
                     "[Policy] settings at start: gpu_accuracy=Low, dma_accuracy=Safe, "
                     "disable_buffer_reorder=true, renderer_backend=Null; the split and the "
                     "accuracy level can change while the game runs"});
}

// Each hidden case runs in its own clean process. No reset/setter exists in production.
TEST_CASE("policy process: externally expected session values", "[.policy-process][policy-e2e]") {
    const char* grain = std::getenv("POLICY_EXPECT_GRAIN");
    const char* merge = std::getenv("POLICY_EXPECT_MERGE");
    const char* origin = std::getenv("POLICY_EXPECT_ORIGIN");
    const char* errors = std::getenv("POLICY_EXPECT_ERRORS");
    REQUIRE(grain);
    REQUIRE(merge);
    REQUIRE(origin);
    REQUIRE(errors);
    const auto& s = P::Session();
    CHECK(Core::DirtyGrainBytes(s.held_write_grain.grain) == std::stoul(grain));
    CHECK(s.held_write_merge == (std::string{merge} == "1"));
    CHECK(VideoCommon::SessionHeldWriteMerge() == (std::string{merge} == "1"));
    CHECK(PolicyPeerMerge() == (std::string{merge} == "1"));
    CHECK(static_cast<int>(s.held_write_grain.origin) == std::stoi(origin));
    size_t count = 0;
    for (const auto& p : s.resolution.problems) {
        if (p.level == M::Level::Error) {
            ++count;
        }
    }
    CHECK(count == std::stoul(errors));
    CHECK(PolicySessionPeer() == &s);
    CHECK(&Core::SessionHeldWriteGrain() == &s.held_write_grain);
    CHECK(Core::DirtyGrainBytes(Core::SessionDirtyGrain()) == std::stoul(grain));
    Core::GPUDirtyMemoryManager manager;
    CHECK(Core::DirtyGrainBytes(manager.Grain()) == std::stoul(grain));
    CHECK(PolicyPeerGrainBytes() == std::stoul(grain));
}

TEST_CASE("policy process: shared capture D2 across translation units",
          "[.policy-process][policy-capture]") {
    REQUIRE(Core::SessionDirtyGrain() ==
            Core::DirtyGrain::B64); // first access via the real grain wrapper
    const auto& s = P::Session();
    REQUIRE(s.held_write_grain.grain == Core::DirtyGrain::B64);
    REQUIRE(s.held_write_merge);
    const auto lines = P::Describe(s, {}, settings);
    SetEnv("EDEN_DIRTY_GRAIN", "4");
    SetEnv("EDEN_HELD_WRITE_MERGE", "0");
    SetEnv("EDEN_POLICY", "held_write_grain=grain-4,held_write_merge=off");
    CHECK(&P::Session() == &s);
    CHECK(PolicySessionPeer() == &s);
    CHECK(P::Session().held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(PolicySessionPeer()->held_write_merge);
    CHECK(
        VideoCommon::SessionHeldWriteMerge()); // first merge consumer after the environment changed
    CHECK(PolicyPeerMerge());
    CHECK(P::Describe(P::Session(), {}, settings) == lines);
    CHECK(Core::SessionDirtyGrain() == Core::DirtyGrain::B64);
    CHECK(PolicyPeerGrainBytes() == 64);
    Core::GPUDirtyMemoryManager later;
    CHECK(later.Grain() == Core::DirtyGrain::B64);
}

TEST_CASE("policy: NonDefault lists only the policies off their default mode", "[policy-pure]") {
    CHECK(M::NonDefault(P::kEntries, Resolve().resolution).empty());
    const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=cut,native_table_pointers=off"}});
    CHECK(M::NonDefault(P::kEntries, s.resolution) == "native_table_pointers=off, gpu_list_reads=cut");
    // Explicitly selecting the default mode is not "not at default".
    const auto same = Resolve({{"EDEN_POLICY", "gpu_list_reads=auto"}});
    CHECK(M::NonDefault(P::kEntries, same.resolution).empty());
    // docs/draw-path-plan.md 32.215: the new base is the default (tools/windows/vibeden.profiles.psd1 "base-nova" names it
    // and lists nothing off the default); the profile "antigo" sets the eleven back to their old defaults.
    const auto nova = Resolve({{"EDEN_POLICY",
                                "gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,"
                                "gpu_written_lists=indirect,front_wake=event,acquire_equal=latched,"
                                "front_release_notes=all,qmd_read=inline,native_acquire_fences=idle,"
                                "native_read_back=trap-early,inline_upload_runs=run"}});
    CHECK(nova.resolution.problems.empty());
    CHECK(M::NonDefault(P::kEntries, nova.resolution).empty());
    const auto antigo = Resolve({{"EDEN_POLICY",
                                  "gpu_thread_placement=off,render_thread=off,macro_query_reads=exact,"
                                  "gpu_written_lists=cut,front_wake=sleep,acquire_equal=drain,"
                                  "front_release_notes=inline,qmd_read=flush,native_acquire_fences=quiet,"
                                  "native_read_back=fence,inline_upload_runs=word"}});
    CHECK(antigo.resolution.problems.empty());
    CHECK(M::NonDefault(P::kEntries, antigo.resolution) ==
          "native_acquire_fences=quiet, gpu_written_lists=cut, render_thread=off, gpu_thread_placement=off, "
          "macro_query_reads=exact, front_wake=sleep, acquire_equal=drain, front_release_notes=inline, qmd_read=flush, "
          "native_read_back=fence, inline_upload_runs=word");
    CHECK(antigo.render_thread == P::RenderThread::Off);
    CHECK(antigo.buffer_commands == P::BufferCommands::Direct);
    CHECK_FALSE(antigo.gpu_thread_placement_pin);
    CHECK_FALSE(antigo.macro_query_reads_stale);
    CHECK(antigo.gpu_written_lists_cut);
    CHECK_FALSE(antigo.gpu_written_lists_indirect);
    CHECK_FALSE(antigo.front_wake_event);
    CHECK_FALSE(antigo.acquire_equal_latched);
    CHECK_FALSE(antigo.front_release_notes_all);
    CHECK(antigo.qmd_read == P::QmdRead::Flush);
    CHECK(antigo.native_acquire_fences == P::NativeAcquireFences::Quiet);
    CHECK(antigo.native_read_back == P::NativeReadBack::Fence);
    CHECK(antigo.inline_upload_runs == P::InlineUploadRuns::Word);
    CHECK_FALSE(antigo.release_landing_fenced); // SL-2 stays at-once in both bases
    // A bad registry says so instead of an empty list that reads as "default".
    M::Resolution broken;
    broken.registry_errors.push_back("x");
    CHECK(M::NonDefault(P::kEntries, broken) == "invalid registry");
}

TEST_CASE("policy front_wake: event by default (32.215), sleep selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().front_wake_event);
    CHECK(P::Sel(Resolve().resolution, "front_wake").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "front_wake=event"}}).front_wake_event);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "front_wake=sleep"}}).front_wake_event);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "front_wake=event"}}), {}, settings)[0].text.ends_with(
        ", front_wake=event (origin: EDEN_POLICY; " + front_wake_event_text + release_landing_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "front_wake=sleep"}}), {}, settings)[0].text.ends_with(
        ", front_wake=sleep (origin: EDEN_POLICY; compat; boundary: process)" + release_landing_default));
    CHECK(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}).front_wake_event);
    for (const char* raw : {"front_wake=Event", "front_wake=", "front_wake=1", "front_wake=event,front_wake=sleep"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.front_wake_event);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("front_wake")].name == "front_wake");
    CHECK(P::kEntries[P::IndexOf("front_wake")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("front_wake")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("front_wake")].alias.empty());
}

TEST_CASE("policy release_landing: at-once by default, fenced selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK_FALSE(Resolve().release_landing_fenced);
    CHECK(P::Sel(Resolve().resolution, "release_landing").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "release_landing=fenced"}}).release_landing_fenced);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "release_landing=fenced"}}), {}, settings)[0].text.ends_with(
        ", release_landing=fenced (origin: EDEN_POLICY; experimental: experiment SL-2: a release marked as a fence lands "
        "behind a fence of its own, after the downloads before it; the unmet acquire does not wait for the GPU; off by "
        "default; boundary: process)" + acquire_equal_default));
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "front_wake=event"}}).release_landing_fenced);
    CHECK_FALSE(Resolve().release_landing_fenced); // SL-2 is not part of the new base (32.201, 32.215)
    for (const char* raw : {"release_landing=Fenced", "release_landing=", "release_landing=1",
                            "release_landing=fenced,release_landing=at-once"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK_FALSE(s.release_landing_fenced);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("release_landing")].name == "release_landing");
    CHECK(P::kEntries[P::IndexOf("release_landing")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("release_landing")].alias.empty());
}

TEST_CASE("policy acquire_equal: latched by default (32.215), drain selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().acquire_equal_latched);
    CHECK(P::Sel(Resolve().resolution, "acquire_equal").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "acquire_equal=latched"}}).acquire_equal_latched);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "acquire_equal=latched"}}), {}, settings)[0].text.ends_with(
        ", acquire_equal=latched (origin: EDEN_POLICY; " + acquire_equal_latched_text + front_release_notes_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "acquire_equal=drain"}}), {}, settings)[0].text.ends_with(
        ", acquire_equal=drain (origin: EDEN_POLICY; compat; boundary: process)" + front_release_notes_default));
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "acquire_equal=drain"}}).acquire_equal_latched);
    CHECK(Resolve({{"EDEN_POLICY", "release_landing=fenced"}}).acquire_equal_latched);
    for (const char* raw : {"acquire_equal=Latched", "acquire_equal=", "acquire_equal=1",
                            "acquire_equal=latched,acquire_equal=drain"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.acquire_equal_latched);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("acquire_equal")].name == "acquire_equal");
    CHECK(P::kEntries[P::IndexOf("acquire_equal")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("acquire_equal")].alias.empty());
}

TEST_CASE("policy front_release_notes: all by default (32.215), inline selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().front_release_notes_all);
    CHECK(P::Sel(Resolve().resolution, "front_release_notes").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "front_release_notes=all"}}).front_release_notes_all);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "front_release_notes=all"}}), {}, settings)[0].text.ends_with(
        ", front_release_notes=all (origin: EDEN_POLICY; " + front_release_notes_all_text + qmd_read_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "front_release_notes=inline"}}), {}, settings)[0].text.ends_with(
        ", front_release_notes=inline (origin: EDEN_POLICY; compat; boundary: process)" + qmd_read_default));
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "front_release_notes=inline"}}).front_release_notes_all);
    CHECK(Resolve({{"EDEN_POLICY", "release_landing=fenced"}}).front_release_notes_all);
    for (const char* raw : {"front_release_notes=All", "front_release_notes=", "front_release_notes=1",
                            "front_release_notes=all,front_release_notes=inline"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.front_release_notes_all);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("front_release_notes")].name == "front_release_notes");
    CHECK(P::kEntries[P::IndexOf("front_release_notes")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("front_release_notes")].alias.empty());
}

TEST_CASE("policy qmd_read: inline by default (32.215), flush, direct and verify selectable, said in the effective line; "
          "no alias",
          "[policy-pure]") {
    CHECK(Resolve().qmd_read == P::QmdRead::Inline);
    CHECK(P::Sel(Resolve().resolution, "qmd_read").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "qmd_read=inline"}}).qmd_read == P::QmdRead::Inline);
    CHECK(Resolve({{"EDEN_POLICY", "qmd_read=direct"}}).qmd_read == P::QmdRead::Direct);
    CHECK(Resolve({{"EDEN_POLICY", "qmd_read=verify"}}).qmd_read == P::QmdRead::Verify);
    CHECK(Resolve({{"EDEN_POLICY", "qmd_read=flush"}}).qmd_read == P::QmdRead::Flush);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "qmd_read=inline"}}), {}, settings)[0].text.ends_with(
        ", qmd_read=inline (origin: EDEN_POLICY; " + qmd_read_inline_text + native_read_back_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "qmd_read=flush"}}), {}, settings)[0].text.ends_with(
        ", qmd_read=flush (origin: EDEN_POLICY; compat; boundary: process)" + native_read_back_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "qmd_read=direct"}}), {}, settings)[0].text.ends_with(
        ", qmd_read=direct (origin: EDEN_POLICY; experimental: experiment QR-1, relaxed: as inline, and the other QMDs are "
        "read from guest memory without the flush of the GPU-modified region (no wait for the GPU); a field the GPU wrote "
        "and that was not downloaded yet reads stale; off by default; boundary: process)" +
        native_read_back_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "qmd_read=verify"}}), {}, settings)[0].text.ends_with(
        ", qmd_read=verify (origin: EDEN_POLICY; experimental: experiment QR-1: reads the way of direct and of flush, "
        "counts and logs the differences per scope, uses the flushing read (as flush); boundary: process)" +
        native_read_back_default));
    // The other policies do not move it, and it moves no other.
    CHECK(Resolve({{"EDEN_POLICY", "front_release_notes=inline"}}).qmd_read == P::QmdRead::Inline);
    CHECK(Resolve({{"EDEN_POLICY", "qmd_read=direct"}}).front_release_notes_all);
    for (const char* raw : {"qmd_read=Direct", "qmd_read=", "qmd_read=1", "qmd_read=direct,qmd_read=flush"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.qmd_read == P::QmdRead::Inline);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("qmd_read")].name == "qmd_read");
    CHECK(P::kEntries[P::IndexOf("qmd_read")].modes.size() == 4);
    CHECK(P::kEntries[P::IndexOf("qmd_read")].modes[0].name == "flush");
    CHECK(P::kEntries[P::IndexOf("qmd_read")].modes[1].name == "inline");
    CHECK(P::kEntries[P::IndexOf("qmd_read")].modes[2].name == "direct");
    CHECK(P::kEntries[P::IndexOf("qmd_read")].modes[3].name == "verify");
    CHECK(P::kEntries[P::IndexOf("qmd_read")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("qmd_read")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("qmd_read")].parse_alias == nullptr);
}

TEST_CASE("policy native_read_back: trap-early by default (32.215), fence and trap selectable, said in the effective "
          "line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve().resolution.problems.empty());
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap"}}).native_read_back == P::NativeReadBack::Trap);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}).native_read_back == P::NativeReadBack::Fence);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap (origin: EDEN_POLICY; experimental: experiment: native channels copy GPU-written buffer "
        "data back when the guest reads an armed page, not at fences; off by default; boundary: process)" +
        inline_upload_runs_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=fence (origin: EDEN_POLICY; compat; boundary: process)" + inline_upload_runs_default));
    // The policies of its measuring arm do not move it, and it moves none of them (fence leaves idle selected: the
    // puller makes it quiet, 32.202).
    CHECK(Resolve({{"EDEN_POLICY", "native_acquire_fences=quiet,render_thread=off"}}).native_read_back ==
          P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}).native_acquire_fences == P::NativeAcquireFences::Idle);
    for (const char* raw : {"native_read_back=Trap", "native_read_back=", "native_read_back=1",
                            "native_read_back=trap,native_read_back=fence"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_read_back == P::NativeReadBack::TrapEarly);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_read_back")].name == "native_read_back");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes.size() == 5);
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[0].name == "fence");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[1].name == "trap");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[2].name == "trap-async");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[3].name == "trap-early");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[4].name == "trap-early-check");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].default_mode == 3);
    CHECK(P::kEntries[P::IndexOf("native_read_back")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_read_back")].parse_alias == nullptr);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::Fence)} == P::kEntries[P::IndexOf("native_read_back")].modes[0].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::Trap)} == P::kEntries[P::IndexOf("native_read_back")].modes[1].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::TrapAsync)} == P::kEntries[P::IndexOf("native_read_back")].modes[2].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::TrapEarly)} == P::kEntries[P::IndexOf("native_read_back")].modes[3].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::TrapEarlyCheck)} == P::kEntries[P::IndexOf("native_read_back")].modes[4].name);
}

TEST_CASE("policy native_read_back: runs as fence outside Vulkan, as selected on it", "[policy-pure]") {
    // docs/draw-path-plan.md 32.216 (D6): only the Vulkan rasterizer lands what a read trap asks for; elsewhere no trap is
    // armed, and with fence in effect native_acquire_fences=idle falls back to quiet (32.202).
    for (const auto mode : {P::NativeReadBack::Fence, P::NativeReadBack::Trap, P::NativeReadBack::TrapAsync,
                            P::NativeReadBack::TrapEarly, P::NativeReadBack::TrapEarlyCheck}) {
        INFO(P::NativeReadBackName(mode));
        CHECK(P::NativeReadBackOnBackend(mode, true) == mode);
        CHECK(P::NativeReadBackOnBackend(mode, false) == P::NativeReadBack::Fence);
        CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBackOnBackend(mode, false)));
    }
    // The default, as the session resolves it, takes the traps on Vulkan only.
    CHECK(P::NativeReadBackTraps(P::NativeReadBackOnBackend(Resolve().native_read_back, true)));
    CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBackOnBackend(Resolve().native_read_back, false)));
}

TEST_CASE("policy native_read_back: trap-async selectable, takes the traps, said in the effective line", "[policy-pure]") {
    // docs/draw-path-plan.md 32.186 step 2.
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-async"}}).native_read_back == P::NativeReadBack::TrapAsync);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-async"}}).resolution.problems.empty());
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap-async"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap-async (origin: EDEN_POLICY; experimental: experiment: as trap, the reading guest thread "
        "waits for the download and writes it, not the GPU thread; off by default; boundary: process)" +
        inline_upload_runs_default));
    CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBack::Fence));
    CHECK(P::NativeReadBackTraps(P::NativeReadBack::Trap));
    CHECK(P::NativeReadBackTraps(P::NativeReadBack::TrapAsync));
    CHECK(P::NativeReadBackAsync(P::NativeReadBack::TrapAsync));
    CHECK_FALSE(P::NativeReadBackEarly(P::NativeReadBack::TrapAsync));
}

TEST_CASE("policy native_read_back: trap-early and trap-early-check selectable, async with early copies, said in the "
          "effective line", "[policy-pure]") {
    // docs/draw-path-plan.md 32.188.
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}).native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}).resolution.problems.empty());
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early-check"}}).native_read_back ==
          P::NativeReadBack::TrapEarlyCheck);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap-early (origin: EDEN_POLICY; " + native_read_back_early_text + inline_upload_runs_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap-early-check"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap-early-check (origin: EDEN_POLICY; experimental: experiment: as trap-early, each read an "
        "early copy serves is compared with a synchronous download; off by default; boundary: process)" +
        inline_upload_runs_default));
    for (const auto mode : {P::NativeReadBack::TrapEarly, P::NativeReadBack::TrapEarlyCheck}) {
        CHECK(P::NativeReadBackTraps(mode));
        CHECK(P::NativeReadBackAsync(mode));
        CHECK(P::NativeReadBackEarly(mode));
    }
    for (const auto mode : {P::NativeReadBack::Fence, P::NativeReadBack::Trap}) {
        CHECK_FALSE(P::NativeReadBackAsync(mode));
        CHECK_FALSE(P::NativeReadBackEarly(mode));
    }
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-Early"}}).native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-Early"}}).resolution.problems.size() == 1);
}

TEST_CASE("policy draw_handoff: removed (draw-path-plan.md 32.214); naming it is an error, never a default",
          "[policy-pure]") {
    // lean showed no gain over the noise. An item that names it is an unknown policy: the whole EDEN_POLICY is refused
    // with an error, and the other items in it are not applied either.
    for (const char* raw : {"draw_handoff=lean", "draw_handoff=walk", "inline_upload_runs=word,draw_handoff=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
        CHECK(s.resolution.problems.front().text.find("unknown policy 'draw_handoff'") != std::string::npos);
        CHECK(s.resolution.problems.front().text.ends_with("; EDEN_POLICY NOT applied"));
        CHECK(s.inline_upload_runs == P::InlineUploadRuns::Run);
        CHECK(P::Sel(s.resolution, "inline_upload_runs").origin == M::Origin::Default);
    }
    for (const auto& entry : P::kEntries) {
        CHECK(entry.name != "draw_handoff");
    }
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.find("draw_handoff") == std::string::npos);
}

TEST_CASE("policy inline_upload_runs: run by default (32.215), word selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 32.199; the default since 32.215.
    CHECK(Resolve().inline_upload_runs == P::InlineUploadRuns::Run);
    CHECK(P::Sel(Resolve().resolution, "inline_upload_runs").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "inline_upload_runs=run"}}).inline_upload_runs == P::InlineUploadRuns::Run);
    CHECK(Resolve({{"EDEN_POLICY", "inline_upload_runs=word"}}).inline_upload_runs == P::InlineUploadRuns::Word);
    CHECK(Resolve({{"EDEN_POLICY", "inline_upload_runs=run"}}).resolution.problems.empty());
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "inline_upload_runs=run"}}), {}, settings)[0].text.ends_with(
        ", inline_upload_runs=run (origin: EDEN_POLICY; " + inline_upload_runs_run_text + diag_ceiling_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "inline_upload_runs=word"}}), {}, settings)[0].text.ends_with(
        ", inline_upload_runs=word (origin: EDEN_POLICY; compat; boundary: process)" + diag_ceiling_default));
    // The policies of its measuring arm do not move it, and it moves none of them.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,native_read_back=fence"}}).inline_upload_runs ==
          P::InlineUploadRuns::Run);
    CHECK(Resolve({{"EDEN_POLICY", "inline_upload_runs=word"}}).render_thread == P::RenderThread::On);
    CHECK(Resolve({{"EDEN_POLICY", "inline_upload_runs=word"}}).native_read_back == P::NativeReadBack::TrapEarly);
    for (const char* raw : {"inline_upload_runs=Run", "inline_upload_runs=", "inline_upload_runs=1",
                            "inline_upload_runs=run,inline_upload_runs=word"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.inline_upload_runs == P::InlineUploadRuns::Run);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].name == "inline_upload_runs");
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].modes[0].name == "word");
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].modes[1].name == "run");
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("inline_upload_runs")].parse_alias == nullptr);
}

TEST_CASE("policy diag_ceiling: off by default, early-no-flush selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.3: a diagnostic whose default changes nothing and says nothing.
    CHECK(Resolve().diag_ceiling == P::DiagCeiling::Off);
    CHECK(P::Sel(Resolve().resolution, "diag_ceiling").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "diag_ceiling").mode == 0);
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_ceiling=early-no-flush"}});
        CHECK(s.diag_ceiling == P::DiagCeiling::EarlyNoFlush);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "diag_ceiling").origin == M::Origin::Policy);
        // It moves no other policy.
        CHECK(s.native_read_back == P::NativeReadBack::TrapEarly);
        CHECK(s.inline_upload_runs == P::InlineUploadRuns::Run);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", diag_ceiling=early-no-flush (origin: EDEN_POLICY; experimental: experiment: diagnostic only; the early "
            "read-back copies do not force a submit, they ride the next one; read waits may grow; boundary: process)"));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_ceiling=off"}});
        CHECK(s.diag_ceiling == P::DiagCeiling::Off);
        CHECK(P::Sel(s.resolution, "diag_ceiling").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", diag_ceiling=off (origin: EDEN_POLICY; compat; boundary: process)"));
    }
    for (const char* raw : {"diag_ceiling=Early-No-Flush", "diag_ceiling=", "diag_ceiling=on", "diag_ceiling=early_no_flush",
                            "diag_ceiling=early-no-flush,diag_ceiling=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (off), with an error.
        CHECK(s.diag_ceiling == P::DiagCeiling::Off);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].name == "diag_ceiling");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes[1].name == "early-no-flush");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].parse_alias == nullptr);
}
