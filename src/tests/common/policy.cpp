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
// The seventeenth (docs/draw-path-plan.md 11 and 15, held_write_answer) at its default (mirror).
const std::string held_answer_registered_text =
    "experimental: a held answer covers every registered non-list page without the buffer cache lock; "
    "boundary: process)";
const std::string held_answer_mirror_text =
    "experimental: new default: a held answer comes from a lock-free page bitmap of GPU-modified registered non-list "
    "pages; A/B against lock owed before main; boundary: process)";
const std::string held_answer_default = ", held_write_answer=mirror (origin: default; " + held_answer_mirror_text;
// color_feedback at its default (written) is the last on every line.
const std::string color_feedback_written_text =
    "experimental: new default: a draw sampling one of its colour render targets ends the open render pass without a "
    "guest fragment barrier; A/B against guest owed before main; boundary: process)";
const std::string color_feedback_default = ", color_feedback=written (origin: default; " + color_feedback_written_text;
// feedback_barrier at its default (written) comes before it.
const std::string feedback_barrier_written_text =
    "experimental: new default: a draw sampling the bound depth image ends the render pass only when the pass wrote "
    "depth or stencil since it began; A/B against always owed before main; boundary: process)";
const std::string feedback_barrier_default =
    ", feedback_barrier=written (origin: default; " + feedback_barrier_written_text + color_feedback_default;
// inline_upload_defer at its default (caches) comes before it.
const std::string inline_upload_defer_caches_text =
    "experimental: new default: non-quiet fallback inline uploads not uploaded in-place defer buffer and shader cache "
    "invalidations to FlushCaching; A/B against immediate owed before main; boundary: process)";
const std::string inline_upload_defer_all_text =
    "experimental: mitigation: also defers texture cache invalidation to FlushCaching; boundary: process)";
const std::string inline_upload_defer_default =
    ", inline_upload_defer=caches (origin: default; " + inline_upload_defer_caches_text + feedback_barrier_default;
// query_copy_wait (docs/env-switches.md) at its default (auto) comes before it.
const std::string query_copy_wait_text =
    "experimental: new default: last on the AMD drivers, wait on the others; A/B on AMD and NVIDIA owed before main; "
    "boundary: process)";
const std::string query_copy_wait_default =
    ", query_copy_wait=auto (origin: default; " + query_copy_wait_text + inline_upload_defer_default;
// cpu_write_buffer_notice (docs/critical-path-study.md 10.232 BW3) at its default (self) comes before it.
const std::string cpu_write_buffer_notice_self_text =
    "experimental: relaxed, declared (critical-path-study.md 10.232 BW3): a guest core's CPU write whose 4 KiB pages "
    "are all clean or quiet skips buffer_cache.mutex before the store and claims or falls back in two phases after it "
    "(Vulkan only; inactive otherwise, said in the log); boundary: process)";
const std::string cpu_write_buffer_notice_default =
    ", cpu_write_buffer_notice=self (origin: default; " + cpu_write_buffer_notice_self_text + query_copy_wait_default;
// guest_read_protection (docs/critical-path-study.md 10.231 GR2) at its default (owner) comes before it.
const std::string guest_read_protection_owner_text =
    "experimental: only guest pages with a GPU owner stop the guest's reads (critical-path-study.md 10.231 GR2; "
    "Vulkan, read traps, reactive flushing, fastmem, not NCE; runs as blanket otherwise, said in the log); boundary: "
    "process)";
const std::string guest_read_protection_default =
    ", guest_read_protection=owner (origin: default; " + guest_read_protection_owner_text +
    cpu_write_buffer_notice_default;
// submit_in_packet (docs/critical-path-study.md 10.152 SB3) at its default (off) comes before it.
const std::string submit_in_packet_default =
    ", submit_in_packet=off (origin: default; compat; boundary: process)" + guest_read_protection_default;
// download_lots (docs/critical-path-study.md 10.152 SB2) at its default (direct) comes before it.
const std::string download_lots_default =
    ", download_lots=direct (origin: default; compat; boundary: process)" + submit_in_packet_default;
// posted_dispatch (docs/critical-path-study.md 10.153 DC3) at its default (off) comes before it.
const std::string posted_dispatch_default =
    ", posted_dispatch=off (origin: default; compat; boundary: process)" + download_lots_default;
// read_landing (docs/critical-path-study.md 10.163 LR1 and 10.171 item 2) at its default (batch since 10.171 item 2, entry
// before) comes before it.
const std::string read_landing_batch_text =
    "experimental: default since critical-path-study.md 10.171 item 2: the read downloads a call lands take one photo of "
    "the held CPU writes before the first and one after the last, not two each; a marked batch drops every early entry "
    "(10.163 LR1); A/B against entry done (10.170, 10.173); boundary: process)";
const std::string read_landing_default =
    ", read_landing=batch (origin: default; " + read_landing_batch_text + posted_dispatch_default;
// render_marks (docs/critical-path-study.md 10.153 U4) at its default (sticky) comes before it.
const std::string render_marks_default =
    ", render_marks=sticky (origin: default; compat; boundary: process)" + read_landing_default;
// uniform_keep_index (docs/critical-path-study.md 10.145 UB1) at its default (sweep) comes before it.
const std::string uniform_keep_index_default =
    ", uniform_keep_index=sweep (origin: default; compat; boundary: process)" + render_marks_default;
// handle_table_read (docs/critical-path-study.md 10.176 HT3) at its default (staged since 10.259) comes before it.
const std::string handle_table_read_staged_text =
    "experimental: default since critical-path-study.md 10.259: read GPU-written handle table bytes on the render "
    "thread via staging; lend selectable; boundary: process)";
const std::string handle_table_read_default =
    ", handle_table_read=staged (origin: default; " + handle_table_read_staged_text + uniform_keep_index_default;
// posted_fence (docs/critical-path-study.md 10.147 FN1) at its default (on) comes before it.
const std::string posted_fence_on_text =
    "experimental: relaxed, declared (critical-path-study.md 10.147 FN1): ReleaseFences(false) with the "
    "pending-coalesced mark off and the render thread caught up is skipped on the back thread, with no catch-up and no "
    "fence manager call (render_thread=on; inactive otherwise, said in the log); boundary: process)";
const std::string posted_fence_default =
    ", posted_fence=on (origin: default; " + posted_fence_on_text + handle_table_read_default;
// compute_sides (docs/critical-path-study.md 10.141 DC1) at its default (joint) comes before it.
const std::string compute_sides_default =
    ", compute_sides=joint (origin: default; compat; boundary: process)" + posted_fence_default;
// cpu_write_texture_notice (docs/critical-path-study.md 10.133 T2) at its default (map) comes before it.
const std::string cpu_write_texture_notice_map_text =
    "experimental: relaxed, declared (critical-path-study.md 10.133 T2): a guest write whose pages the texture owner "
    "left quiet is not told to the texture cache before the store, but tested again after it (Vulkan only; the other "
    "renderers stay locked); boundary: process)";
const std::string cpu_write_texture_notice_default =
    ", cpu_write_texture_notice=map (origin: default; " + cpu_write_texture_notice_map_text + compute_sides_default;
// posted_buffer_ops (docs/critical-path-study.md 10.133 B2) at its default (on) comes before it.
const std::string posted_buffer_ops_on_text =
    "experimental: relaxed, declared (critical-path-study.md 10.133 B2, 10.141 IU1): a DMA buffer copy or clear (or, "
    "with render_marks=ledger, an inline upload) whose fences, guard and list pages allow it is posted to the render "
    "thread instead of catching it up (render_thread=on; inactive otherwise, said in the log); boundary: process)";
const std::string posted_buffer_ops_default =
    ", posted_buffer_ops=on (origin: default; " + posted_buffer_ops_on_text + cpu_write_texture_notice_default;
// coalesced_signal_wait (docs/critical-path-study.md 10.129 F1) at its default (none since 10.259) comes before it.
const std::string coalesced_signal_wait_none_text =
    "experimental: default since critical-path-study.md 10.259, relaxed, declared (10.129 F1): a coalesced signal with "
    "the fences not delayed does not catch the render thread up (render_thread=on; inactive otherwise, said in the "
    "log); boundary: process)";
const std::string coalesced_signal_wait_default =
    ", coalesced_signal_wait=none (origin: default; " + coalesced_signal_wait_none_text + posted_buffer_ops_default;
// wfi_guest_sync (docs/critical-path-study.md 10.129 W1 and 10.163 item 5) at its default (carry since 10.163 item 5, refuse
// before) comes before it.
const std::string wfi_guest_sync_carry_text =
    "experimental: default since critical-path-study.md 10.163 item 5, relaxed, declared (10.129 W1): a posted wait for "
    "idle carries the guest streamer's pending values instead of catching the render thread up (render_thread=on; "
    "inactive otherwise, said in the log); A/B against refuse owed before main; boundary: process)";
const std::string wfi_guest_sync_default =
    ", wfi_guest_sync=carry (origin: default; " + wfi_guest_sync_carry_text + coalesced_signal_wait_default;
// posted_blit (docs/critical-path-study.md 10.129 B1 and 10.163 item 5) at its default (on since 10.163 item 5, off before)
// comes before it.
const std::string posted_blit_on_text =
    "experimental: default since critical-path-study.md 10.163 item 5, relaxed, declared (10.129 B1): a must_accelerate "
    "surface copy is posted to the render thread instead of catching it up (render_thread=on; inactive otherwise, said "
    "in the log); A/B against off owed before main; boundary: process)";
const std::string posted_blit_default =
    ", posted_blit=on (origin: default; " + posted_blit_on_text + wfi_guest_sync_default;
// list_cut_target (docs/critical-path-study.md 10.129 N2) at its default (sync) comes before it.
const std::string list_cut_target_default =
    ", list_cut_target=sync (origin: default; compat; boundary: process)" + posted_blit_default;
// list_cut_render_wait (docs/critical-path-study.md 10.129 N1) at its default (all) comes before it.
const std::string list_cut_render_wait_default =
    ", list_cut_render_wait=all (origin: default; compat; boundary: process)" + list_cut_target_default;
// payload_query_on_engine (docs/critical-path-study.md 10.125 P1) at its default (fence since 10.259, on before)
// comes before it.
const std::string payload_query_on_engine_on_text =
    "experimental: default from critical-path-study.md 10.125 P1 until 10.259, relaxed, declared (10.108): a Payload "
    "report clear of the render thread's work runs on the engine's thread without a catch-up (needs exact_query_flush "
    "other than off and render_thread=on; inactive otherwise, said in the log); counted; boundary: process)";
const std::string payload_query_on_engine_verify_text =
    "experimental: diagnostic: the path of off, each report on would run on the engine's thread compared around the "
    "catch-up; a difference is counted (disagree) and logged; boundary: process)";
const std::string payload_query_on_engine_fence_text =
    "experimental: default since critical-path-study.md 10.259, relaxed, declared (10.129 Q1): on, and a Payload report "
    "with a fence runs on the engine's thread without a catch-up too, with the fences not delayed and "
    "coalesced_signal_wait=none (needs what on needs; inactive for the fences otherwise, said in the log); counted; "
    "boundary: process)";
const std::string payload_query_on_engine_default =
    ", payload_query_on_engine=fence (origin: default; " + payload_query_on_engine_fence_text +
    list_cut_render_wait_default;
// exact_query_flush (docs/critical-path-study.md 10.125 P1) at its default (on since 10.125, off before) comes before it.
const std::string exact_query_flush_on_text =
    "experimental: default since critical-path-study.md 10.125 P1, relaxed, declared (10.108): a guest memory flush of a "
    "range no posted work can touch does not catch the render thread up (render_thread=on; inactive otherwise, said in "
    "the log); counted; A/B against off owed before main; boundary: process)";
const std::string exact_query_flush_verify_text =
    "experimental: diagnostic: the full flush, each clean prediction compared with guest memory; a difference is logged "
    "as VERIFY MISMATCH; boundary: process)";
const std::string exact_query_flush_default =
    ", exact_query_flush=on (origin: default; " + exact_query_flush_on_text + payload_query_on_engine_default;
// uniform_keep_reuse (docs/perf-ledger.md 6.4, P2-A 10.259) at its default (pool) comes before it.
const std::string uniform_keep_reuse_pool_text =
    "experimental: default since critical-path-study.md 10.259: reuses fast-UBO slices by address and size across ticks "
    "in a 4x4 MiB ring with NativeRootTables cache; on and off selectable; boundary: process)";
const std::string uniform_keep_reuse_default =
    ", uniform_keep_reuse=pool (origin: default; " + uniform_keep_reuse_pool_text + exact_query_flush_default;
// e2_samples_budget (docs/critical-path-study.md 10.125 P2) at its default (e2-2 since 10.125 P2, off before) comes before it.
const std::string e2_samples_budget_e2_2_text =
    "experimental: default since critical-path-study.md 10.125 P2, declared (10.40): e2-2a plus a packet paid at the "
    "limit of a tail's steps or reports instead of a lend; the samples counter then seals on the render thread "
    "(render_thread=on; inactive otherwise, said in the log); counted; A/B against off owed before main; boundary: "
    "process)";
const std::string e2_samples_budget_default =
    ", e2_samples_budget=e2-2 (origin: default; " + e2_samples_budget_e2_2_text + uniform_keep_reuse_default;
// diag_ceiling (docs/critical-path-study.md 10.3) at its default (early-no-flush) comes before it.
const std::string diag_ceiling_early_no_flush_text =
    "experimental: experiment: diagnostic only; the early read-back copies do not force a submit, they ride the next "
    "one; read waits may grow; boundary: process)";
const std::string diag_ceiling_default =
    ", diag_ceiling=early-no-flush (origin: default; " + diag_ceiling_early_no_flush_text + e2_samples_budget_default;
// The forty-fourth (docs/draw-path-plan.md 32.182, native_read_back) at its default (trap-early since 32.215, fence
// before) comes before it.
const std::string native_read_back_early_text =
    "experimental: default since draw-path-plan.md 32.215: GPU-written data is copied back when the guest reads an armed "
    "page, the GPU writes over pages read before are copied back after their dispatch and at frame end (native channels "
    "only); boundary: process)";
const std::string native_read_back_default =
    ", native_read_back=trap-early (origin: default; " + native_read_back_early_text + diag_ceiling_default;
// The forty-first (docs/critical-path-study.md 8.6, SL-3, acquire_equal) at its default (latched since 32.215, drain
// before) comes before it.
const std::string acquire_equal_latched_text =
    "experimental: default since draw-path-plan.md 32.215, SL-3: an equal acquire is not drained for: a suspended one "
    "waits for the latch of the landing write, a fresh one met by the published word and memory goes on; boundary: "
    "process)";
const std::string acquire_equal_default =
    ", acquire_equal=latched (origin: default; " + acquire_equal_latched_text + native_read_back_default;
// The thirty-eighth (docs/gpu-contract-inventory.md 7.10.43, VM-1, collector_reach) at its default (skip-free) comes before it.
const std::string collector_reach_skip_free_text =
    "experimental: mitigation: the collector's pass does not spend its cap of images looked at on images it may not "
    "take, and a cap of 4096 images walked bounds its cost; who may be deleted does not change; A/B against legacy owed "
    "before main; boundary: process)";
const std::string collector_reach_default =
    ", collector_reach=skip-free (origin: default; " + collector_reach_skip_free_text + acquire_equal_default;
// The thirty-fifth (docs/draw-path-plan.md 32.20 item 3, macro_query_reads) at its default (exact again since 2026-11-29, stale
// from 32.215 to then) comes before it.
const std::string macro_query_reads_stale_text =
    "experimental: selectable, relaxed, declared (the default from draw-path-plan.md 32.215 to 2026-11-29; the Ocarina "
    "flickers with it, critical-path-study.md 10.83): a macro's read of a counter report does "
    "not catch the render thread up when only reports touched its page (render_thread=on; inactive otherwise, said in "
    "the log); counted; boundary: process)";
const std::string macro_query_reads_default =
    ", macro_query_reads=exact (origin: default; compat; boundary: process)" + collector_reach_default;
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
const std::string acquire_answer_noted_text =
    "experimental: new default, relaxed, declared: a gequal acquire is answered from the last release sent to its word "
    "or from memory, without the drain; a busy poll drains at most once per 1 ms; counted; A/B against drain owed "
    "before main; boundary: process)";
const std::string acquire_answer_default =
    ", acquire_answer=noted (origin: default; " + acquire_answer_noted_text + gpu_thread_placement_default;
// The thirtieth (docs/draw-path-plan.md 29, PD-2 E2, render_thread) at its default (on since 32.215, off before) comes
// before it.
const std::string render_thread_on_text =
    "experimental: default since draw-path-plan.md 32.215, relaxed, declared: plain draws posted to the render thread, "
    "the rest lent; reads ahead of the stream counted; Vulkan only (elsewhere it runs as off, said in the log); boundary: "
    "process)";
const std::string render_thread_default =
    ", render_thread=on (origin: default; " + render_thread_on_text + acquire_answer_default;
// The twenty-seventh (docs/gpu-contract-inventory.md 7.10.37, superseded_targets) at its default (sweep) comes before it.
const std::string superseded_sweep_text =
    "experimental: mitigation: bytes of a superseded render target are not written back; a read of them through the GPU "
    "caches or as a command logs an error; boundary: process)";
const std::string superseded_default =
    ", superseded_targets=sweep (origin: default; " + superseded_sweep_text + render_thread_default;
// The twenty-sixth (docs/gpu-produced-data-plan.md 15.59 and 15.65, gpu_list_reads) at its default (auto) comes before it.
const std::string gpu_list_reads_auto_text =
    "experimental: new default: per cut, rent (read per entry) or buy (the snapshot) by the measured break-even (15.65); "
    "boundary: process)";
const std::string gpu_list_reads_default =
    ", gpu_list_reads=auto (origin: default; " + gpu_list_reads_auto_text + superseded_default;
// The twenty-second (docs/draw-path-plan.md 19.1, guest_counter_read) at its default (plain) comes before it.
const std::string guest_counter_text = "experimental: new default; A/B against fenced owed before main; boundary: process)";
const std::string guest_counter_default =
    ", guest_counter_read=plain (origin: default; " + guest_counter_text + gpu_list_reads_default;
// The twentieth (docs/draw-path-plan.md 16.1, diag_skip) at its default (off) comes before it.
const std::string diag_skip_default =
    ", diag_skip=off (origin: default; compat; boundary: process)" + guest_counter_default;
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
                                      held_answer_default + macro_reads_default + diag_skip_default;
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
const std::string form_bits_default = ", native_form_bits=warn (origin: default; " + form_bits_text + acquire_fences_default;
const std::string table_pointers_text =
    "experimental: new default; A/B against off owed before main; move the shader disk cache away when changing the "
    "mode; boundary: process)";
const std::string table_pointers_default =
    ", native_table_pointers=bind (origin: default; " + table_pointers_text + form_bits_default;
const std::string float_arm_default =
    ", texture_handle_float_arm=accept (origin: default; " + float_arm_text + table_pointers_default;
const std::string barrier_noop_default = ", barrier_noop_fallback=on (origin: default; " + barrier_noop_text + float_arm_default;
const std::string native_time_default =
    ", native_gpu_time=nanoseconds (origin: default; " + native_time_text + barrier_noop_default;
const std::string contained_default =
    ", contained_images=discard (origin: default; " + contained_text + native_time_default;
const std::string effective_default =
    "[Policy] effective: held_write_grain=grain-4 (origin: default; experimental: mitigation: G "
    "below 4 B or misaligned remains; boundary: process)" +
    contained_default;
const std::string settings_default =
    "[Policy] settings at start: gpu_accuracy=High, dma_accuracy=Default, "
    "disable_buffer_reorder=false, renderer_backend=Vulkan; the split and the accuracy level can "
    "change while the game runs";

void Reject(std::string raw, std::string_view reason) {
    const auto s = Resolve({{"EDEN_POLICY", raw}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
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

TEST_CASE("policy: transaction selects typed grain and a second policy", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_POLICY", "held_write_grain=legacy-64,contained_images=keep"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Policy);
    CHECK_FALSE(s.discard_contained_images);
    CHECK(P::Sel(s.resolution, "contained_images").origin == M::Origin::Policy);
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
    Reject("contained_images=keep,,held_write_grain=legacy-64", "empty item");
}
TEST_CASE("policy grammar: trailing comma", "[policy-pure]") {
    Reject("contained_images=keep,", "empty item");
}
TEST_CASE("policy grammar: missing equal", "[policy-pure]") {
    Reject("contained_images", "lacks '='");
}
TEST_CASE("policy grammar: unknown name", "[policy-pure]") {
    Reject("split=2", "unknown policy 'split'");
}
TEST_CASE("policy grammar: unknown mode", "[policy-pure]") {
    Reject("held_write_grain=grain-8", "unknown mode 'grain-8'");
}
TEST_CASE("policy grammar: repeated name", "[policy-pure]") {
    Reject("contained_images=keep,contained_images=discard", "repeated policy");
}
TEST_CASE("policy grammar: repeated agreeing name", "[policy-pure]") {
    Reject("contained_images=keep,contained_images=keep", "repeated policy");
}
TEST_CASE("policy grammar: spaces are rejected", "[policy-pure]") {
    Reject("contained_images= keep", "unknown mode");
}
TEST_CASE("policy grammar: case is exact", "[policy-pure]") {
    Reject("Contained_images=keep", "unknown policy");
}
TEST_CASE("policy grammar: obsolete experimental name", "[policy-pure]") {
    Reject("held_write_grain=experimental-4", "unknown mode");
}
TEST_CASE("policy grammar: extra equal", "[policy-pure]") {
    Reject("contained_images=keep=on", "unknown mode");
}

TEST_CASE("policy: bad transaction rolls back to aliases", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"},
                            {"EDEN_POLICY", "held_write_grain=grain-8,contained_images=keep"}});
    CHECK(s.held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(s.held_write_grain.origin == Core::HeldWriteGrainOrigin::Alias);
    CHECK(s.discard_contained_images);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0].level == M::Level::Error);
}

TEST_CASE("policy: transaction reports every rejected item", "[policy-pure]") {
    const auto s =
        Resolve({{"EDEN_POLICY", "split=2,contained_images=oops,contained_images=keep,"}});
    REQUIRE(s.resolution.problems.size() == 1);
    const auto& text = s.resolution.problems[0].text;
    for (const auto* reason : {"unknown policy", "unknown mode", "repeated policy", "empty item"}) {
        CHECK(text.find(reason) != text.npos);
    }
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

TEST_CASE("policy: snapshot owns reader values and errors", "[policy-pure]") {
    Env env{{"EDEN_DIRTY_GRAIN", "8"}, {"EDEN_POLICY", "contained_images=oops"}};
    const auto s = Resolve(env);
    env.clear();
    CHECK(P::Sel(s.resolution, "held_write_grain").alias_raw == "8");
    CHECK(s.resolution.policy_raw == "contained_images=oops");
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
        CHECK(r.selected[0].mode == 1);
        CHECK(r.selected[1].mode == 1);
    }
}

TEST_CASE("policy requires: violation rolls back entire transaction", "[policy-pure]") {
    const Env env{{"EDEN_POLICY", "a=on,b=off"}};
    const auto r = M::Resolve(synthetic, Reader(env));
    REQUIRE(r.selected.size() == 2);
    CHECK(r.selected[0].mode == 0);
    CHECK(r.selected[1].mode == 0);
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
        // The other one keeps its default.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text ==
              "[Policy] effective: held_write_grain=grain-4 (origin: default; experimental: "
              "mitigation: G below 4 B or misaligned remains; boundary: process), contained_images=keep "
              "(origin: EDEN_POLICY; compat; boundary: process)" + native_time_default);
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
        // With the other in the same input, in another order.
        const auto s = Resolve({{"EDEN_POLICY", "contained_images=keep,held_write_grain=legacy-64"}});
        CHECK_FALSE(s.discard_contained_images);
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
    const auto s = Resolve({{"EDEN_POLICY", "contained_images=keep,native_gpu_time=oops"}});
    CHECK(s.discard_contained_images);
}

TEST_CASE("policy contained_images: it has no alias, and the old aliases do not move it", "[policy-pure]") {
    CHECK(P::kEntries[P::IndexOf("contained_images")].name == "contained_images");
    CHECK(P::kEntries[P::IndexOf("contained_images")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("contained_images")].parse_alias == nullptr);
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"}});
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
        CHECK(s.discard_contained_images);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(
            ", native_gpu_time=legacy-ticks (origin: EDEN_POLICY; compat; boundary: process)" + barrier_noop_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=nanoseconds"}});
        CHECK(s.native_gpu_nanoseconds);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_gpu_time=nanoseconds (origin: EDEN_POLICY; " + native_time_text +
                                      barrier_noop_default));
    }
    {
        // With the others in the same input, in another order.
        const auto s = Resolve({{"EDEN_POLICY", "native_gpu_time=legacy-ticks,contained_images=keep"}});
        CHECK_FALSE(s.native_gpu_nanoseconds);
        CHECK_FALSE(s.discard_contained_images);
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
    const auto s = Resolve({{"EDEN_DIRTY_GRAIN", "64"}});
    CHECK(s.native_gpu_nanoseconds);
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
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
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
        const auto s = Resolve({{"EDEN_POLICY", "barrier_noop_fallback=off"}});
        CHECK_FALSE(s.barrier_noop_fallback);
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
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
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

TEST_CASE("policy native_table_pointers: bind by default, off selectable (direct retired), said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().native_table_pointers == P::NativeTablePointers::Bind);
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_table_pointers=off"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Off);
        CHECK(s.resolution.problems.empty());
        // The other eight keep their defaults.
        CHECK(s.held_write_grain.grain == Core::DirtyGrain::B4);
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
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
        const auto s = Resolve({{"EDEN_POLICY", "texture_handle_float_arm=refuse,native_table_pointers=off"}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Off);
        CHECK_FALSE(s.texture_handle_float_arm_accept);
    }
    for (const char* raw : {"native_table_pointers=on", "native_table_pointers=", "native_table_pointers=Off",
                            "native_table_pointers=Direct", "native_table_pointers=direct",
                            "native_table_pointers=off,native_table_pointers=bind"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].name == "native_table_pointers");
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].modes[0].name == "bind");
    CHECK(P::kEntries[P::IndexOf("native_table_pointers")].modes[1].name == "off");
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
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_form_bits=refuse (origin: EDEN_POLICY; compat; boundary: process)" +
                                      acquire_fences_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_form_bits=warn"}});
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_form_bits=warn (origin: EDEN_POLICY; " + form_bits_text +
                                      acquire_fences_default));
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
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_acquire_fences=idle (origin: EDEN_POLICY; " + acquire_fences_text +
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
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=quiet"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Quiet);
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=idle"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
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

TEST_CASE("policy vk_pipeline_cache: auto by default, app selectable (driver retired), said in the effective line; no alias",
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
        CHECK(s.discard_contained_images);
        CHECK(s.native_gpu_nanoseconds);
        CHECK(s.barrier_noop_fallback);
        CHECK(s.texture_handle_float_arm_accept);
        CHECK(s.native_table_pointers == P::NativeTablePointers::Bind);
        CHECK(s.native_form_bits_warn);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", native_acquire_fences=idle (origin: default; " + acquire_fences_text +
                                      ", vk_pipeline_cache=app (origin: EDEN_POLICY; compat; boundary: process)" +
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
        const auto s = Resolve({{"EDEN_POLICY", "native_acquire_fences=idle,vk_pipeline_cache=app"}});
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::App);
    }
    for (const char* raw : {"vk_pipeline_cache=off", "vk_pipeline_cache=", "vk_pipeline_cache=App",
                            "vk_pipeline_cache=driver", "vk_pipeline_cache=app,vk_pipeline_cache=auto"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].name == "vk_pipeline_cache");
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].modes[0].name == "auto");
    CHECK(P::kEntries[P::IndexOf("vk_pipeline_cache")].modes[1].name == "app");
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
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        CHECK(s.vk_pipeline_cache == P::VkPipelineCacheOwner::Auto);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", vk_pipeline_cache=auto (origin: default; " + pipeline_cache_text +
                                      ", gpu_written_lists=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                      held_answer_default + macro_reads_default + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=cut"}});
        CHECK(s.gpu_written_lists_cut);
        CHECK(P::Sel(s.resolution, "gpu_written_lists").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", gpu_written_lists=cut (origin: EDEN_POLICY; " + gpu_lists_text +
                                      held_answer_default + macro_reads_default + diag_skip_default));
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

TEST_CASE("policy held_write_answer: mirror by default, lock and registered selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 11 (E2a) and 15: mirror is the default; lock and registered are selectable.
    CHECK(Resolve().held_write_answer == P::HeldWriteAnswer::Mirror);
    CHECK(Resolve().held_write_answer_mirror);
    CHECK(P::Sel(Resolve().resolution, "held_write_answer").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "held_write_answer").mode == 1);
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=registered"}});
        CHECK(s.held_write_answer == P::HeldWriteAnswer::Registered);
        CHECK(s.held_write_answer_mirror);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "held_write_answer").mode == 2);
        CHECK(P::Sel(s.resolution, "held_write_answer").origin == M::Origin::Policy);
        // The others keep their defaults.
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.native_acquire_fences == P::NativeAcquireFences::Idle);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", held_write_answer=registered (origin: EDEN_POLICY; " +
                                      held_answer_registered_text + macro_reads_default + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=mirror"}});
        CHECK(s.held_write_answer == P::HeldWriteAnswer::Mirror);
        CHECK(s.held_write_answer_mirror);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "held_write_answer").mode == 1);
        CHECK(P::Sel(s.resolution, "held_write_answer").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", held_write_answer=mirror (origin: EDEN_POLICY; " + held_answer_mirror_text +
                                      macro_reads_default + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=lock"}});
        CHECK(s.held_write_answer == P::HeldWriteAnswer::Lock);
        CHECK_FALSE(s.held_write_answer_mirror);
        CHECK(P::Sel(s.resolution, "held_write_answer").mode == 0);
        CHECK(P::Sel(s.resolution, "held_write_answer").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", held_write_answer=lock (origin: EDEN_POLICY; compat; boundary: process)" +
                                      macro_reads_default + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_written_lists=cut,held_write_answer=mirror"}});
        CHECK(s.gpu_written_lists_cut);
        CHECK(s.held_write_answer == P::HeldWriteAnswer::Mirror);
        CHECK(s.held_write_answer_mirror);
    }
    for (const char* raw : {"held_write_answer=Mirror", "held_write_answer=Registered", "held_write_answer=",
                            "held_write_answer=on", "held_write_answer=mirror,held_write_answer=lock"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (mirror), with an error.
        CHECK(s.held_write_answer == P::HeldWriteAnswer::Mirror);
        CHECK(s.held_write_answer_mirror);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("held_write_answer")];
    CHECK(entry.name == "held_write_answer");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "lock");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "mirror");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "registered");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::HeldWriteAnswer::Lock) == 0);
    CHECK(static_cast<int>(P::HeldWriteAnswer::Mirror) == 1);
    CHECK(static_cast<int>(P::HeldWriteAnswer::Registered) == 2);
    CHECK(P::kEntries.size() == 51);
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
        CHECK(lines[0].text.ends_with(", macro_memory_reads=verify (origin: EDEN_POLICY; " + macro_reads_verify_text + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_memory_reads=snapshot,held_write_answer=mirror"}});
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Snapshot);
        CHECK(s.held_write_answer_mirror);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", macro_memory_reads=snapshot (origin: EDEN_POLICY; " + macro_reads_snapshot_text + diag_skip_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_memory_reads=drain"}});
        CHECK(s.macro_memory_reads == P::MacroMemoryReads::Drain);
        CHECK(P::Sel(s.resolution, "macro_memory_reads").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        CHECK(lines[0].text.ends_with(", macro_memory_reads=drain (origin: EDEN_POLICY; compat; boundary: process)" + diag_skip_default));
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
        CHECK(lines[0].text.ends_with("the image is wrong on purpose; boundary: process)" + guest_counter_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_skip=draws"}});
        CHECK(Resolve({{"EDEN_POLICY", "diag_skip=draws"}}).diag_skip == P::DiagSkip::Draws);
        const auto lines = P::Describe(s, {}, settings);
        CHECK(lines[0].text.ends_with(", diag_skip=draws (origin: EDEN_POLICY; " + diag_skip_draws_text +
                                      guest_counter_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_skip=off"}});
        CHECK(s.diag_skip == P::DiagSkip::Off);
        CHECK(P::Sel(s.resolution, "diag_skip").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", diag_skip=off (origin: EDEN_POLICY; compat; boundary: process)" +
                                                             guest_counter_default));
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

TEST_CASE("policy guest_counter_read: plain by default, fenced selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 19.1: "fenced" is the read of before (two lfence around rdtsc).
    CHECK(Resolve().guest_counter_plain);
    CHECK(P::Sel(Resolve().resolution, "guest_counter_read").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "guest_counter_read").mode == 0);
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_counter_read=fenced"}});
        CHECK_FALSE(s.guest_counter_plain);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "guest_counter_read").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", guest_counter_read=fenced (origin: EDEN_POLICY; compat; boundary: process)" +
                                      gpu_list_reads_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_counter_read=plain"}});
        CHECK(s.guest_counter_plain);
        CHECK(P::Sel(s.resolution, "guest_counter_read").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", guest_counter_read=plain (origin: EDEN_POLICY; " +
                                                             guest_counter_text + gpu_list_reads_default));
    }
    for (const char* raw : {"guest_counter_read=Plain", "guest_counter_read=", "guest_counter_read=on",
                            "guest_counter_read=unfenced", "guest_counter_read=inline",
                            "guest_counter_read=fenced,guest_counter_read=plain"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (plain), with an error.
        CHECK(s.guest_counter_plain);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].name == "guest_counter_read");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[0].name == "plain");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].modes[1].name == "fenced");
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("guest_counter_read")].parse_alias == nullptr);
}

TEST_CASE("policy gpu_list_reads: auto by default, entry and verify selectable (cut retired), said in the effective line; no alias",
          "[policy-pure]") {
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): entry is the behaviour before. 15.65 (LW-1c): auto rents or buys per cut,
    // the default.
    CHECK(Resolve().gpu_list_reads == P::GpuListReads::Auto);
    CHECK(P::Sel(Resolve().resolution, "gpu_list_reads").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "gpu_list_reads").mode == 2);
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=entry"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Entry);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_list_reads").origin == M::Origin::Policy);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 3);
        CHECK(lines[0].text.ends_with(", gpu_list_reads=entry (origin: EDEN_POLICY; compat; boundary: process)" +
                                      superseded_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=verify"}});
        CHECK(s.gpu_list_reads == P::GpuListReads::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "gpu_list_reads").mode == 1);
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
        CHECK(P::Sel(s.resolution, "gpu_list_reads").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", gpu_list_reads=auto (origin: EDEN_POLICY; " +
                                                             gpu_list_reads_auto_text + superseded_default));
    }
    // Another entry's mode does not move this one, nor this one another.
    for (const char* raw : {"gpu_list_reads=Auto", "gpu_list_reads=Cut", "gpu_list_reads=", "gpu_list_reads=1", "gpu_list_reads=off",
                            "gpu_list_reads=cut", "gpu_list_reads=entry,gpu_list_reads=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (auto), with an error.
        CHECK(s.gpu_list_reads == P::GpuListReads::Auto);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].name == "gpu_list_reads");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[0].name == "entry");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[1].name == "verify");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].modes[2].name == "auto");
    CHECK(P::kEntries[P::IndexOf("gpu_list_reads")].default_mode == 2);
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
                                      render_thread_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "superseded_targets=sweep"}});
        CHECK(s.superseded_targets_sweep);
        CHECK(P::Sel(s.resolution, "superseded_targets").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            gpu_list_reads_auto_text + ", superseded_targets=sweep (origin: EDEN_POLICY; " + superseded_sweep_text +
            render_thread_default));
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

TEST_CASE("policy render_thread: on by default (32.215), off selectable (lent and verify retired), said in the effective line; "
          "no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 29 (PD-2 E2, E4): on is the default since draw-path-plan.md 32.215; off is the path before (the
    // thread that prepares draws runs them).
    CHECK(Resolve().render_thread == P::RenderThread::On);
    CHECK(P::Sel(Resolve().resolution, "render_thread").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "render_thread").mode == 1);
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=off"}});
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "render_thread").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "render_thread").mode == 0);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", render_thread=off (origin: EDEN_POLICY; compat; boundary: process)" + acquire_answer_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=on"}});
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "render_thread").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", render_thread=on (origin: EDEN_POLICY; " +
                                                             render_thread_on_text + acquire_answer_default));
    }
    for (const char* raw : {"render_thread=Off", "render_thread=", "render_thread=On", "render_thread=1",
                            "render_thread=lent", "render_thread=verify", "render_thread=off,render_thread=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.render_thread == P::RenderThread::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("render_thread")].name == "render_thread");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[1].name == "on");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("render_thread")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("render_thread")].default_mode == 1);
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
                                      gpu_thread_placement_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=verify"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Verify);
        CHECK(P::Sel(s.resolution, "acquire_answer").mode == 2);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(before + ", acquire_answer=verify (origin: EDEN_POLICY; " +
                                                             verify_text + gpu_thread_placement_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "acquire_answer=drain"}});
        CHECK(s.acquire_answer == P::AcquireAnswer::Drain);
        CHECK(P::Sel(s.resolution, "acquire_answer").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", acquire_answer=drain (origin: EDEN_POLICY; compat; boundary: process)" + gpu_thread_placement_default));
    }
    // Another entry's mode does not move this one, nor this one another; the old name stays an unknown policy.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=lent"}}).acquire_answer == P::AcquireAnswer::Noted);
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

TEST_CASE("policy gpu_thread_placement: pin by default (32.215), off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/draw-path-plan.md 34: off leaves the threads to the system; pin is the default since draw-path-plan.md 32.215
    // (Windows only: elsewhere the placement says once that nothing is placed).
    CHECK(Resolve().gpu_thread_placement_pin);
    CHECK(P::Sel(Resolve().resolution, "gpu_thread_placement").mode == 1);
    CHECK(P::Sel(Resolve().resolution, "gpu_thread_placement").origin == M::Origin::Default);
    const std::string before = ", acquire_answer=noted (origin: default; " + acquire_answer_noted_text;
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
                     "render_thread and gpu_thread_placement=pin for capture; boundary: process)" +
            macro_query_reads_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "capture_compat=off"}});
        CHECK_FALSE(s.capture_compat);
        CHECK(P::Sel(s.resolution, "capture_compat").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", capture_compat=off (origin: EDEN_POLICY; compat; boundary: process)" + macro_query_reads_default));
    }
    // capture_compat=on forces render_thread=Off and gpu_thread_placement_pin=false;
    // also over the defaults (render_thread=on and gpu_thread_placement=pin since draw-path-plan.md 32.215).
    {
        const auto s = Resolve({{"EDEN_POLICY", "capture_compat=on"}});
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK_FALSE(s.gpu_thread_placement_pin);
    }
    {
        const auto s = Resolve({
            {"EDEN_POLICY", "capture_compat=on,render_thread=on,gpu_thread_placement=pin"},
        });
        CHECK(s.capture_compat);
        CHECK(s.render_thread == P::RenderThread::Off);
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

TEST_CASE("policy macro_query_reads: exact by default (10.83), stale selectable; no alias", "[policy-pure]") {
    // docs/draw-path-plan.md 32.20 item 3 (PD2-E5-M1): stale is the relaxed read of a counter report by a macro, the
    // default from draw-path-plan.md 32.215 to 2026-11-29 (critical-path-study.md 10.83: the Ocarina flickered), selectable now
    // (with render_thread=on, the only mode it acts with). The default is exact.
    CHECK_FALSE(Resolve().macro_query_reads_stale);
    CHECK(P::Sel(Resolve().resolution, "macro_query_reads").mode == 0);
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
            collector_reach_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "macro_query_reads=exact"}});
        CHECK_FALSE(s.macro_query_reads_stale);
        CHECK(P::Sel(s.resolution, "macro_query_reads").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "macro_query_reads").mode == 0);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            before + ", macro_query_reads=exact (origin: EDEN_POLICY; compat; boundary: process)" +
            collector_reach_default));
    }
    // It moves no other entry, and no other entry moves it (not even capture_compat: the rasterizer says it is inactive).
    CHECK(Resolve({{"EDEN_POLICY", "macro_query_reads=exact"}}).render_thread == P::RenderThread::On);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "render_thread=on,macro_query_reads=exact"}}).macro_query_reads_stale);
    // render_thread=off with stale selected: the rasterizer says it is inactive and the reads stay exact.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,macro_query_reads=stale"}}).macro_query_reads_stale);
    CHECK(Resolve({{"EDEN_POLICY", "capture_compat=on,macro_query_reads=stale"}}).macro_query_reads_stale);
    for (const char* raw : {"macro_query_reads=Stale", "macro_query_reads=", "macro_query_reads=on",
                            "macro_query_reads=stale,macro_query_reads=exact"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK_FALSE(s.macro_query_reads_stale); // an invalid value keeps the default (exact), with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].name == "macro_query_reads");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[0].name == "exact");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[1].name == "stale");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[0].classification == "compat");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].modes[1].classification == "experimental");
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].default_mode == 0);
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("macro_query_reads")].parse_alias == nullptr);
}

TEST_CASE("policy collector_reach: skip-free by default, legacy selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().collector_reach_skip_free);
    CHECK(P::Sel(Resolve().resolution, "collector_reach").origin == M::Origin::Default);
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}).collector_reach_skip_free);
    CHECK(Resolve({{"EDEN_POLICY", "collector_reach=skip-free"}}).collector_reach_skip_free);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "collector_reach=legacy"}}), {}, settings)[0].text.ends_with(
        ", collector_reach=legacy (origin: EDEN_POLICY; compat; boundary: process)" + acquire_equal_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "collector_reach=skip-free"}}), {}, settings)[0].text.ends_with(
        ", collector_reach=skip-free (origin: EDEN_POLICY; " + collector_reach_skip_free_text + acquire_equal_default));
    // Another entry's mode does not move this one, and this one does not move another.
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
        Resolve({{"EDEN_DIRTY_GRAIN", "64"}}), {}, settings);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] ==
          M::Message{M::Level::Info,
                     "[Policy] effective: held_write_grain=legacy-64 (origin: EDEN_DIRTY_GRAIN; "
                     "compat: known neighbour-byte loss; boundary: process)" +
                         contained_default});
    CHECK(lines[1] == M::Message{M::Level::Info, "[Policy] EDEN_DIRTY_GRAIN is an alias; prefer "
                                                 "EDEN_POLICY=held_write_grain=legacy-64"});
}

TEST_CASE("policy messages: Policy provenance and new grain text", "[policy-pure]") {
    const auto s = Resolve({{"EDEN_POLICY", "held_write_grain=grain-4,contained_images=keep"}});
    const auto lines = P::Describe(s, {}, settings);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] ==
          M::Message{
              M::Level::Info,
              "[Policy] effective: held_write_grain=grain-4 (origin: EDEN_POLICY; experimental: "
              "mitigation: G below 4 B or misaligned remains; boundary: process), "
              "contained_images=keep (origin: EDEN_POLICY; compat; boundary: process)" +
                  native_time_default});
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
                           "compat: known neighbour-byte loss; boundary: process)" +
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
                  {"EDEN_HELD_WRITE_MERGE", "0"},
                  {"EDEN_GPU_SPLITT", "2"}};
    const auto lines = P::Describe(Resolve(), P::CollectObserved(Reader(env)), settings);
    REQUIRE(lines.size() == 4);
    CHECK(lines[1] ==
          M::Message{M::Level::Info,
                     "[Policy] observed (raw values, effect not interpreted; not owned by "
                     "registry): EDEN_GPU_SPLIT=x, EDEN_FLUSH_DRAWS=256, EDEN_CPU_WRITE_PAGES=8 "
                     "(removed rejected experiment; no effect), EDEN_HELD_WRITE_MERGE=0 "
                     "(retired alias: the held-write merge is always on; no effect)"});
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
    const char* origin = std::getenv("POLICY_EXPECT_ORIGIN");
    const char* errors = std::getenv("POLICY_EXPECT_ERRORS");
    REQUIRE(grain);
    REQUIRE(origin);
    REQUIRE(errors);
    const auto& s = P::Session();
    CHECK(Core::DirtyGrainBytes(s.held_write_grain.grain) == std::stoul(grain));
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
    const auto lines = P::Describe(s, {}, settings);
    SetEnv("EDEN_DIRTY_GRAIN", "4");
    SetEnv("EDEN_POLICY", "held_write_grain=grain-4,contained_images=keep");
    CHECK(&P::Session() == &s);
    CHECK(PolicySessionPeer() == &s);
    CHECK(P::Session().held_write_grain.grain == Core::DirtyGrain::B64);
    CHECK(PolicySessionPeer()->discard_contained_images);
    CHECK(P::Describe(P::Session(), {}, settings) == lines);
    CHECK(Core::SessionDirtyGrain() == Core::DirtyGrain::B64);
    CHECK(PolicyPeerGrainBytes() == 64);
    Core::GPUDirtyMemoryManager later;
    CHECK(later.Grain() == Core::DirtyGrain::B64);
}

TEST_CASE("policy: NonDefault lists only the policies off their default mode", "[policy-pure]") {
    CHECK(M::NonDefault(P::kEntries, Resolve().resolution).empty());
    const auto s = Resolve({{"EDEN_POLICY", "gpu_list_reads=entry,native_table_pointers=off"}});
    CHECK(M::NonDefault(P::kEntries, s.resolution) == "native_table_pointers=off, gpu_list_reads=entry");
    // Explicitly selecting the default mode is not "not at default".
    const auto same = Resolve({{"EDEN_POLICY", "gpu_list_reads=auto"}});
    CHECK(M::NonDefault(P::kEntries, same.resolution).empty());
    // docs/draw-path-plan.md 32.215: the new base is the default, except macro_query_reads, back to exact on 2026-11-29
    // (critical-path-study.md 10.83); tools/windows/vibeden.profiles.psd1 "base-nova" still names stale, which is the one
    // key off the default; the same seven at their old defaults are the old arm.
    const auto nova = Resolve({{"EDEN_POLICY",
                                "gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,"
                                "gpu_written_lists=indirect,acquire_equal=latched,native_acquire_fences=idle,"
                                "native_read_back=trap-early"}});
    CHECK(nova.resolution.problems.empty());
    CHECK(M::NonDefault(P::kEntries, nova.resolution) == "macro_query_reads=stale");
    const auto old_arm = Resolve({{"EDEN_POLICY",
                                   "gpu_thread_placement=off,render_thread=off,macro_query_reads=exact,"
                                   "gpu_written_lists=off,acquire_equal=drain,native_acquire_fences=quiet,"
                                   "native_read_back=fence"}});
    CHECK(old_arm.resolution.problems.empty());
    CHECK(M::NonDefault(P::kEntries, old_arm.resolution) ==
          "native_acquire_fences=quiet, gpu_written_lists=off, render_thread=off, gpu_thread_placement=off, "
          "acquire_equal=drain, native_read_back=fence");
    CHECK(old_arm.render_thread == P::RenderThread::Off);
    CHECK_FALSE(old_arm.gpu_thread_placement_pin);
    CHECK_FALSE(old_arm.macro_query_reads_stale);
    CHECK_FALSE(old_arm.gpu_written_lists_cut);
    CHECK_FALSE(old_arm.gpu_written_lists_indirect);
    CHECK_FALSE(old_arm.acquire_equal_latched);
    CHECK(old_arm.native_acquire_fences == P::NativeAcquireFences::Quiet);
    CHECK(old_arm.native_read_back == P::NativeReadBack::Fence);
    // A bad registry says so instead of an empty list that reads as "default".
    M::Resolution broken;
    broken.registry_errors.push_back("x");
    CHECK(M::NonDefault(P::kEntries, broken) == "invalid registry");
}

TEST_CASE("policy acquire_equal: latched by default (32.215), drain selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().acquire_equal_latched);
    CHECK(P::Sel(Resolve().resolution, "acquire_equal").origin == M::Origin::Default);
    CHECK(Resolve({{"EDEN_POLICY", "acquire_equal=latched"}}).acquire_equal_latched);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "acquire_equal=latched"}}), {}, settings)[0].text.ends_with(
        ", acquire_equal=latched (origin: EDEN_POLICY; " + acquire_equal_latched_text + native_read_back_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "acquire_equal=drain"}}), {}, settings)[0].text.ends_with(
        ", acquire_equal=drain (origin: EDEN_POLICY; compat; boundary: process)" + native_read_back_default));
    CHECK_FALSE(Resolve({{"EDEN_POLICY", "acquire_equal=drain"}}).acquire_equal_latched);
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

TEST_CASE("policy native_read_back: trap-early by default (32.215), fence selectable (trap and trap-async retired), said in "
          "the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve().resolution.problems.empty());
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}).native_read_back == P::NativeReadBack::Fence);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=fence (origin: EDEN_POLICY; compat; boundary: process)" + diag_ceiling_default));
    // The policies of its measuring arm do not move it, and it moves none of them (fence leaves idle selected: the
    // puller makes it quiet, 32.202).
    CHECK(Resolve({{"EDEN_POLICY", "native_acquire_fences=quiet,render_thread=off"}}).native_read_back ==
          P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=fence"}}).native_acquire_fences == P::NativeAcquireFences::Idle);
    for (const char* raw : {"native_read_back=Trap", "native_read_back=", "native_read_back=1", "native_read_back=trap",
                            "native_read_back=trap-async", "native_read_back=trap-early,native_read_back=fence"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.native_read_back == P::NativeReadBack::TrapEarly);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("native_read_back")].name == "native_read_back");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes.size() == 3);
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[0].name == "fence");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[1].name == "trap-early");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].modes[2].name == "trap-early-check");
    CHECK(P::kEntries[P::IndexOf("native_read_back")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("native_read_back")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("native_read_back")].parse_alias == nullptr);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::Fence)} == P::kEntries[P::IndexOf("native_read_back")].modes[0].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::TrapEarly)} == P::kEntries[P::IndexOf("native_read_back")].modes[1].name);
    CHECK(std::string_view{P::NativeReadBackName(P::NativeReadBack::TrapEarlyCheck)} == P::kEntries[P::IndexOf("native_read_back")].modes[2].name);
}

TEST_CASE("policy native_read_back: runs as fence outside Vulkan, as selected on it", "[policy-pure]") {
    // docs/draw-path-plan.md 32.216 (D6): only the Vulkan rasterizer lands what a read trap asks for; elsewhere no trap is
    // armed, and with fence in effect native_acquire_fences=idle falls back to quiet (32.202).
    for (const auto mode : {P::NativeReadBack::Fence, P::NativeReadBack::TrapEarly, P::NativeReadBack::TrapEarlyCheck}) {
        INFO(P::NativeReadBackName(mode));
        CHECK(P::NativeReadBackOnBackend(mode, true) == mode);
        CHECK(P::NativeReadBackOnBackend(mode, false) == P::NativeReadBack::Fence);
        CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBackOnBackend(mode, false)));
    }
    // The default, as the session resolves it, takes the traps on Vulkan only.
    CHECK(P::NativeReadBackTraps(P::NativeReadBackOnBackend(Resolve().native_read_back, true)));
    CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBackOnBackend(Resolve().native_read_back, false)));
}


TEST_CASE("policy native_read_back: trap-early and trap-early-check selectable, async with early copies, said in the "
          "effective line", "[policy-pure]") {
    // docs/draw-path-plan.md 32.188.
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}).native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}).resolution.problems.empty());
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-early-check"}}).native_read_back ==
          P::NativeReadBack::TrapEarlyCheck);
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap-early"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap-early (origin: EDEN_POLICY; " + native_read_back_early_text + diag_ceiling_default));
    CHECK(P::Describe(Resolve({{"EDEN_POLICY", "native_read_back=trap-early-check"}}), {}, settings)[0].text.ends_with(
        ", native_read_back=trap-early-check (origin: EDEN_POLICY; experimental: experiment: as trap-early, each read an "
        "early copy serves is compared with a synchronous download; off by default; boundary: process)" +
        diag_ceiling_default));
    for (const auto mode : {P::NativeReadBack::TrapEarly, P::NativeReadBack::TrapEarlyCheck}) {
        CHECK(P::NativeReadBackTraps(mode));
        CHECK(P::NativeReadBackAsync(mode));
        CHECK(P::NativeReadBackEarly(mode));
    }
    CHECK_FALSE(P::NativeReadBackTraps(P::NativeReadBack::Fence));
    CHECK_FALSE(P::NativeReadBackAsync(P::NativeReadBack::Fence));
    CHECK_FALSE(P::NativeReadBackEarly(P::NativeReadBack::Fence));
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-Early"}}).native_read_back == P::NativeReadBack::TrapEarly);
    CHECK(Resolve({{"EDEN_POLICY", "native_read_back=trap-Early"}}).resolution.problems.size() == 1);
}

TEST_CASE("policy draw_handoff: removed (draw-path-plan.md 32.214); naming it is an error, never a default",
          "[policy-pure]") {
    // lean showed no gain over the noise. An item that names it is an unknown policy: the whole EDEN_POLICY is refused
    // with an error, and the other items in it are not applied either.
    for (const char* raw : {"draw_handoff=lean", "draw_handoff=walk", "render_thread=off,draw_handoff=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
        CHECK(s.resolution.problems.front().text.find("unknown policy 'draw_handoff'") != std::string::npos);
        CHECK(s.resolution.problems.front().text.ends_with("; EDEN_POLICY NOT applied"));
        CHECK(P::Sel(s.resolution, "render_thread").origin == M::Origin::Default);
    }
    for (const auto& entry : P::kEntries) {
        CHECK(entry.name != "draw_handoff");
    }
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.find("draw_handoff") == std::string::npos);
}

TEST_CASE("policy diag_ceiling: early-no-flush by default, off selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.3: early-no-flush by default so early read-back copies ride natural submits; off
    // remains selectable.
    CHECK(Resolve().diag_ceiling == P::DiagCeiling::EarlyNoFlush);
    CHECK(P::Sel(Resolve().resolution, "diag_ceiling").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "diag_ceiling").mode == 1);
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_ceiling=early-no-flush"}});
        CHECK(s.diag_ceiling == P::DiagCeiling::EarlyNoFlush);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "diag_ceiling").origin == M::Origin::Policy);
        // It moves no other policy.
        CHECK(s.native_read_back == P::NativeReadBack::TrapEarly);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", diag_ceiling=early-no-flush (origin: EDEN_POLICY; " + diag_ceiling_early_no_flush_text +
            e2_samples_budget_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "diag_ceiling=off"}});
        CHECK(s.diag_ceiling == P::DiagCeiling::Off);
        CHECK(P::Sel(s.resolution, "diag_ceiling").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", diag_ceiling=off (origin: EDEN_POLICY; compat; boundary: process)" + e2_samples_budget_default));
    }
    for (const char* raw : {"diag_ceiling=Early-No-Flush", "diag_ceiling=", "diag_ceiling=on", "diag_ceiling=early_no_flush",
                            "diag_ceiling=early-no-flush,diag_ceiling=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (early-no-flush), with an error.
        CHECK(s.diag_ceiling == P::DiagCeiling::EarlyNoFlush);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].name == "diag_ceiling");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes.size() == 2);
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes[0].name == "off");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].modes[1].name == "early-no-flush");
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].default_mode == 1);
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].alias.empty());
    CHECK(P::kEntries[P::IndexOf("diag_ceiling")].parse_alias == nullptr);
}

TEST_CASE("policy e2_draw_path and e2_buffer_handoff are retired: naming either is an unknown policy, an error",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.55: E2-1 and E2-3 measured no gain (10.52) and were deleted; the path is the one
    // they had with off, and a stale EDEN_POLICY item must fail loudly rather than pass as a no-op (AGENTS.md 5.1).
    Reject("e2_draw_path=off", "unknown policy 'e2_draw_path'");
    Reject("e2_draw_path=e2-1-state", "unknown policy 'e2_draw_path'");
    Reject("e2_buffer_handoff=off", "unknown policy 'e2_buffer_handoff'");
    Reject("e2_samples_budget=e2-2,e2_buffer_handoff=on", "unknown policy 'e2_buffer_handoff'");
}

TEST_CASE("policy e2_samples_budget: e2-2 by default (10.125 P2), off and e2-2a selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.37.2, 10.40 and 10.125 P2: e2-2 is the default; off is the path of before.
    CHECK(Resolve().e2_samples_budget == P::E2SamplesBudget::Full);
    CHECK(P::Sel(Resolve().resolution, "e2_samples_budget").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "e2_samples_budget").mode == 2);
    {
        const auto s = Resolve({{"EDEN_POLICY", "e2_samples_budget=e2-2a"}});
        CHECK(s.e2_samples_budget == P::E2SamplesBudget::Zpass);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "e2_samples_budget").origin == M::Origin::Policy);
        // It moves no other policy.
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", e2_samples_budget=e2-2a (origin: EDEN_POLICY; experimental: experiment: render_thread=on only; a posted "
            "draw or clear with its zpass counter off is not charged to the samples budget; boundary: process)" +
            uniform_keep_reuse_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "e2_samples_budget=e2-2"}});
        CHECK(s.e2_samples_budget == P::E2SamplesBudget::Full);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", e2_samples_budget=e2-2 (origin: EDEN_POLICY; " + e2_samples_budget_e2_2_text +
            uniform_keep_reuse_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "e2_samples_budget=off"}});
        CHECK(s.e2_samples_budget == P::E2SamplesBudget::Off);
        CHECK(P::Sel(s.resolution, "e2_samples_budget").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", e2_samples_budget=off (origin: EDEN_POLICY; compat; boundary: process)" + uniform_keep_reuse_default));
    }
    for (const char* raw : {"e2_samples_budget=e2-2b", "e2_samples_budget=E2-2", "e2_samples_budget=e2_2",
                            "e2_samples_budget=", "e2_samples_budget=on",
                            "e2_samples_budget=e2-2,e2_samples_budget=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (e2-2), with an error.
        CHECK(s.e2_samples_budget == P::E2SamplesBudget::Full);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("e2_samples_budget")];
    CHECK(entry.name == "e2_samples_budget");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "e2-2a");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "e2-2");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 2);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/e2_samples_budget.h Mode has the same values).
    CHECK(static_cast<int>(P::E2SamplesBudget::Off) == 0);
    CHECK(static_cast<int>(P::E2SamplesBudget::Zpass) == 1);
    CHECK(static_cast<int>(P::E2SamplesBudget::Full) == 2);
}

TEST_CASE("policy uniform_keep_reuse: pool by default (10.259), on, off, verify and pool-verify selectable, said in the "
          "effective line; no alias",
          "[policy-pure]") {
    // docs/perf-ledger.md 6.4, critical-path-study.md 10.259 (P2-A): persistent 4x4 MiB UBO ring.
    CHECK(Resolve().uniform_keep_reuse == P::UniformKeepReuse::Pool);
    CHECK(P::Sel(Resolve().resolution, "uniform_keep_reuse").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "uniform_keep_reuse").mode == 3);
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_reuse=off"}});
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Off);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "uniform_keep_reuse").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_reuse=off (origin: EDEN_POLICY; compat; boundary: process)" + exact_query_flush_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_reuse=verify"}});
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_reuse=verify (origin: EDEN_POLICY; experimental: compares guest bytes against a CPU "
            "shadow copy on every kept fast-UBO bind and logs mismatches under [UniformKeep]; boundary: process)" +
            exact_query_flush_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_reuse=on"}});
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::On);
        CHECK(P::Sel(s.resolution, "uniform_keep_reuse").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_reuse=on (origin: EDEN_POLICY; experimental: reuses fast-UBO stream slices within the open "
            "command buffer while no write hits their range (perf-ledger 6.4); boundary: process)" +
            exact_query_flush_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_reuse=pool"}});
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Pool);
        CHECK(P::Sel(s.resolution, "uniform_keep_reuse").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_reuse=pool (origin: EDEN_POLICY; " + uniform_keep_reuse_pool_text +
            exact_query_flush_default));
    }
    CHECK(Resolve({{"EDEN_POLICY", "uniform_keep_reuse=pool-verify"}}).uniform_keep_reuse ==
          P::UniformKeepReuse::PoolVerify);
    for (const char* raw : {"uniform_keep_reuse=ON", "uniform_keep_reuse=true", "uniform_keep_reuse=",
                            "uniform_keep_reuse=on,uniform_keep_reuse=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Pool);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("uniform_keep_reuse")];
    CHECK(entry.name == "uniform_keep_reuse");
    REQUIRE(entry.modes.size() == 5);
    CHECK(entry.modes[0].name == "on");
    CHECK(entry.modes[0].classification == "experimental");
    CHECK(entry.modes[1].name == "off");
    CHECK(entry.modes[1].classification == "compat");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.modes[3].name == "pool");
    CHECK(entry.modes[3].classification == "experimental");
    CHECK(entry.default_mode == 3);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(P::IndexOf("uniform_keep_reuse") == P::kEntries.size() - 25);
}

TEST_CASE("policy exact_query_flush: on by default (10.125), off and verify selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.125 P1: the experiment key EDEN_EXACT_QUERY_FLUSH became this policy, then the
    // default.
    CHECK(Resolve().exact_query_flush == P::ExactQueryFlush::On);
    CHECK(P::Sel(Resolve().resolution, "exact_query_flush").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "exact_query_flush").mode == 1);
    {
        const auto s = Resolve({{"EDEN_POLICY", "exact_query_flush=on"}});
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "exact_query_flush").origin == M::Origin::Policy);
        // It moves no other policy.
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Fence);
        CHECK_FALSE(s.macro_query_reads_stale);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", exact_query_flush=on (origin: EDEN_POLICY; " +
                                                             exact_query_flush_on_text +
                                                             payload_query_on_engine_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "exact_query_flush=verify"}});
        CHECK(s.exact_query_flush == P::ExactQueryFlush::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", exact_query_flush=verify (origin: EDEN_POLICY; " +
                                                             exact_query_flush_verify_text +
                                                             payload_query_on_engine_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "exact_query_flush=off"}});
        CHECK(s.exact_query_flush == P::ExactQueryFlush::Off);
        CHECK(P::Sel(s.resolution, "exact_query_flush").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", exact_query_flush=off (origin: EDEN_POLICY; compat; boundary: process)" + payload_query_on_engine_default));
    }
    // The policy is read whatever render_thread says; the rasterizer says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,exact_query_flush=verify"}}).exact_query_flush ==
          P::ExactQueryFlush::Verify);
    // The old key is not an alias: it selects nothing.
    {
        const auto s = Resolve({{"EDEN_EXACT_QUERY_FLUSH", "verify"}});
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Sel(s.resolution, "exact_query_flush").origin == M::Origin::Default);
    }
    for (const char* raw : {"exact_query_flush=1", "exact_query_flush=Off", "exact_query_flush=", "exact_query_flush=exact",
                            "exact_query_flush=off,exact_query_flush=verify"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (on), with an error.
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("exact_query_flush")];
    CHECK(entry.name == "exact_query_flush");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index.
    CHECK(static_cast<int>(P::ExactQueryFlush::Off) == 0);
    CHECK(static_cast<int>(P::ExactQueryFlush::On) == 1);
    CHECK(static_cast<int>(P::ExactQueryFlush::Verify) == 2);
    CHECK(P::IndexOf("exact_query_flush") == P::kEntries.size() - 24);
}

TEST_CASE("policy payload_query_on_engine: fence by default (10.259), off, on (10.125) and verify (10.133) "
          "selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.125 P1, 10.129 Q1, 10.259: fence is the default since 10.259.
    CHECK(Resolve().payload_query_on_engine == P::PayloadQueryOnEngine::Fence);
    CHECK(P::Sel(Resolve().resolution, "payload_query_on_engine").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "payload_query_on_engine").mode == 3);
    {
        const auto s = Resolve({{"EDEN_POLICY", "exact_query_flush=off,payload_query_on_engine=on"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").origin == M::Origin::Policy);
        // It does not turn exact_query_flush back on: the rasterizer says it is inactive without it.
        CHECK(s.exact_query_flush == P::ExactQueryFlush::Off);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", payload_query_on_engine=on (origin: EDEN_POLICY; " +
                                                             payload_query_on_engine_on_text +
                                                             list_cut_render_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "exact_query_flush=verify,payload_query_on_engine=on"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::On);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::Verify);
        CHECK(s.resolution.problems.empty());
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "payload_query_on_engine=verify"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").origin == M::Origin::Policy);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On); // it moves no other policy
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", payload_query_on_engine=verify (origin: EDEN_POLICY; " +
                                                             payload_query_on_engine_verify_text +
                                                             list_cut_render_wait_default));
    }
    {
        // docs/critical-path-study.md 10.129 Q1, 10.259: fence mode; it does not move coalesced_signal_wait.
        const auto s = Resolve({{"EDEN_POLICY", "payload_query_on_engine=fence"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Fence);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").mode == 3);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None); // it does not select the signal's mode
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(", payload_query_on_engine=fence (origin: EDEN_POLICY; " +
                                                             payload_query_on_engine_fence_text +
                                                             list_cut_render_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "payload_query_on_engine=off"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Off);
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", payload_query_on_engine=off (origin: EDEN_POLICY; compat; boundary: process)" +
            list_cut_render_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_PAYLOAD_QUERY_NO_CATCHUP", "0"}});
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Fence); // the old key is not an alias
        CHECK(P::Sel(s.resolution, "payload_query_on_engine").origin == M::Origin::Default);
    }
    for (const char* raw : {"payload_query_on_engine=0", "payload_query_on_engine=OFF", "payload_query_on_engine=",
                            "payload_query_on_engine=Verify", "payload_query_on_engine=Fence",
                            "payload_query_on_engine=off,payload_query_on_engine=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        // An invalid value keeps the default (fence), with an error.
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Fence);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("payload_query_on_engine")];
    CHECK(entry.name == "payload_query_on_engine");
    REQUIRE(entry.modes.size() == 4);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.modes[3].name == "fence"); // last in the list (10.129 Q1): the earlier modes keep their indices
    CHECK(entry.modes[3].classification == "experimental");
    CHECK(entry.default_mode == 3);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (render_view.h PayloadOnEngineMode has the same values).
    CHECK(static_cast<int>(P::PayloadQueryOnEngine::Off) == 0);
    CHECK(static_cast<int>(P::PayloadQueryOnEngine::On) == 1);
    CHECK(static_cast<int>(P::PayloadQueryOnEngine::Verify) == 2);
    CHECK(static_cast<int>(P::PayloadQueryOnEngine::Fence) == 3);
    CHECK(P::IndexOf("payload_query_on_engine") == P::kEntries.size() - 23);
}

TEST_CASE("policy list_cut_render_wait: all by default, mark and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.129 N1: how far a list cut of the split's front waits for the render thread.
    CHECK(Resolve().list_cut_render_wait == P::ListCutRenderWait::All);
    CHECK(P::Sel(Resolve().resolution, "list_cut_render_wait").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "list_cut_render_wait").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(list_cut_render_wait_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_render_wait=mark"}});
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::Mark);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "list_cut_render_wait").origin == M::Origin::Policy);
        // It moves no other policy.
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.payload_query_on_engine == P::PayloadQueryOnEngine::Fence);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_render_wait=mark (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md "
            "10.129 N1): a list cut waits for the render thread only up to its last packet that writes guest memory "
            "(render_thread=on; inactive otherwise, said in the log); boundary: process)" + list_cut_target_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_render_wait=verify"}});
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_render_wait=verify (origin: EDEN_POLICY; experimental: diagnostic: the mark's wait, then the "
            "full wait as with all, the entry's words compared around it; a difference is counted (disagree) and "
            "logged; boundary: process)" + list_cut_target_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_render_wait=all"}});
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::All);
        CHECK(P::Sel(s.resolution, "list_cut_render_wait").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_render_wait=all (origin: EDEN_POLICY; compat; boundary: process)" + list_cut_target_default));
    }
    // The policy is read whatever render_thread says; the split says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,list_cut_render_wait=mark"}}).list_cut_render_wait ==
          P::ListCutRenderWait::Mark);
    for (const char* raw : {"list_cut_render_wait=Mark", "list_cut_render_wait=1", "list_cut_render_wait=",
                            "list_cut_render_wait=writer", "list_cut_render_wait=all,list_cut_render_wait=mark"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::All); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("list_cut_render_wait")];
    CHECK(entry.name == "list_cut_render_wait");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "all");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "mark");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_thread.h CutRenderWait has the same values).
    CHECK(static_cast<int>(P::ListCutRenderWait::All) == 0);
    CHECK(static_cast<int>(P::ListCutRenderWait::Mark) == 1);
    CHECK(static_cast<int>(P::ListCutRenderWait::Verify) == 2);
    CHECK(P::IndexOf("list_cut_render_wait") == P::kEntries.size() - 22);
}

TEST_CASE("policy list_cut_target: sync by default, writer and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.129 N2: the ring position a list cut of the split's front waits for the back to reach.
    CHECK(Resolve().list_cut_target == P::ListCutTarget::Sync);
    CHECK(P::Sel(Resolve().resolution, "list_cut_target").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "list_cut_target").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(list_cut_target_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_target=writer"}});
        CHECK(s.list_cut_target == P::ListCutTarget::Writer);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "list_cut_target").origin == M::Origin::Policy);
        // It moves no other policy (N1's wait for the render thread above all).
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::All);
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.gpu_written_lists_cut);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_target=writer (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md "
            "10.129 N2): a list cut waits for the back only up to the last entry that may write guest memory through "
            "the GPU; boundary: process)" + posted_blit_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_target=verify"}});
        CHECK(s.list_cut_target == P::ListCutTarget::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_target=verify (origin: EDEN_POLICY; experimental: diagnostic: the wait of sync, the entry "
            "classified at the writer's target and again at the sync one; a difference is counted (disagree) and "
            "logged; boundary: process)" + posted_blit_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_target=sync"}});
        CHECK(s.list_cut_target == P::ListCutTarget::Sync);
        CHECK(P::Sel(s.resolution, "list_cut_target").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", list_cut_target=sync (origin: EDEN_POLICY; compat; boundary: process)" + posted_blit_default));
    }
    // Independent of N1's policy: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "list_cut_render_wait=mark,list_cut_target=writer"}});
        CHECK(s.list_cut_render_wait == P::ListCutRenderWait::Mark);
        CHECK(s.list_cut_target == P::ListCutTarget::Writer);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"list_cut_target=Writer", "list_cut_target=1", "list_cut_target=", "list_cut_target=mark",
                            "list_cut_target=sync,list_cut_target=writer"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.list_cut_target == P::ListCutTarget::Sync); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("list_cut_target")];
    CHECK(entry.name == "list_cut_target");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "sync");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "writer");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_thread.h CutTarget has the same values).
    CHECK(static_cast<int>(P::ListCutTarget::Sync) == 0);
    CHECK(static_cast<int>(P::ListCutTarget::Writer) == 1);
    CHECK(static_cast<int>(P::ListCutTarget::Verify) == 2);
    CHECK(P::IndexOf("list_cut_target") == P::kEntries.size() - 21);
}

TEST_CASE("policy posted_blit: on by default (10.163 item 5), off, verify, proven-verify and proven selectable, "
          "said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.129 B1, 10.163 item 5, and 10.251/10.257 P2-B: surface copy posting modes.
    CHECK(Resolve().posted_blit == P::PostedBlit::On);
    CHECK(P::Sel(Resolve().resolution, "posted_blit").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "posted_blit").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(posted_blit_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=on"}});
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_blit").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it needs above all).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.list_cut_target == P::ListCutTarget::Sync);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_blit=on (origin: EDEN_POLICY; " + posted_blit_on_text + wfi_guest_sync_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=verify"}});
        CHECK(s.posted_blit == P::PostedBlit::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_blit=verify (origin: EDEN_POLICY; experimental: diagnostic: the path of off, each copy that "
            "would be posted checked to answer true; a false answer is counted (disagree) and logged; boundary: "
            "process)" + wfi_guest_sync_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=proven-verify"}});
        CHECK(s.posted_blit == P::PostedBlit::ProvenVerify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_blit").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_blit=proven-verify (origin: EDEN_POLICY; experimental: diagnostic (critical-path-study.md "
            "10.251, 10.257 P2-B): the path of off, checks non-must_accelerate copies proved by "
            "TextureCache::ConfirmedGpuImages against BlitImage; a false answer without external eviction is counted "
            "(proven_disagree) and logged; boundary: process)" +
            wfi_guest_sync_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=proven"}});
        CHECK(s.posted_blit == P::PostedBlit::Proven);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_blit").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_blit=proven (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md "
            "10.251, 10.257 P2-B): on, plus non-must_accelerate copies proved by TextureCache::ConfirmedGpuImages "
            "posted with must_accelerate=true on the proven packet; software copies stay synchronous "
            "(render_thread=on; inactive otherwise, said in the log); boundary: process)" +
            wfi_guest_sync_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=off"}});
        CHECK(s.posted_blit == P::PostedBlit::Off);
        CHECK(P::Sel(s.resolution, "posted_blit").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_blit=off (origin: EDEN_POLICY; compat; boundary: process)" + wfi_guest_sync_default));
    }
    // The policy is read whatever render_thread says; the rasterizer says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,posted_blit=on"}}).posted_blit == P::PostedBlit::On);
    for (const char* raw : {"posted_blit=On", "posted_blit=1", "posted_blit=", "posted_blit=sync",
                            "posted_blit=force", "posted_blit=off,posted_blit=on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.posted_blit == P::PostedBlit::On); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("posted_blit")];
    CHECK(entry.name == "posted_blit");
    REQUIRE(entry.modes.size() == 5);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.modes[3].name == "proven-verify");
    CHECK(entry.modes[3].classification == "experimental");
    CHECK(entry.modes[4].name == "proven");
    CHECK(entry.modes[4].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h PostedBlitMode has the same values).
    CHECK(static_cast<int>(P::PostedBlit::Off) == 0);
    CHECK(static_cast<int>(P::PostedBlit::On) == 1);
    CHECK(static_cast<int>(P::PostedBlit::Verify) == 2);
    CHECK(static_cast<int>(P::PostedBlit::ProvenVerify) == 3);
    CHECK(static_cast<int>(P::PostedBlit::Proven) == 4);
    CHECK(P::IndexOf("posted_blit") == P::kEntries.size() - 20);
}

TEST_CASE("policy wfi_guest_sync: carry by default (10.163 item 5), refuse and verify selectable, said in the effective "
          "line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.129 W1 and 10.163 item 5: a posted wait for idle carries the guest streamer's
    // pending values; refuse is the path of before.
    CHECK(Resolve().wfi_guest_sync == P::WfiGuestSync::Carry);
    CHECK(P::Sel(Resolve().resolution, "wfi_guest_sync").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "wfi_guest_sync").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(wfi_guest_sync_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "wfi_guest_sync=carry"}});
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Carry);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "wfi_guest_sync").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it needs above all).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", wfi_guest_sync=carry (origin: EDEN_POLICY; " + wfi_guest_sync_carry_text +
            coalesced_signal_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "wfi_guest_sync=verify"}});
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", wfi_guest_sync=verify (origin: EDEN_POLICY; experimental: diagnostic: the path of refuse, the values "
            "carry would take compared with the ones synchronized after the catch-up; a difference is counted "
            "(disagree) and logged; boundary: process)" + coalesced_signal_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "wfi_guest_sync=refuse"}});
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Refuse);
        CHECK(P::Sel(s.resolution, "wfi_guest_sync").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", wfi_guest_sync=refuse (origin: EDEN_POLICY; compat; boundary: process)" + coalesced_signal_wait_default));
    }
    // Independent of B1's policy: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=on,wfi_guest_sync=verify"}});
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Verify);
        CHECK(s.resolution.problems.empty());
    }
    // The policy is read whatever render_thread says; the rasterizer says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,wfi_guest_sync=carry"}}).wfi_guest_sync == P::WfiGuestSync::Carry);
    for (const char* raw : {"wfi_guest_sync=Carry", "wfi_guest_sync=1", "wfi_guest_sync=", "wfi_guest_sync=on",
                            "wfi_guest_sync=refuse,wfi_guest_sync=carry"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Carry); // an invalid value keeps the default, with an error
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("wfi_guest_sync")];
    CHECK(entry.name == "wfi_guest_sync");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "refuse");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "carry");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h WfiGuestSyncMode has the same values).
    CHECK(static_cast<int>(P::WfiGuestSync::Refuse) == 0);
    CHECK(static_cast<int>(P::WfiGuestSync::Carry) == 1);
    CHECK(static_cast<int>(P::WfiGuestSync::Verify) == 2);
    CHECK(P::IndexOf("wfi_guest_sync") == P::kEntries.size() - 19);
}

TEST_CASE("policy coalesced_signal_wait: none by default (10.259), catchup selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.129 F1, 10.259: a coalesced signal with the fences not delayed does not catch the
    // render thread up.
    CHECK(Resolve().coalesced_signal_wait == P::CoalescedSignalWait::None);
    CHECK(P::Sel(Resolve().resolution, "coalesced_signal_wait").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "coalesced_signal_wait").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(coalesced_signal_wait_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "coalesced_signal_wait=none"}});
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "coalesced_signal_wait").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it needs above all).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Carry);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", coalesced_signal_wait=none (origin: EDEN_POLICY; " + coalesced_signal_wait_none_text +
            posted_buffer_ops_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "coalesced_signal_wait=catchup"}});
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::Catchup);
        CHECK(P::Sel(s.resolution, "coalesced_signal_wait").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", coalesced_signal_wait=catchup (origin: EDEN_POLICY; compat; boundary: process)" + posted_buffer_ops_default));
    }
    {
        // docs/critical-path-study.md 10.176 FN2: post is a third mode; it moves no other policy (download_lots stays direct,
        // the rasterizer says in the log that post then acts as on).
        const auto s = Resolve({{"EDEN_POLICY", "posted_fence=post"}});
        CHECK(s.posted_fence == P::PostedFence::Post);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_fence").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "posted_fence").mode == 2);
        CHECK(s.download_lots == P::DownloadLots::Direct);
        CHECK(s.submit_in_packet == P::SubmitInPacket::Off);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_fence=post (origin: EDEN_POLICY; experimental: critical-path-study.md 10.176 FN2: on's skip, and a "
            "sync point, a reference fence and a release owed by the coalesced mark are posted as a Fence packet the "
            "render thread plays (render_thread=on and download_lots=positional; acts as on otherwise, said in the log); "
            "boundary: process)" + handle_table_read_default));
    }
    // Independent of the other posted-path policies: they can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "wfi_guest_sync=carry,coalesced_signal_wait=none"}});
        CHECK(s.wfi_guest_sync == P::WfiGuestSync::Carry);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.resolution.problems.empty());
    }
    // The policy is read whatever render_thread says; the rasterizer says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,coalesced_signal_wait=none"}}).coalesced_signal_wait ==
          P::CoalescedSignalWait::None);
    // There is no verify, and no other value: an invalid value keeps the default, with an error.
    for (const char* raw : {"coalesced_signal_wait=verify", "coalesced_signal_wait=None", "coalesced_signal_wait=1",
                            "coalesced_signal_wait=", "coalesced_signal_wait=on",
                            "coalesced_signal_wait=none,coalesced_signal_wait=catchup"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("coalesced_signal_wait")];
    CHECK(entry.name == "coalesced_signal_wait");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "catchup");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "none");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h CoalescedSignalWaitMode has the same values).
    CHECK(static_cast<int>(P::CoalescedSignalWait::Catchup) == 0);
    CHECK(static_cast<int>(P::CoalescedSignalWait::None) == 1);
    CHECK(P::IndexOf("coalesced_signal_wait") == P::kEntries.size() - 18);
}

TEST_CASE("policy posted_buffer_ops: on by default, off and staged selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.133 B2: a DMA buffer copy or clear posted to the render thread.
    CHECK(Resolve().posted_buffer_ops == P::PostedBufferOps::On);
    CHECK(P::Sel(Resolve().resolution, "posted_buffer_ops").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "posted_buffer_ops").mode == 2);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(posted_buffer_ops_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_buffer_ops=on"}});
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_buffer_ops").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it needs above all).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.exact_query_flush == P::ExactQueryFlush::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_buffer_ops=on (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md "
            "10.133 B2, 10.141 IU1): a DMA buffer copy or clear (or, with render_marks=ledger, an inline upload) whose "
            "fences, guard and list pages allow it is posted to the render thread instead of catching it up "
            "(render_thread=on; inactive otherwise, said in the log); boundary: process)" +
            cpu_write_texture_notice_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_buffer_ops=staged"}});
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::Staged);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_buffer_ops=staged (origin: EDEN_POLICY; experimental: diagnostic: a DMA buffer copy or clear (or, "
            "with render_marks=ledger, an inline upload) that could be posted runs in a detached command scope replayed "
            "on the back thread after the catch-up of before; boundary: process)" + cpu_write_texture_notice_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_buffer_ops=off"}});
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::Off);
        CHECK(P::Sel(s.resolution, "posted_buffer_ops").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_buffer_ops=off (origin: EDEN_POLICY; compat; boundary: process)" +
            cpu_write_texture_notice_default));
    }
    // Independent of the other posted-path policies: they can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_blit=on,coalesced_signal_wait=none,posted_buffer_ops=on"}});
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        CHECK(s.resolution.problems.empty());
    }
    // The policy is read whatever render_thread says; the rasterizer says it is inactive without render_thread=on.
    CHECK(Resolve({{"EDEN_POLICY", "render_thread=off,posted_buffer_ops=on"}}).posted_buffer_ops == P::PostedBufferOps::On);
    // There is no verify, and no other value: an invalid value keeps the default, with an error.
    for (const char* raw : {"posted_buffer_ops=verify", "posted_buffer_ops=On", "posted_buffer_ops=2", "posted_buffer_ops=",
                            "posted_buffer_ops=post", "posted_buffer_ops=on,posted_buffer_ops=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("posted_buffer_ops")];
    CHECK(entry.name == "posted_buffer_ops");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "staged");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "on");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 2);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h PostedBufferOpsMode has the same values).
    CHECK(static_cast<int>(P::PostedBufferOps::Off) == 0);
    CHECK(static_cast<int>(P::PostedBufferOps::Staged) == 1);
    CHECK(static_cast<int>(P::PostedBufferOps::On) == 2);
    CHECK(P::IndexOf("posted_buffer_ops") == P::kEntries.size() - 17);
}

TEST_CASE("policy cpu_write_texture_notice: map by default, locked and verify selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.133 T2: the texture half of a guest CPU write, by the texture owner's quiet bit.
    CHECK(Resolve().cpu_write_texture_notice == P::CpuWriteTextureNotice::Map);
    CHECK(P::Sel(Resolve().resolution, "cpu_write_texture_notice").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "cpu_write_texture_notice").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(cpu_write_texture_notice_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_texture_notice=map"}});
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Map);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "cpu_write_texture_notice").origin == M::Origin::Policy);
        // It moves no other policy (the held write answer, the other half of the same write, above all).
        CHECK(s.held_write_answer_mirror);
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_texture_notice=map (origin: EDEN_POLICY; experimental: relaxed, declared "
            "(critical-path-study.md 10.133 T2): a guest write whose pages the texture owner left quiet is not told to "
            "the texture cache before the store, but tested again after it (Vulkan only; the other renderers stay "
            "locked); boundary: process)" + compute_sides_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_texture_notice=verify"}});
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_texture_notice=verify (origin: EDEN_POLICY; experimental: diagnostic: the path of locked, each "
            "range the texture owner's bits call quiet judged against the classification under the lock; a difference "
            "is counted (disagree) and logged; boundary: process)" + compute_sides_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_texture_notice=locked"}});
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Locked);
        CHECK(P::Sel(s.resolution, "cpu_write_texture_notice").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_texture_notice=locked (origin: EDEN_POLICY; compat; boundary: process)" +
            compute_sides_default));
    }
    // Independent of the held write answer: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "held_write_answer=lock,cpu_write_texture_notice=map"}});
        CHECK_FALSE(s.held_write_answer_mirror);
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Map);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"cpu_write_texture_notice=Map", "cpu_write_texture_notice=1", "cpu_write_texture_notice=",
                            "cpu_write_texture_notice=on", "cpu_write_texture_notice=map,cpu_write_texture_notice=locked"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Map); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("cpu_write_texture_notice")];
    CHECK(entry.name == "cpu_write_texture_notice");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "locked");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "map");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index.
    CHECK(static_cast<int>(P::CpuWriteTextureNotice::Locked) == 0);
    CHECK(static_cast<int>(P::CpuWriteTextureNotice::Map) == 1);
    CHECK(static_cast<int>(P::CpuWriteTextureNotice::Verify) == 2);
    CHECK(P::IndexOf("cpu_write_texture_notice") == P::kEntries.size() - 16);
}

TEST_CASE("policy compute_sides: joint by default, split selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/critical-path-study.md 10.141 DC1: the order of the parts of a compute dispatch's configuration.
    CHECK(Resolve().compute_sides == P::ComputeSides::Joint);
    CHECK(P::Sel(Resolve().resolution, "compute_sides").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "compute_sides").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(compute_sides_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_sides=split"}});
        CHECK(s.compute_sides == P::ComputeSides::Split);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "compute_sides").origin == M::Origin::Policy);
        // It moves no other policy (the posted paths above all: split posts nothing).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        CHECK(s.cpu_write_texture_notice == P::CpuWriteTextureNotice::Map);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", compute_sides=split (origin: EDEN_POLICY; experimental: diagnostic: a compute dispatch configures its buffer "
            "side whole before its texture side, on the same thread (critical-path-study.md 10.141 DC1; texel buffer "
            "pipelines stay joint, counted); boundary: process)" + posted_fence_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "compute_sides=joint"}});
        CHECK(s.compute_sides == P::ComputeSides::Joint);
        CHECK(P::Sel(s.resolution, "compute_sides").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", compute_sides=joint (origin: EDEN_POLICY; compat; boundary: process)" + posted_fence_default));
    }
    // Independent of the render thread: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_thread=off,compute_sides=split"}});
        CHECK(s.render_thread == P::RenderThread::Off);
        CHECK(s.compute_sides == P::ComputeSides::Split);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"compute_sides=Split", "compute_sides=1", "compute_sides=", "compute_sides=on",
                            "compute_sides=split,compute_sides=joint"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.compute_sides == P::ComputeSides::Joint); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("compute_sides")];
    CHECK(entry.name == "compute_sides");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "joint");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "split");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h ComputeSidesMode has the same values).
    CHECK(static_cast<int>(P::ComputeSides::Joint) == 0);
    CHECK(static_cast<int>(P::ComputeSides::Split) == 1);
    CHECK(P::IndexOf("compute_sides") == P::kEntries.size() - 15);
}

TEST_CASE("policy posted_fence: on by default, off and post selectable, said in the effective line; no alias", "[policy-pure]") {
    // docs/critical-path-study.md 10.141 FN1 as shrunk by 10.147 FN1-B3: nothing is posted; on skips an empty release.
    CHECK(Resolve().posted_fence == P::PostedFence::On);
    CHECK(P::Sel(Resolve().resolution, "posted_fence").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "posted_fence").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(posted_fence_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_fence=on"}});
        CHECK(s.posted_fence == P::PostedFence::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_fence").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it needs, and the coalesced signal it shares the mark with).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.posted_buffer_ops == P::PostedBufferOps::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_fence=on (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md 10.147 "
            "FN1): ReleaseFences(false) with the pending-coalesced mark off and the render thread caught up is skipped "
            "on the back thread, with no catch-up and no fence manager call (render_thread=on; inactive otherwise, "
            "said in the log); boundary: process)" + handle_table_read_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_fence=off"}});
        CHECK(s.posted_fence == P::PostedFence::Off);
        CHECK(P::Sel(s.resolution, "posted_fence").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_fence=off (origin: EDEN_POLICY; compat; boundary: process)" + handle_table_read_default));
    }
    // Independent of the other posted-path policies: they can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_fence=on,coalesced_signal_wait=none,posted_blit=on"}});
        CHECK(s.posted_fence == P::PostedFence::On);
        CHECK(s.coalesced_signal_wait == P::CoalescedSignalWait::None);
        CHECK(s.posted_blit == P::PostedBlit::On);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"posted_fence=On", "posted_fence=1", "posted_fence=", "posted_fence=verify",
                            "posted_fence=Post", "posted_fence=on,posted_fence=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.posted_fence == P::PostedFence::On); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("posted_fence")];
    CHECK(entry.name == "posted_fence");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "post");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h PostedFenceMode has the same values).
    CHECK(static_cast<int>(P::PostedFence::Off) == 0);
    CHECK(static_cast<int>(P::PostedFence::On) == 1);
    CHECK(static_cast<int>(P::PostedFence::Post) == 2);
    CHECK(P::IndexOf("posted_fence") == P::kEntries.size() - 14);
}

TEST_CASE("policy handle_table_read: staged by default (10.259), lend selectable and the retired verify mode is "
          "rejected",
          "[policy-pure]") {
    CHECK(Resolve().handle_table_read == P::HandleTableRead::Staged);
    CHECK(P::Sel(Resolve().resolution, "handle_table_read").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "handle_table_read").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(handle_table_read_default));

    const auto selected = Resolve({{"EDEN_POLICY", "handle_table_read=lend,posted_fence=on,gpu_written_lists=off"}});
    CHECK(selected.handle_table_read == P::HandleTableRead::Lend);
    CHECK(P::Sel(selected.resolution, "handle_table_read").origin == M::Origin::Policy);
    CHECK(selected.posted_fence == P::PostedFence::On);
    CHECK_FALSE(selected.gpu_written_lists_cut);
    CHECK(selected.resolution.problems.empty());
    CHECK(P::Describe(selected, {}, settings)[0].text.ends_with(
        ", handle_table_read=lend (origin: EDEN_POLICY; compat; boundary: process)" + uniform_keep_index_default));

    const auto staged = Resolve({{"EDEN_POLICY", "handle_table_read=staged"}});
    CHECK(staged.handle_table_read == P::HandleTableRead::Staged);
    CHECK(staged.resolution.problems.empty());
    CHECK(P::Describe(staged, {}, settings)[0].text.ends_with(
        ", handle_table_read=staged (origin: EDEN_POLICY; " + handle_table_read_staged_text +
        uniform_keep_index_default));

    for (const char* raw : {"handle_table_read=verify", "handle_table_read=on",
                            "handle_table_read=", "handle_table_read=lend,handle_table_read=lend"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.handle_table_read == P::HandleTableRead::Staged);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("handle_table_read")];
    CHECK(entry.name == "handle_table_read");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "lend");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "staged");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::HandleTableRead::Lend) == 0);
    CHECK(static_cast<int>(P::HandleTableRead::Staged) == 1);
    CHECK(P::IndexOf("handle_table_read") == P::kEntries.size() - 13);
}

TEST_CASE("policy uniform_keep_index: sweep by default, page and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.145 UB1: how a guest write finds the uniform keeps it ends.
    CHECK(Resolve().uniform_keep_index == P::UniformKeepIndex::Sweep);
    CHECK(P::Sel(Resolve().resolution, "uniform_keep_index").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "uniform_keep_index").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(uniform_keep_index_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_index=page"}});
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Page);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "uniform_keep_index").origin == M::Origin::Policy);
        // It moves no other policy (the keeps it indexes stay in pool mode).
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Pool);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_index=page (origin: EDEN_POLICY; experimental: a guest write looks up the uniform keeps it "
            "ends by the pages of the ledger's uniform keep owner instead of testing every slot; an index in doubt "
            "sweeps (critical-path-study.md 10.145 UB1; where keeps exist); boundary: process)" +
            render_marks_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_index=verify"}});
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_index=verify (origin: EDEN_POLICY; experimental: diagnostic: the sweep decides, and the keeps "
            "the page index would have ended are compared with it; a difference is counted (disagree) and logged; "
            "boundary: process)" +
            render_marks_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_index=sweep"}});
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Sweep);
        CHECK(P::Sel(s.resolution, "uniform_keep_index").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", uniform_keep_index=sweep (origin: EDEN_POLICY; compat; boundary: process)" + render_marks_default));
    }
    // Independent of the keeps' own policy: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "uniform_keep_index=page,uniform_keep_reuse=verify"}});
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Page);
        CHECK(s.uniform_keep_reuse == P::UniformKeepReuse::Verify);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"uniform_keep_index=Page", "uniform_keep_index=1", "uniform_keep_index=",
                            "uniform_keep_index=Verify", "uniform_keep_index=on",
                            "uniform_keep_index=page,uniform_keep_index=sweep"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Sweep); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("uniform_keep_index")];
    CHECK(entry.name == "uniform_keep_index");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "sweep");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "page");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/page_ledger.h UniformKeepIndex::Mode has the same values).
    CHECK(static_cast<int>(P::UniformKeepIndex::Sweep) == 0);
    CHECK(static_cast<int>(P::UniformKeepIndex::Page) == 1);
    CHECK(static_cast<int>(P::UniformKeepIndex::Verify) == 2);
    CHECK(P::IndexOf("uniform_keep_index") == P::kEntries.size() - 12);
}

TEST_CASE("policy render_marks: sticky by default, ledger and verify selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.153 U4: what the back thread's stream-write guard asks before a write.
    CHECK(Resolve().render_marks == P::RenderMarks::Sticky);
    CHECK(P::Sel(Resolve().resolution, "render_marks").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "render_marks").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(render_marks_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_marks=ledger"}});
        CHECK(s.render_marks == P::RenderMarks::Ledger);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "render_marks").origin == M::Origin::Policy);
        // It moves no other policy (the render thread it acts under stays on).
        CHECK(s.render_thread == P::RenderThread::On);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", render_marks=ledger (origin: EDEN_POLICY; experimental: the stream-write guard asks the page ledger: a live "
            "image catches the render thread up to everything posted, a pending position only up to its packet "
            "(critical-path-study.md 10.153 U4; render_thread=on); boundary: process)" +
            read_landing_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_marks=verify"}});
        CHECK(s.render_marks == P::RenderMarks::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", render_marks=verify (origin: EDEN_POLICY; experimental: diagnostic: the sticky marks decide, and the "
            "ledger's answer is compared with them; the ledger waiting where the marks run ahead is counted (disagree) "
            "and logged; boundary: process)" +
            read_landing_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_marks=sticky"}});
        CHECK(s.render_marks == P::RenderMarks::Sticky);
        CHECK(P::Sel(s.resolution, "render_marks").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", render_marks=sticky (origin: EDEN_POLICY; compat; boundary: process)" + read_landing_default));
    }
    // Independent of the other policy of the same ledger: both can be named together.
    {
        const auto s = Resolve({{"EDEN_POLICY", "render_marks=ledger,uniform_keep_index=page"}});
        CHECK(s.render_marks == P::RenderMarks::Ledger);
        CHECK(s.uniform_keep_index == P::UniformKeepIndex::Page);
        CHECK(s.resolution.problems.empty());
    }
    for (const char* raw : {"render_marks=Ledger", "render_marks=1", "render_marks=", "render_marks=on",
                            "render_marks=marks", "render_marks=ledger,render_marks=sticky"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.render_marks == P::RenderMarks::Sticky); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("render_marks")];
    CHECK(entry.name == "render_marks");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "sticky");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "ledger");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/page_ledger.h RenderMarks::Mode has the same values).
    CHECK(static_cast<int>(P::RenderMarks::Sticky) == 0);
    CHECK(static_cast<int>(P::RenderMarks::Ledger) == 1);
    CHECK(static_cast<int>(P::RenderMarks::Verify) == 2);
    CHECK(P::IndexOf("render_marks") == P::kEntries.size() - 11);
}

TEST_CASE("policy read_landing: batch by default (10.171 item 2), entry selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.163 item 2 (LR1) and 10.171 item 2: how the buffer cache lands the read downloads a
    // call pops; entry is the path of before.
    CHECK(Resolve().read_landing == P::ReadLanding::Batch);
    CHECK(P::Sel(Resolve().resolution, "read_landing").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "read_landing").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(read_landing_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "read_landing=batch"}});
        CHECK(s.read_landing == P::ReadLanding::Batch);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "read_landing").origin == M::Origin::Policy);
        // It moves no other policy (the read-back mode it acts under stays at its default).
        CHECK(s.native_read_back == Resolve().native_read_back);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", read_landing=batch (origin: EDEN_POLICY; " + read_landing_batch_text + posted_dispatch_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "read_landing=entry"}});
        CHECK(s.read_landing == P::ReadLanding::Entry);
        CHECK(P::Sel(s.resolution, "read_landing").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", read_landing=entry (origin: EDEN_POLICY; compat; boundary: process)" + posted_dispatch_default));
    }
    for (const char* raw : {"read_landing=Batch", "read_landing=1", "read_landing=", "read_landing=on",
                            "read_landing=lot", "read_landing=batch,read_landing=entry"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.read_landing == P::ReadLanding::Batch); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("read_landing")];
    CHECK(entry.name == "read_landing");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "entry");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "batch");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::ReadLanding::Entry) == 0);
    CHECK(static_cast<int>(P::ReadLanding::Batch) == 1);
    CHECK(P::IndexOf("read_landing") == P::kEntries.size() - 10);
}

TEST_CASE("policy posted_dispatch: off by default, on selectable, said in the effective line; no verify, no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.153 DC3: a direct compute dispatch posted to the render thread.
    CHECK(Resolve().posted_dispatch == P::PostedDispatch::Off);
    CHECK(P::Sel(Resolve().resolution, "posted_dispatch").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "posted_dispatch").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(posted_dispatch_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_dispatch=on"}});
        CHECK(s.posted_dispatch == P::PostedDispatch::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "posted_dispatch").origin == M::Origin::Policy);
        // It moves no other policy: the split order it needs is not turned on by it (the log says it is inactive).
        CHECK(s.compute_sides == P::ComputeSides::Joint);
        CHECK(s.render_thread == Resolve().render_thread);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_dispatch=on (origin: EDEN_POLICY; experimental: relaxed, declared (critical-path-study.md 10.153 "
            "DC3): a direct compute dispatch is posted to the render thread instead of catching it up; its texture half "
            "and its dispatch are recorded there (render_thread=on and compute_sides=split; inactive otherwise, said in "
            "the log); boundary: process)" +
            download_lots_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_dispatch=on,compute_sides=split"}});
        CHECK(s.posted_dispatch == P::PostedDispatch::On);
        CHECK(s.compute_sides == P::ComputeSides::Split);
        CHECK(s.resolution.problems.empty());
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "posted_dispatch=off"}});
        CHECK(s.posted_dispatch == P::PostedDispatch::Off);
        CHECK(P::Sel(s.resolution, "posted_dispatch").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", posted_dispatch=off (origin: EDEN_POLICY; compat; boundary: process)" + download_lots_default));
    }
    for (const char* raw : {"posted_dispatch=On", "posted_dispatch=1", "posted_dispatch=", "posted_dispatch=verify",
                            "posted_dispatch=split", "posted_dispatch=on,posted_dispatch=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.posted_dispatch == P::PostedDispatch::Off); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("posted_dispatch")];
    CHECK(entry.name == "posted_dispatch");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/render_view.h PostedDispatchMode has the same values).
    CHECK(static_cast<int>(P::PostedDispatch::Off) == 0);
    CHECK(static_cast<int>(P::PostedDispatch::On) == 1);
    CHECK(P::IndexOf("posted_dispatch") == P::kEntries.size() - 9);
}

TEST_CASE("policy download_lots: direct by default, positional selectable, said in the effective line; no verify, no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.152 SB2 (foundation): the buffer cache's download lots by packet position.
    CHECK(Resolve().download_lots == P::DownloadLots::Direct);
    CHECK(P::Sel(Resolve().resolution, "download_lots").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "download_lots").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(download_lots_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "download_lots=positional"}});
        CHECK(s.download_lots == P::DownloadLots::Positional);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "download_lots").origin == M::Origin::Policy);
        // It moves no other policy: the render thread it acts under is not turned on by it (the log says it is inactive).
        CHECK(s.render_thread == Resolve().render_thread);
        CHECK(s.posted_dispatch == P::PostedDispatch::Off);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", download_lots=positional (origin: EDEN_POLICY; experimental: foundation (critical-path-study.md 10.152 "
            "SB2): a download the back queues while it prepares a posted packet waits in that packet's lot until a commit "
            "at or after the packet takes it (render_thread=on; inactive otherwise, said in the log); boundary: process)" +
            submit_in_packet_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "download_lots=direct"}});
        CHECK(s.download_lots == P::DownloadLots::Direct);
        CHECK(P::Sel(s.resolution, "download_lots").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", download_lots=direct (origin: EDEN_POLICY; compat; boundary: process)" + submit_in_packet_default));
    }
    for (const char* raw : {"download_lots=Positional", "download_lots=1", "download_lots=", "download_lots=verify",
                            "download_lots=position", "download_lots=positional,download_lots=direct"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.download_lots == P::DownloadLots::Direct); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("download_lots")];
    CHECK(entry.name == "download_lots");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "direct");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "positional");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/buffer_cache/download_lots.h Mode has the same values).
    CHECK(static_cast<int>(P::DownloadLots::Direct) == 0);
    CHECK(static_cast<int>(P::DownloadLots::Positional) == 1);
    CHECK(P::IndexOf("download_lots") == P::kEntries.size() - 8);
}

TEST_CASE("policy submit_in_packet: off by default, on selectable, said in the effective line; no verify, no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.152 SB3 (foundation): the render thread's submission inside a posted packet.
    CHECK(Resolve().submit_in_packet == P::SubmitInPacket::Off);
    CHECK(P::Sel(Resolve().resolution, "submit_in_packet").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "submit_in_packet").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(submit_in_packet_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "submit_in_packet=on"}});
        CHECK(s.submit_in_packet == P::SubmitInPacket::On);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "submit_in_packet").origin == M::Origin::Policy);
        // It moves no other policy: the render thread it acts under is not turned on by it (the log says it is inactive).
        CHECK(s.render_thread == Resolve().render_thread);
        CHECK(s.download_lots == P::DownloadLots::Direct);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", submit_in_packet=on (origin: EDEN_POLICY; experimental: foundation (critical-path-study.md 10.152 SB3): "
            "inside a posted packet the samples counter submits without publishing a cap and waits for its recording "
            "tick on the device (render_thread=on; inactive otherwise, said in the log); boundary: process)" +
            guest_read_protection_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "submit_in_packet=off"}});
        CHECK(s.submit_in_packet == P::SubmitInPacket::Off);
        CHECK(P::Sel(s.resolution, "submit_in_packet").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", submit_in_packet=off (origin: EDEN_POLICY; compat; boundary: process)" + guest_read_protection_default));
    }
    for (const char* raw : {"submit_in_packet=On", "submit_in_packet=1", "submit_in_packet=", "submit_in_packet=verify",
                            "submit_in_packet=flush", "submit_in_packet=on,submit_in_packet=off"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.submit_in_packet == P::SubmitInPacket::Off); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("submit_in_packet")];
    CHECK(entry.name == "submit_in_packet");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "off");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "on");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/submit_in_packet.h Mode has the same values).
    CHECK(static_cast<int>(P::SubmitInPacket::Off) == 0);
    CHECK(static_cast<int>(P::SubmitInPacket::On) == 1);
    CHECK(P::IndexOf("submit_in_packet") == P::kEntries.size() - 7);
}

TEST_CASE("policy guest_read_protection: owner by default, blanket and verify selectable, said in the effective line; no "
          "alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.164 (GR1), 10.231 (GR2): who stops a guest read of a cached page.
    CHECK(Resolve().guest_read_protection == P::GuestReadProtection::Owner);
    CHECK(P::Sel(Resolve().resolution, "guest_read_protection").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "guest_read_protection").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(guest_read_protection_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_read_protection=verify"}});
        CHECK(s.guest_read_protection == P::GuestReadProtection::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "guest_read_protection").origin == M::Origin::Policy);
        // It moves no other policy: the read-back mode it needs stays at its default (the core says when it is inactive).
        CHECK(s.native_read_back == Resolve().native_read_back);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", guest_read_protection=verify (origin: EDEN_POLICY; experimental: diagnostic: the blanket protection, with "
            "the owner map kept in shadow; a flush a read finds over no armed page is counted (disagree) and logged "
            "(critical-path-study.md 10.164); boundary: process)" +
            cpu_write_buffer_notice_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_read_protection=owner"}});
        CHECK(s.guest_read_protection == P::GuestReadProtection::Owner);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", guest_read_protection=owner (origin: EDEN_POLICY; experimental: only guest pages with a GPU owner stop the "
            "guest's reads (critical-path-study.md 10.231 GR2; Vulkan, read traps, reactive flushing, fastmem, not NCE; "
            "runs as blanket otherwise, said in the log); boundary: process)" +
            cpu_write_buffer_notice_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "guest_read_protection=blanket"}});
        CHECK(s.guest_read_protection == P::GuestReadProtection::Blanket);
        CHECK(P::Sel(s.resolution, "guest_read_protection").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", guest_read_protection=blanket (origin: EDEN_POLICY; compat; boundary: process)" +
            cpu_write_buffer_notice_default));
    }
    for (const char* raw : {"guest_read_protection=Verify", "guest_read_protection=2", "guest_read_protection=",
                            "guest_read_protection=on", "guest_read_protection=selective",
                            "guest_read_protection=verify,guest_read_protection=owner"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.guest_read_protection == P::GuestReadProtection::Owner); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("guest_read_protection")];
    CHECK(entry.name == "guest_read_protection");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "blanket");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "owner");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "verify");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (core/read_trap_pages.h Protection has the same values).
    CHECK(static_cast<int>(P::GuestReadProtection::Blanket) == 0);
    CHECK(static_cast<int>(P::GuestReadProtection::Owner) == 1);
    CHECK(static_cast<int>(P::GuestReadProtection::Verify) == 2);
    CHECK(P::IndexOf("guest_read_protection") == P::kEntries.size() - 6);
}

TEST_CASE("policy cpu_write_buffer_notice: self by default, locked and verify selectable, said in the effective line; "
          "no alias",
          "[policy-pure]") {
    // docs/critical-path-study.md 10.143 (BW2), 10.232 (BW3): the buffer cache's half of a guest CPU write.
    CHECK(Resolve().cpu_write_buffer_notice == P::CpuWriteBufferNotice::Self);
    CHECK(P::Sel(Resolve().resolution, "cpu_write_buffer_notice").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "cpu_write_buffer_notice").mode == 2);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(cpu_write_buffer_notice_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_buffer_notice=verify"}});
        CHECK(s.cpu_write_buffer_notice == P::CpuWriteBufferNotice::Verify);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "cpu_write_buffer_notice").origin == M::Origin::Policy);
        // It moves no other policy: the keep index that lets quiet be put stays at its default (the log says so).
        CHECK(s.uniform_keep_index == Resolve().uniform_keep_index);
        CHECK(s.held_write_answer_mirror == Resolve().held_write_answer_mirror);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_buffer_notice=verify (origin: EDEN_POLICY; experimental: diagnostic: the buffer cache keeps a "
            "write state per page and every locked guest CPU write compares it with the cache's words (disagree must be "
            "0) and counts the writes that would go without the lock (critical-path-study.md 10.143 BW2); boundary: "
            "process)" +
            query_copy_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_buffer_notice=self"}});
        CHECK(s.cpu_write_buffer_notice == P::CpuWriteBufferNotice::Self);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "cpu_write_buffer_notice").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "cpu_write_buffer_notice").mode == 2);
        CHECK(s.uniform_keep_index == Resolve().uniform_keep_index);
        CHECK(s.held_write_answer_mirror == Resolve().held_write_answer_mirror);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_buffer_notice=self (origin: EDEN_POLICY; experimental: relaxed, declared "
            "(critical-path-study.md 10.232 BW3): a guest core's CPU write whose 4 KiB pages are all clean or quiet "
            "skips buffer_cache.mutex before the store and claims or falls back in two phases after it (Vulkan only; "
            "inactive otherwise, said in the log); boundary: process)" +
            query_copy_wait_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "cpu_write_buffer_notice=locked"}});
        CHECK(s.cpu_write_buffer_notice == P::CpuWriteBufferNotice::Locked);
        CHECK(P::Sel(s.resolution, "cpu_write_buffer_notice").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", cpu_write_buffer_notice=locked (origin: EDEN_POLICY; compat; boundary: process)" + query_copy_wait_default));
    }
    for (const char* raw : {"cpu_write_buffer_notice=Self", "cpu_write_buffer_notice=Verify", "cpu_write_buffer_notice=1",
                            "cpu_write_buffer_notice=2", "cpu_write_buffer_notice=", "cpu_write_buffer_notice=on",
                            "cpu_write_buffer_notice=verify,cpu_write_buffer_notice=locked",
                            "cpu_write_buffer_notice=self,cpu_write_buffer_notice=locked"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.cpu_write_buffer_notice == P::CpuWriteBufferNotice::Self); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("cpu_write_buffer_notice")];
    CHECK(entry.name == "cpu_write_buffer_notice");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "locked");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "verify");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "self");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 2);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::CpuWriteBufferNotice::Locked) == 0);
    CHECK(static_cast<int>(P::CpuWriteBufferNotice::Verify) == 1);
    CHECK(static_cast<int>(P::CpuWriteBufferNotice::Self) == 2);
    CHECK(P::IndexOf("cpu_write_buffer_notice") == P::kEntries.size() - 5);
}

TEST_CASE("policy query_copy_wait: auto by default, wait and last selectable, said in the effective line; no alias",
          "[policy-pure]") {
    // docs/env-switches.md: how the occlusion sample copies wait for their queries; auto is resolved by the query cache.
    CHECK(Resolve().query_copy_wait == P::QueryCopyWait::Auto);
    CHECK(P::Sel(Resolve().resolution, "query_copy_wait").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "query_copy_wait").mode == 0);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(query_copy_wait_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "query_copy_wait=wait"}});
        CHECK(s.query_copy_wait == P::QueryCopyWait::Wait);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "query_copy_wait").origin == M::Origin::Policy);
        CHECK(s.cpu_write_buffer_notice == Resolve().cpu_write_buffer_notice); // it moves no other policy
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", query_copy_wait=wait (origin: EDEN_POLICY; compat; boundary: process)" + inline_upload_defer_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "query_copy_wait=last"}});
        CHECK(s.query_copy_wait == P::QueryCopyWait::Last);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", query_copy_wait=last (origin: EDEN_POLICY; experimental: relaxed: an occlusion sample copy waits for the "
            "newest query of its packet only, assuming the queue completes queries in order; boundary: process)" +
            inline_upload_defer_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "query_copy_wait=auto"}});
        CHECK(s.query_copy_wait == P::QueryCopyWait::Auto);
        CHECK(P::Sel(s.resolution, "query_copy_wait").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", query_copy_wait=auto (origin: EDEN_POLICY; " + query_copy_wait_text + inline_upload_defer_default));
    }
    for (const char* raw : {"query_copy_wait=Last", "query_copy_wait=2", "query_copy_wait=", "query_copy_wait=on",
                            "query_copy_wait=none", "query_copy_wait=last,query_copy_wait=wait"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.query_copy_wait == P::QueryCopyWait::Auto); // an invalid value keeps the default
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("query_copy_wait")];
    CHECK(entry.name == "query_copy_wait");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "auto");
    CHECK(entry.modes[0].classification == "experimental");
    CHECK(entry.modes[1].name == "wait");
    CHECK(entry.modes[1].classification == "compat");
    CHECK(entry.modes[2].name == "last");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 0);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    // The projection takes the mode's index (video_core/query_cache/sample_segments.h ResolveCopyWait reads it).
    CHECK(static_cast<int>(P::QueryCopyWait::Auto) == 0);
    CHECK(static_cast<int>(P::QueryCopyWait::Wait) == 1);
    CHECK(static_cast<int>(P::QueryCopyWait::Last) == 2);
    CHECK(P::IndexOf("query_copy_wait") == P::kEntries.size() - 4);
}

TEST_CASE("policy inline_upload_defer: caches by default, immediate and all selectable, EDEN_INLINE_DEFER alias",
          "[policy-pure]") {
    CHECK(Resolve().inline_upload_defer == P::InlineUploadDefer::Caches);
    CHECK(P::Sel(Resolve().resolution, "inline_upload_defer").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "inline_upload_defer").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(inline_upload_defer_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "inline_upload_defer=immediate"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Immediate);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "inline_upload_defer").mode == 0);
        CHECK(s.query_copy_wait == Resolve().query_copy_wait); // it moves no other policy
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", inline_upload_defer=immediate (origin: EDEN_POLICY; compat; boundary: process)" + feedback_barrier_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "inline_upload_defer=caches"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Caches);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", inline_upload_defer=caches (origin: EDEN_POLICY; " + inline_upload_defer_caches_text +
            feedback_barrier_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "inline_upload_defer=all"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::All);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", inline_upload_defer=all (origin: EDEN_POLICY; " + inline_upload_defer_all_text + feedback_barrier_default));
    }
    {
        const auto s = Resolve({{"EDEN_INLINE_DEFER", "0"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Immediate);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Alias);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 4);
        CHECK(lines[0].text.ends_with(
            ", inline_upload_defer=immediate (origin: EDEN_INLINE_DEFER; compat; boundary: process)" +
            feedback_barrier_default));
        CHECK(lines[1] == M::Message{M::Level::Info, "[Policy] EDEN_INLINE_DEFER is an alias; prefer "
                                                     "EDEN_POLICY=inline_upload_defer=immediate"});
    }
    {
        const auto s = Resolve({{"EDEN_INLINE_DEFER", "1"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Caches);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Alias);
    }
    {
        const auto s = Resolve({{"EDEN_INLINE_DEFER", "2"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::All);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Alias);
        const auto lines = P::Describe(s, {}, settings);
        REQUIRE(lines.size() == 4);
        CHECK(lines[0].text.ends_with(
            ", inline_upload_defer=all (origin: EDEN_INLINE_DEFER; " + inline_upload_defer_all_text +
            feedback_barrier_default));
    }
    {
        const auto s = Resolve({{"EDEN_INLINE_DEFER", "2"}, {"EDEN_POLICY", "inline_upload_defer=immediate"}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Immediate);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems[0] ==
              M::Message{M::Level::Warning, "[Policy] EDEN_POLICY overrides EDEN_INLINE_DEFER=2"});
        CHECK(P::Sel(s.resolution, "inline_upload_defer").origin == M::Origin::Policy);
    }
    for (const char* raw : {"", "3", "-1", "01", " 1", "1 ", "caches", "on"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_INLINE_DEFER", raw}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Caches);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
        CHECK(s.resolution.problems.front().text.find("accepted: 0, 1 or 2") != std::string::npos);
        CHECK(s.resolution.problems.front().text.find("EDEN_INLINE_DEFER NOT applied") != std::string::npos);
    }
    for (const char* raw : {"inline_upload_defer=Caches", "inline_upload_defer=1", "inline_upload_defer=",
                            "inline_upload_defer=off",
                            "inline_upload_defer=all,inline_upload_defer=immediate"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.inline_upload_defer == P::InlineUploadDefer::Caches);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("inline_upload_defer")];
    CHECK(entry.name == "inline_upload_defer");
    REQUIRE(entry.modes.size() == 3);
    CHECK(entry.modes[0].name == "immediate");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "caches");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.modes[2].name == "all");
    CHECK(entry.modes[2].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias == "EDEN_INLINE_DEFER");
    CHECK(entry.parse_alias == P::InlineUploadDeferAlias);
    CHECK(entry.alias_accepted == "0, 1 or 2");
    CHECK(static_cast<int>(P::InlineUploadDefer::Immediate) == 0);
    CHECK(static_cast<int>(P::InlineUploadDefer::Caches) == 1);
    CHECK(static_cast<int>(P::InlineUploadDefer::All) == 2);
    CHECK(P::IndexOf("inline_upload_defer") == P::kEntries.size() - 3);
}

TEST_CASE("policy feedback_barrier: written by default, always selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().feedback_barrier == P::FeedbackBarrier::Written);
    CHECK(P::Sel(Resolve().resolution, "feedback_barrier").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "feedback_barrier").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(feedback_barrier_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "feedback_barrier=always"}});
        CHECK(s.feedback_barrier == P::FeedbackBarrier::Always);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "feedback_barrier").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "feedback_barrier").mode == 0);
        CHECK(s.inline_upload_defer == Resolve().inline_upload_defer); // it moves no other policy
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", feedback_barrier=always (origin: EDEN_POLICY; compat; boundary: process)" + color_feedback_default));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "feedback_barrier=written"}});
        CHECK(s.feedback_barrier == P::FeedbackBarrier::Written);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "feedback_barrier").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", feedback_barrier=written (origin: EDEN_POLICY; " + feedback_barrier_written_text + color_feedback_default));
    }
    for (const char* raw : {"feedback_barrier=Written", "feedback_barrier=1", "feedback_barrier=", "feedback_barrier=off",
                            "feedback_barrier=always,feedback_barrier=written"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.feedback_barrier == P::FeedbackBarrier::Written);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("feedback_barrier")];
    CHECK(entry.name == "feedback_barrier");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "always");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "written");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::FeedbackBarrier::Always) == 0);
    CHECK(static_cast<int>(P::FeedbackBarrier::Written) == 1);
    CHECK(P::IndexOf("feedback_barrier") == P::kEntries.size() - 2);
}

TEST_CASE("policy color_feedback: written by default, guest selectable, said in the effective line; no alias",
          "[policy-pure]") {
    CHECK(Resolve().color_feedback == P::ColorFeedback::Written);
    CHECK(P::Sel(Resolve().resolution, "color_feedback").origin == M::Origin::Default);
    CHECK(P::Sel(Resolve().resolution, "color_feedback").mode == 1);
    CHECK(P::Describe(Resolve(), {}, settings)[0].text.ends_with(color_feedback_default));
    {
        const auto s = Resolve({{"EDEN_POLICY", "color_feedback=guest"}});
        CHECK(s.color_feedback == P::ColorFeedback::Guest);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "color_feedback").origin == M::Origin::Policy);
        CHECK(P::Sel(s.resolution, "color_feedback").mode == 0);
        CHECK(s.feedback_barrier == Resolve().feedback_barrier); // it moves no other policy
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", color_feedback=guest (origin: EDEN_POLICY; compat; boundary: process)"));
    }
    {
        const auto s = Resolve({{"EDEN_POLICY", "color_feedback=written"}});
        CHECK(s.color_feedback == P::ColorFeedback::Written);
        CHECK(s.resolution.problems.empty());
        CHECK(P::Sel(s.resolution, "color_feedback").origin == M::Origin::Policy);
        CHECK(P::Describe(s, {}, settings)[0].text.ends_with(
            ", color_feedback=written (origin: EDEN_POLICY; " + color_feedback_written_text));
    }
    {
        // feedback_barrier moves no colour mode either.
        const auto s = Resolve({{"EDEN_POLICY", "feedback_barrier=always"}});
        CHECK(s.color_feedback == P::ColorFeedback::Written);
    }
    for (const char* raw : {"color_feedback=Written", "color_feedback=1", "color_feedback=", "color_feedback=off",
                            "color_feedback=guest,color_feedback=written"}) {
        INFO(raw);
        const auto s = Resolve({{"EDEN_POLICY", raw}});
        CHECK(s.color_feedback == P::ColorFeedback::Written);
        REQUIRE(s.resolution.problems.size() == 1);
        CHECK(s.resolution.problems.front().level == M::Level::Error);
    }
    const auto& entry = P::kEntries[P::IndexOf("color_feedback")];
    CHECK(entry.name == "color_feedback");
    REQUIRE(entry.modes.size() == 2);
    CHECK(entry.modes[0].name == "guest");
    CHECK(entry.modes[0].classification == "compat");
    CHECK(entry.modes[1].name == "written");
    CHECK(entry.modes[1].classification == "experimental");
    CHECK(entry.default_mode == 1);
    CHECK(entry.alias.empty());
    CHECK(entry.parse_alias == nullptr);
    CHECK(static_cast<int>(P::ColorFeedback::Guest) == 0);
    CHECK(static_cast<int>(P::ColorFeedback::Written) == 1);
    CHECK(P::IndexOf("color_feedback") == P::kEntries.size() - 1);
}
