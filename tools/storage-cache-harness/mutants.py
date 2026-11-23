#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only common executor; mutate copies of the real helpers/extracted method bodies."""
from pathlib import Path
import os
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/common'))
import header_mutants
from extract import generate
OUT=Path(os.environ.get('STORAGE_CACHE_MUTANTS_OUT','/tmp/storage-cache-mutants'))
OUT.mkdir(parents=True,exist_ok=True)
recipes=OUT/'input'/'recipes.h'
recipes.parent.mkdir(parents=True,exist_ok=True)
recipes.write_text(generate())
GROUPS=[
 (ROOT/'src/video_core/buffer_cache/storage_buffer_size.h','video_core/buffer_cache/storage_buffer_size.h', {
   'cache-padding-removed': ('const u64 padding = 2 * (cache_page - 1);','const u64 padding = 0 * cache_page;'),
   # Inventory 7.9.26: the mark of a native binding (the mark window is chosen inside PlanNativeStorageMark now).
   'native-windows-swapped': ('NativeStorageWindow(binding_size, prefix, caps.mark_window_bytes)', 'NativeStorageWindow(binding_size, prefix, caps.sync_window_bytes)'),
   'mark-extent-without-prefix': ('reach.bytes < room ? prefix + reach.bytes : binding_size', 'reach.bytes < room ? reach.bytes : binding_size'),
   'mark-extent-without-min': ('reach.bytes < room ? prefix + reach.bytes : binding_size', '(reach.bytes < room || true) ? prefix + reach.bytes : binding_size'),
   'mark-extent-unresolved-taken': ('if (reach.state == NativeWriteReach::State::Resolved) {', 'if (reach.state >= NativeWriteReach::State::Unresolved) {'),
   'mark-extent-never': ('if (reach.state == NativeWriteReach::State::Resolved) {', 'if (false) {'),
   # Inventory 7.9.59: the name and the health sign of an unmapped slot.
   'slot-unmapped-named-as-holder': ('        return "slot unmapped";', '        return "table holder null";'),
   'slot-unmapped-sign-of-holder': ('        return HealthSign::NativeNullSlotUnmapped;\n    case NativeStorageNull::Count:', '        return HealthSign::NativeNullTableHolderNull;\n    case NativeStorageNull::Count:'),
 }),
 # Inventory 7.9.42: the pure resolution of a table entry.
 (ROOT/'src/video_core/buffer_cache/table_entry.h','video_core/buffer_cache/table_entry.h', {
   'table-null-holder-resolved': ('if (holder == 0) {', 'if (false) {'),
   'table-entry-read-unmapped': ('if (!entry.entry_device_addr) {\n        entry.null_reason = NativeStorageNull::TableEntryUnmapped;\n        return entry;\n    }', ''),
   'table-entry-without-offset': ('entry.entry_addr = holder + indirect_offset;', 'entry.entry_addr = holder;'),
   'table-wrap-not-checked': ('if (entry.entry_addr < holder) {', 'if (false) {'),
   'table-null-entry-bound': ('if (entry.pointer == 0) {', 'if (false) {'),
   'table-reasons-swapped': ('entry.null_reason = NativeStorageNull::TableEntryNull;', 'entry.null_reason = NativeStorageNull::TableEntryUnmapped;'),
   # Inventory 7.9.59: a slot without a value treated as a zero word (the mutation the design asks for), or as a null holder.
   'slot-unmapped-read-as-zero': ('return SlotWord{.value = 0, .null_reason = NativeStorageNull::SlotUnmapped};', 'return SlotWord{.value = 0, .null_reason = std::nullopt};'),
   'slot-unmapped-as-holder-null': ('return SlotWord{.value = 0, .null_reason = NativeStorageNull::SlotUnmapped};', 'return SlotWord{.value = 0, .null_reason = NativeStorageNull::TableHolderNull};'),
 }),
 # Inventory 7.9.50: the compute storage mask and the note of a wide dispatch.
 (ROOT/'src/video_core/buffer_cache/compute_storage_mask.h','video_core/buffer_cache/compute_storage_mask.h', {
   'mask-set-low-word': ('words[index >> 6] |= u64{1} << (index & 63);', 'words[0] |= u64{1} << (index & 63);'),
   'mask-setif-ignores-value': ('u64{value ? 1U : 0U} << (index & 63);', 'u64{1U} << (index & 63);'),
   'mask-test-low-word': ('return ((words[index >> 6] >> (index & 63)) & 1) != 0;', 'return ((words[0] >> (index & 63)) & 1) != 0;'),
   'mask-reset-low-word': ('        words = {};', '        words[0] = 0;'),
   'mask-count-low-word': ('std::popcount(words[0]) + std::popcount(words[1])', 'std::popcount(words[0])'),
   'mask-none-low-word': ('return (words[0] | words[1]) == 0;', 'return words[0] == 0;'),
   'mask-walk-low-word': ('for (u32 word = 0; word < words.size(); ++word) {', 'for (u32 word = 0; word < 1; ++word) {'),
   'mask-walk-without-word-offset': ('func(word * 64 + bit);', 'func(bit);'),
   'wide-limit-exclusive': ('if (bindings <= narrow_limit) {', 'if (bindings < narrow_limit) {'),
   'wide-nulls-not-counted': ('            ++note.nulls;', '            (void)index;'),
   'wide-bindings-dropped': ('    note.bindings = bindings;', '    (void)bindings;'),
 }),
 (ROOT/'src/shader_recompiler/storage_write_extent.h','shader_recompiler/storage_write_extent.h', {
   'resolve-group-stride-without-grid': ('if (!grid || !add_product(extent.group_stride[i], u64{(*grid)[i]} - 1)) {', 'if (grid && !add_product(extent.group_stride[i], u64{(*grid)[i]} - 1)) {'),
 }),
 (ROOT/'src/video_core/buffer_cache/cache_buffer_size.h','video_core/buffer_cache/cache_buffer_size.h', {
   'cache-narrowing-restored': ('if (end < begin || size == 0 || size > (std::numeric_limits<u32>::max)()) {','if (false) {'),
 }),
 # Inventory 7.9.37 (P1): the change scope of the map generation.
 (ROOT/'src/video_core/map_generation.h','video_core/map_generation.h', {
   'generation-no-exit-bump': ('~ChangeScope() {\n            generation.Bump();', '~ChangeScope() {\n            (void)generation;'),
   'generation-no-entry-bump': ('noexcept : generation{generation_} {\n            generation.Bump();', 'noexcept : generation{generation_} {\n            (void)generation;'),
 }),
 (recipes,'recipes.h', {
   'map-without-scope': ('const auto change = mapping_generation.Change();\n    // V8.3: after the generation', '// V8.3: after the generation'),
   'map-sparse-without-scope': ('const auto change = mapping_generation.Change();\n    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, 0,', 'const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, 0,'),
   'unmap-without-scope': ('const auto change = mapping_generation.Change();\n    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    // Local scratch', 'const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    // Local scratch'),
   # docs/speed-round.md V8.3: the writers' side of the DeviceContiguousSize memo.
   'map-without-contiguous-change': ('    const ContiguousChange contiguous_change{*this, gpu_addr, size};\n    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, dev_addr', '    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, dev_addr'),
   'map-sparse-without-contiguous-change': ('    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, 0,', '    if (is_big_pages)\n        return BigPageTableOp(gpu_addr, 0,'),
   'unmap-without-contiguous-change': ('    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map\n    // Local scratch', '    // Local scratch'),
   'contiguous-change-wrong-range': ('manager.contiguous_runs.BeginChange(gpu_addr, size, manager.big_page_size);', 'manager.contiguous_runs.BeginChange(gpu_addr, size, 1);'),
   'contiguous-change-never-ends': ('const std::size_t dropped = manager.contiguous_runs.EndChange(gpu_addr, size, manager.big_page_size);', 'const std::size_t dropped = 0;'),
   'contiguous-changes-not-counted': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.contiguous_mapping_changes, 1);', '(void)0;'),
   'contiguous-drops-not-counted': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.contiguous_runs_dropped, dropped);\n        }\n    }\n    ~', '(void)dropped;\n        }\n    }\n    ~'),
   'contiguous-size-never-stores': ('const Store stored = contiguous_runs.Store(found.ticket, run);', 'const Store stored = Store::NotKeptEmpty; (void)found;'),
   'contiguous-size-late-ticket': ('const Store stored = contiguous_runs.Store(found.ticket, run);', 'const Store stored = contiguous_runs.Store(contiguous_runs.Find(gpu_addr, max_size).ticket, run);'),
   'contiguous-size-hit-ignored': ('    if (found.hit) {\n        return static_cast<std::size_t>(found.size);\n    }', '    if (found.hit && false) {\n        return static_cast<std::size_t>(found.size);\n    }'),
   'contiguous-size-not-kept-uncounted': ('BackStats::Add(BackStats::shared.contiguous_walks_not_kept, 1);', '(void)0;'),
   'contiguous-size-evicted-uncounted': ('BackStats::Add(BackStats::shared.contiguous_valid_evicted, 1);', '(void)0;'),
   'report-contiguous-dropped-omitted': ('const u64 contiguous_dropped = Take(shared.contiguous_runs_dropped);', 'const u64 contiguous_dropped = 0;'),
   'report-contiguous-changes-not-reset': ('const u64 contiguous_changes = Take(shared.contiguous_mapping_changes);', 'const u64 contiguous_changes = shared.contiguous_mapping_changes.load();'),
   'report-contiguous-evicted-omitted': ('const u64 contiguous_evicted = Take(shared.contiguous_valid_evicted);', 'const u64 contiguous_evicted = 0;'),
   'report-contiguous-not-kept-omitted': ('const u64 contiguous_not_kept = Take(shared.contiguous_walks_not_kept);', 'const u64 contiguous_not_kept = 0;'),
   'unmap-scope-before-the-early-return': ('    if (size == 0) {\n        return;\n    }\n    std::unique_lock<std::shared_mutex> command_lock;', '    const auto early_change = mapping_generation.Change();\n    if (size == 0) {\n        return;\n    }\n    std::unique_lock<std::shared_mutex> command_lock;'),
   'native-cache-page-omitted': ('EffectiveStorageRangeLimit(runtime.GetMaxStorageBufferRange(), CACHING_PAGESIZE)', 'EffectiveStorageRangeLimit(runtime.GetMaxStorageBufferRange())'),
   'union-narrowing-restored': ('size = VideoCommon::CheckedCacheBufferRange(overlap.begin, overlap.end).size;', 'size = static_cast<u32>(overlap.end - overlap.begin);'),
   'refused-union-left-picked': ('slot_buffers[id].Unpick();', '(void)id;'),
   'queue-filter-ignored': ('cpu_read_ranges.ForEachInRange(addr, size, [this](DAddr start, DAddr end) {', 'Common::RangeSet<DAddr> all; all.Add(addr,size); all.ForEachInRange(addr, size, [this](DAddr start, DAddr end) {'),
   'queue-filtered-counter-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, end - start);', '(void)start;'),
   'queue-full-counter-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, size);', '(void)size;'),
   'queue-off-gate-removed': ('if (VideoCommon::BackStats::Enabled()) {\n                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, end - start);', 'if (true) {\n                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, end - start);'),
   'copied-count-uses-published-span': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, end - start);', 'VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, copy.size);'),
   'copied-counter-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, end - start);', '(void)start;'),
   'copied-off-gate-removed': ('if (VideoCommon::BackStats::Enabled()) {\n                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, end - start);', 'if (true) {\n                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, end - start);'),
   'vk-rejected-dispatch-counted': ('event == WorkEvent::DispatchRecorded && kepler_compute->IsNativeMode()', 'kepler_compute->IsNativeMode()'),
   'vk-legacy-dispatch-counted': ('event == WorkEvent::DispatchRecorded && kepler_compute->IsNativeMode()', 'event == WorkEvent::DispatchRecorded && (kepler_compute->IsNativeMode(), true)'),
   'gl-direct-counter-dropped': ('glDispatchCompute(qmd.grid_dim_x, qmd.grid_dim_y, qmd.grid_dim_z);\n    if (VideoCommon::BackStats::Enabled() && kepler_compute->IsNativeMode()) {', 'glDispatchCompute(qmd.grid_dim_x, qmd.grid_dim_y, qmd.grid_dim_z);\n    if (false) {'),
   'gl-indirect-counter-dropped': ('glDispatchComputeIndirect(static_cast<GLintptr>(offset));\n        if (VideoCommon::BackStats::Enabled() && kepler_compute->IsNativeMode()) {', 'glDispatchComputeIndirect(static_cast<GLintptr>(offset));\n        if (false) {'),
   'report-queued-omitted': ('const u64 queued = Take(shared.buffer_download_queued_bytes);', 'const u64 queued = 0;'),
   'report-copied-omitted': ('const u64 copied = Take(shared.buffer_download_copied_bytes);', 'const u64 copied = 0;'),
   'report-native-dispatches-omitted': ('const u64 native_dispatches = Take(shared.native_dispatches);', 'const u64 native_dispatches = 0;'),
   'native-side-counter-dropped': ('BackStats::Add(effects.is_written ? BackStats::shared.native_ssbo_written_bindings : BackStats::shared.native_ssbo_read_bindings, 1);', '(void)effects;'),
   'native-side-counter-swapped': ('BackStats::Add(effects.is_written ? BackStats::shared.native_ssbo_written_bindings : BackStats::shared.native_ssbo_read_bindings, 1);', 'BackStats::Add(effects.is_written ? BackStats::shared.native_ssbo_read_bindings : BackStats::shared.native_ssbo_written_bindings, 1);'),
   # Inventory 7.9.19: the windows a native binding carries.
   'native-mark-window-is-the-reach': ('.mark_size = static_cast<u32>(mark_size),', '.mark_size = static_cast<u32>(range.binding_size),'),
   'native-sync-window-is-the-reach': ('.sync_size = static_cast<u32>(sync_size),', '.sync_size = static_cast<u32>(sync_size + (range.binding_size - sync_size)),'),
   'native-window-without-prefix': ('const u64 prefix = is_written ? gpu_prefix : device_prefix;', 'const u64 prefix = 0 * (gpu_prefix + device_prefix);'),
   'native-marked-bytes-count-reads': ('if (effects.is_written && VideoCommon::BackStats::Enabled()) {\n        namespace BackStats = VideoCommon::BackStats;\n        using State', 'if (VideoCommon::BackStats::Enabled()) {\n        namespace BackStats = VideoCommon::BackStats;\n        using State'),
   # Inventory 7.9.26 (7.9-B5): the real adapter, from the QMD to the mark of the Binding.
   'reach-ignores-indirect': ('if (!kepler_compute->GetIndirectComputeAddress() && !kepler_compute->GetIndirectListSlot()) {', 'if (true) {'),
   'reach-indirect-grid-of-one': ('std::optional<std::array<u32, 3>> grid;', 'std::optional<std::array<u32, 3>> grid{std::array<u32, 3>{1, 1, 1}};'),
   'reach-fixed-block': ('const std::array<u32, 3> block{launch_desc.block_dim_x, launch_desc.block_dim_y, launch_desc.block_dim_z};', 'const std::array<u32, 3> block{1, 1, 1}; (void)launch_desc;'),
   'reach-fixed-grid': ('grid = std::array<u32, 3>{launch_desc.grid_dim_x, launch_desc.grid_dim_y, launch_desc.grid_dim_z};', 'grid = std::array<u32, 3>{1, 1, 1};'),
   'reach-block-components-swapped': ('const std::array<u32, 3> block{launch_desc.block_dim_x, launch_desc.block_dim_y, launch_desc.block_dim_z};', 'const std::array<u32, 3> block{launch_desc.block_dim_x, launch_desc.block_dim_z, launch_desc.block_dim_y};'),
   'reach-grid-components-swapped': ('grid = std::array<u32, 3>{launch_desc.grid_dim_x, launch_desc.grid_dim_y, launch_desc.grid_dim_z};', 'grid = std::array<u32, 3>{launch_desc.grid_dim_y, launch_desc.grid_dim_x, launch_desc.grid_dim_z};'),
   'reach-grid-is-block': ('grid = std::array<u32, 3>{launch_desc.grid_dim_x, launch_desc.grid_dim_y, launch_desc.grid_dim_z};', 'grid = block;'),
   'reach-not-handed-on': ('return StorageBufferBinding(ssbo_addr, cbuf_index, is_written, native_pointer, write_reach, memo_stage,', 'return StorageBufferBinding(ssbo_addr, cbuf_index, is_written, native_pointer, {}, memo_stage,'),
   'reach-dropped-before-native': ('return NativeStorageBindingAt(memo_stage, memo_index, gpu_addr, cbuf_index, is_written, write_reach);', 'return NativeStorageBindingAt(memo_stage, memo_index, gpu_addr, cbuf_index, is_written, {});'),
   'reach-dropped-without-a-position': ('gpu_memory->GetMemoryLayoutSize(gpu_addr),\n                                    write_reach);', 'gpu_memory->GetMemoryLayoutSize(gpu_addr),\n                                    {});'),
   'reach-dropped-in-the-memoized-path': ('                                                        write_reach, effects);', '                                                        {}, effects);'),
   'reach-for-read-binding': ('if (native_pointer && is_written) {\n        write_reach.state = State::Unproven;', 'if (native_pointer) {\n        write_reach.state = State::Unproven;'),
   'reach-unresolved-as-resolved': ('write_reach.state = bytes ? State::Resolved : State::Unresolved;', 'write_reach.state = State::Resolved;'),
   'reach-unproven-as-unresolved': ('write_reach.state = State::Unproven;', 'write_reach.state = State::Unresolved;'),
   'extent-marks-counter-dropped': ('BackStats::Add(BackStats::shared.native_ssbo_extent_marks, 1);', '(void)0;'),
   'extent-bytes-counter-dropped': ('BackStats::Add(BackStats::shared.native_ssbo_extent_marked_bytes, effects.mark_size);', '(void)0;'),
   'extent-bytes-are-the-binding': ('BackStats::Add(BackStats::shared.native_ssbo_extent_marked_bytes, effects.mark_size);', 'BackStats::Add(BackStats::shared.native_ssbo_extent_marked_bytes, effects.binding_size);'),
   'extent-unproven-counter-dropped': ('BackStats::Add(BackStats::shared.native_ssbo_extent_unproven, 1);', '(void)0;'),
   'extent-unresolved-counter-dropped': ('BackStats::Add(BackStats::shared.native_ssbo_extent_unresolved, 1);', '(void)0;'),
   'extent-off-gate-removed': ('if (effects.is_written && VideoCommon::BackStats::Enabled()) {\n        namespace BackStats = VideoCommon::BackStats;\n        using State', 'if (effects.is_written) {\n        namespace BackStats = VideoCommon::BackStats;\n        using State'),
   'report-extent-marks-omitted': ('per_s(Take(shared.native_ssbo_extent_marks))', '0.0'),
   'report-extent-bytes-omitted': ('per_s(Take(shared.native_ssbo_extent_marked_bytes)) / (1024.0 * 1024.0)', '0.0'),
   'report-extent-unproven-omitted': ('per_s(Take(shared.native_ssbo_extent_unproven))', '0.0'),
   'report-extent-unresolved-not-reset': ('per_s(Take(shared.native_ssbo_extent_unresolved))', 'per_s(shared.native_ssbo_extent_unresolved.load())'),
   'report-written-bindings-omitted': ('const u64 written_bindings = Take(shared.native_ssbo_written_bindings);', 'const u64 written_bindings = 0;'),
   'report-read-bindings-omitted': ('const u64 read_bindings = Take(shared.native_ssbo_read_bindings);', 'const u64 read_bindings = 0;'),
   'report-counters-not-reset': ('const u64 copied = Take(shared.buffer_download_copied_bytes);', 'const u64 copied = shared.buffer_download_copied_bytes.load();'),
   # Inventory 7.9.25 (7.9-B4): the wiring of SynchronizeStorageBinding around PlanNativeStorageUse.
   'sync-rest-from-binding-start': ('SynchronizeBuffer(buffer, binding.device_addr + use.sync_now, use.sync_rest_size);', 'SynchronizeBuffer(buffer, binding.device_addr, use.sync_rest_size);'),
   'sync-rest-never-asked': ('if (use.sync_rest_size != 0) {', 'if (false) {'),
   'sync-rest-every-use': ('if (use.sync_rest_size != 0) {', 'if (true) {'),
   'sync-window-is-bound-size': ('SynchronizeBuffer(buffer, binding.device_addr, use.sync_now);', 'SynchronizeBuffer(buffer, binding.device_addr, binding.size);'),
   'sync-record-shared-by-all-buffers': ('        buffer.far_sync);', '        []() -> VideoCommon::FarSyncRecord& { static VideoCommon::FarSyncRecord shared_record; return shared_record; }());'),
   'sync-far-counter-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_far_syncs, 1);', '(void)0;'),
   # Inventory 7.9.22 (M6): the skipped synchronizations.
   'skipped-counter-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_syncs, 1);', '(void)0;'),
   'skipped-bytes-dropped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_bytes, binding.size - use.sync_now);', '(void)0;'),
   'skipped-bytes-are-window': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_bytes, binding.size - use.sync_now);', 'VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_bytes, use.sync_now);'),
   'skipped-off-gate-removed': ('} else if (use.sync_now != binding.size && VideoCommon::BackStats::Enabled()) {', '} else if (use.sync_now != binding.size) {'),
   'skipped-counters-swapped': ('VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_syncs, 1);', 'VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_far_syncs, 1);'),
   'skipped-counted-without-rest': ('} else if (use.sync_now != binding.size && VideoCommon::BackStats::Enabled()) {', '} else if (VideoCommon::BackStats::Enabled()) {'),
   'report-skipped-omitted': ('per_s(Take(shared.native_ssbo_skipped_syncs))', '0.0'),
   'report-skipped-bytes-omitted': ('per_s(Take(shared.native_ssbo_skipped_bytes)) / (1024.0 * 1024.0)', '0.0'),
   'report-skipped-not-reset': ('per_s(Take(shared.native_ssbo_skipped_syncs))', 'per_s(shared.native_ssbo_skipped_syncs.load())'),
   # Inventory 7.9.28: the use and the write mark inside the method.
   'mark-is-bound-size': ('MarkWrittenBuffer(binding.buffer_id, binding.device_addr, use.mark, needs_sync);', 'MarkWrittenBuffer(binding.buffer_id, binding.device_addr, use.used, needs_sync);'),
   'usage-is-mark': ('buffer.MarkUsage(buffer.Offset(binding.device_addr), use.used);', 'buffer.MarkUsage(buffer.Offset(binding.device_addr), use.mark);'),
   'mark-without-is-written': ('    if (is_written) {\n        // A native binding marks', '    if (true) {\n        // A native binding marks'),
   'needs-sync-fixed': ('use.mark, needs_sync);', 'use.mark, false);'),
   'sync-returns-no-plan': ('    return use;\n}', '    return {};\n}'),
   # Inventory 7.9.37 (P2): the native storage memo.
   'memo-generation-ignored': ('.generation = gpu_memory->CommandMapGeneration(),\n        .pointer', '.generation = 0,\n        .pointer'),
   'memo-generation-read-after-computing': ('memo.Store(key, NativeStorageMemoValue{binding, effects});', '{ auto late = key; late.generation = gpu_memory->CommandMapGeneration(); memo.Store(late, NativeStorageMemoValue{binding, effects}); }'),
   'memo-channel-ignored': ('NativeStorageMemoKey key{\n        .channel = channel_state,', 'NativeStorageMemoKey key{\n        .channel = nullptr,'),
   'memo-address-space-ignored': ('.address_space = gpu_memory->GetID(),\n        .generation = gpu_memory->CommandMapGeneration(),\n        .pointer', '.address_space = 0,\n        .generation = gpu_memory->CommandMapGeneration(),\n        .pointer'),
   'memo-pointer-ignored': ('.pointer = gpu_addr,', '.pointer = 0,'),
   'memo-is-written-ignored': ('.pointer = gpu_addr,\n        .is_written = is_written,', '.pointer = gpu_addr,\n        .is_written = false,'),
   'memo-reach-state-ignored': ('.reach_state = write_reach.state,\n        .reach_bytes', '.reach_state = {},\n        .reach_bytes'),
   'memo-reach-bytes-ignored': ('.reach_bytes = write_reach.bytes,', '.reach_bytes = 0,'),
   'memo-effects-not-reapplied': ('ApplyNativeStorageEffects(hit->effects, cbuf_index);\n        return hit->binding;', 'return hit->binding;'),
   'memo-keeps-null': ('if (effects.is_null || !binding_memos_enabled) {', 'if (!binding_memos_enabled) {'),
   'memo-clip-not-recorded': ('effects.clipped = range.clipped;', 'effects.clipped = false;'),
   'memo-hit-counter-dropped': ('BackStats::Add(BackStats::shared.native_storage_memo_hits, 1);\n        }\n        ApplyNative', '(void)0;\n        }\n        ApplyNative'),
   'memo-calls-counter-dropped': ('BackStats::Add(BackStats::shared.native_storage_memo_calls, 1);', '(void)0;'),
   'memo-miss-counter-is-hit': ('BackStats::Add(hit ? BackStats::shared.native_storage_memo_hits : BackStats::shared.native_storage_memo_misses,', 'BackStats::Add(BackStats::shared.native_storage_memo_hits,'),
   'report-memo-not-per-draw': ('return d.draws != 0 ? static_cast<double>(value) / static_cast<double>(d.draws) : 0.0;', 'return static_cast<double>(value) / 4.0;'),
   'report-memo-hits-not-reset': ('const u64 memo_hits = Take(shared.native_storage_memo_hits);', 'const u64 memo_hits = shared.native_storage_memo_hits.load();'),
   'memo-verify-skipped': ('if (hit && !BackStats::VerifyBindingMemos()) {\n        if (BackStats::Enabled()) {', 'if (hit) {\n        if (BackStats::Enabled()) {'),
   'memo-mismatch-not-counted': ('&&\n        VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::NativeStorage)) {', '&&\n        false) {'),
   # Inventory 7.9.37 (P3): the storage resolution memo.
   # docs/draw-path-plan.md 11: the held-write mirror in the real ChangeRegister.
   'mirror-register-not-kept': ('            held_write_mirror->Registered(device_addr_begin, size);', '            (void)device_addr_begin;'),
   'mirror-unregister-not-kept': ('            held_write_mirror->Unregistered(device_addr_begin, size);', '            (void)device_addr_begin;'),
   'mirror-unregister-registers': ('            held_write_mirror->Unregistered(device_addr_begin, size);', '            held_write_mirror->Registered(device_addr_begin, size);'),
   'mirror-register-whole-neighbour': ('            held_write_mirror->Registered(device_addr_begin, size);', '            held_write_mirror->Registered(device_addr_begin, size + CACHING_PAGESIZE);'),
   'mirror-unregister-too-short': ('            held_write_mirror->Unregistered(device_addr_begin, size);', '            held_write_mirror->Unregistered(device_addr_begin, size - CACHING_PAGESIZE);'),
   'epoch-not-bumped': ('    ++binding_epoch;\n', '    (void)0;\n'),
   'resolve-epoch-before-the-lookup-stored': ('        key.epoch = binding_epoch;\n', '        (void)0;\n'),
   'resolve-generation-ignored': ('.generation = gpu_memory->CommandMapGeneration(),\n        .epoch', '.generation = 0,\n        .epoch'),
   'resolve-address-space-ignored': ('.address_space = gpu_memory->GetID(),\n        .generation = gpu_memory->CommandMapGeneration(),\n        .epoch', '.address_space = 0,\n        .generation = gpu_memory->CommandMapGeneration(),\n        .epoch'),
   'resolve-is-written-ignored': ('.size = binding.size,\n        .is_written = is_written,', '.size = binding.size,\n        .is_written = false,'),
   'resolve-size-ignored': ('.size = binding.size,\n        .is_written', '.size = 0,\n        .is_written'),
   'resolve-device-addr-ignored': ('.device_addr = binding.device_addr,\n        .gpu_addr = binding.gpu_addr,', '.device_addr = 0,\n        .gpu_addr = binding.gpu_addr,'),
   'resolve-gpu-addr-ignored': ('.gpu_addr = binding.gpu_addr,\n        .size = binding.size,', '.gpu_addr = 0,\n        .size = binding.size,'),
   'resolve-keeps-segments': ('if (use_memo && binding.segment_count == 0) {', 'if (use_memo) {'),
   'resolve-hit-keeps-segments': ('        binding.buffer_id = kept;\n        binding.segment_first = 0;\n        binding.segment_count = binding.segment_offset = binding.segment_size = 0;\n        binding.segment_written = false;\n', '        binding.buffer_id = kept;\n'),
   'resolve-on-with-accurate-fences': ('auto& memo = storage_resolve_memo[memo_stage][index];\n    const bool use_memo = binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate();', 'auto& memo = storage_resolve_memo[memo_stage][index];\n    const bool use_memo = binding_memos_enabled;'),
   'resolve-graphics-update-without-memo': ('ResolveStorageBinding(stage, index, binding, is_written, graphics_segments);', 'binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false); ResolveMultiRangeStorage(binding, is_written, graphics_segments);'),
   'resolve-compute-update-without-memo': ('ResolveStorageBinding(NUM_STAGES, index, binding, is_written, compute_segments);', 'binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false); ResolveMultiRangeStorage(binding, is_written, compute_segments);'),
   'resolve-hit-counter-dropped': ('BackStats::Add(hit ? BackStats::shared.storage_resolve_memo_hits : BackStats::shared.storage_resolve_memo_misses,', 'BackStats::Add(BackStats::shared.storage_resolve_memo_misses,'),
   'report-resolve-hits-omitted': ('const u64 resolve_hits = Take(shared.storage_resolve_memo_hits);', 'const u64 resolve_hits = 0;'),
   'resolve-verify-skipped': ('if (hit && !BackStats::VerifyBindingMemos()) {\n        // What ResolveMultiRangeStorage', 'if (hit) {\n        // What ResolveMultiRangeStorage'),
   'resolve-mismatch-not-counted': ('&&\n        VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::StorageResolution)) {', '&&\n        false) {'),
   # Inventory 7.9.37 (P4): the uniform memo.
   'uniform-generation-ignored': ('.generation = generation,', '.generation = 0 * generation,'),
   'uniform-epoch-ignored': ('.epoch = binding_epoch,\n        .gpu_addr = gpu_addr,', '.epoch = 0,\n        .gpu_addr = gpu_addr,'),
   'uniform-address-space-ignored': ('.address_space = gpu_memory->GetID(),\n        .generation = generation,', '.address_space = 0,\n        .generation = generation,'),
   'uniform-current-not-checked': ('const bool hit = found != nullptr && current.device_addr == *found && current.size == size;', 'const bool hit = found != nullptr;'),
   'uniform-hit-not-dirty': ('channel_state->dirty_uniform_buffers[stage] |= 1U << index;\n            }\n            return;\n        }\n    }', '(void)0;\n            }\n            return;\n        }\n    }'),
   'uniform-on-with-accurate-fences': ('Binding& current = channel_state->uniform_buffers[stage][index];\n    const bool use_memo = binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate();', 'Binding& current = channel_state->uniform_buffers[stage][index];\n    const bool use_memo = binding_memos_enabled;'),
   'uniform-unmapped-not-counted': ('const u64 total = ++VideoCommon::uniform_binding_unmapped;', 'const u64 total = VideoCommon::uniform_binding_unmapped.load();'),
   'uniform-hit-counter-dropped': ('BackStats::Add(hit ? BackStats::shared.uniform_memo_hits : BackStats::shared.uniform_memo_misses, 1);', 'BackStats::Add(BackStats::shared.uniform_memo_misses, 1);'),
   'report-uniform-hits-omitted': ('const u64 uniform_hits = Take(shared.uniform_memo_hits);', 'const u64 uniform_hits = 0;'),
   'uniform-verify-skipped': ('if (BackStats::VerifyBindingMemos()) {\n            const std::optional<DAddr> fresh', 'if (false) {\n            const std::optional<DAddr> fresh'),
   'uniform-mismatch-not-counted': ('if (!keep && VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::Uniform)) {', 'if (!keep && false) {'),
   'report-walks-omitted': ('const u64 contiguous_walks = Take(shared.device_contiguous_walks);', 'const u64 contiguous_walks = 0;'),
   # Inventory 7.9.42: the binding of a table entry.
   'table-offset-ignored': ('if (indirect_offset != VideoCommon::NO_TABLE_ENTRY) {', 'if (false) {'),
   'table-compute-offset-dropped': ('memo_index, indirect_offset);\n}', 'memo_index);\n}'),
   'table-entry-bound-through-the-slot': ('return NativeStorageBindingAt(memo_stage, memo_index, entry.pointer, cbuf_index, is_written, write_reach);', 'return NativeStorageBindingAt(memo_stage, memo_index, gpu_addr, cbuf_index, is_written, write_reach);'),
   'table-reach-dropped': ('return NativeStorageBindingAt(memo_stage, memo_index, entry.pointer, cbuf_index, is_written, write_reach);', 'return NativeStorageBindingAt(memo_stage, memo_index, entry.pointer, cbuf_index, is_written, {});'),
   'table-null-not-counted': ('            ApplyNativeStorageEffects(effects, cbuf_index);\n            return NULL_BINDING;', '            (void)effects;\n            return NULL_BINDING;'),
   'table-entries-not-counted': ('BackStats::Add(BackStats::shared.native_table_entry_bindings, 1);', '(void)0;'),
   'table-gpu-written-not-counted': ('BackStats::Add(BackStats::shared.native_table_entry_gpu_written, 1);', '(void)0;'),
   'table-gpu-written-always': ('if (entry.entry_device_addr && gpu_modified_ranges.Intersects(*entry.entry_device_addr, sizeof(u64))) {', 'if (entry.entry_device_addr) {'),
   'table-off-gate-removed': ('        if (VideoCommon::BackStats::Enabled()) {\n            namespace BackStats = VideoCommon::BackStats;\n            BackStats::Add(BackStats::shared.native_table_entry_bindings, 1);', '        if (true) {\n            namespace BackStats = VideoCommon::BackStats;\n            BackStats::Add(BackStats::shared.native_table_entry_bindings, 1);'),
   'report-table-holder-null-omitted': ('native_storage_null[static_cast<size_t>(NativeStorageNull::TableHolderNull)].load(std::memory_order_relaxed),', 'u64{0},'),
   'report-table-entries-not-reset': ('const u64 table_entries = Take(shared.native_table_entry_bindings);', 'const u64 table_entries = shared.native_table_entry_bindings.load();'),
   # Inventory 7.9.59: the unmapped slot word in the real StorageBufferBinding and in the report line.
   'slot-read-with-assert': ('VideoCommon::ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr))', 'VideoCommon::ResolveSlotWord(std::optional<u64>{gpu_memory->Read<u64>(ssbo_addr)})'),
   'slot-null-not-counted': ('        .null_reason = *slot.null_reason,\n        };\n        ApplyNativeStorageEffects(effects, cbuf_index);', '        .null_reason = *slot.null_reason,\n        };\n        (void)effects;'),
   'size-word-read-with-assert': ('VideoCommon::ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr + 8))', 'VideoCommon::ResolveSlotWord(std::optional<u64>{gpu_memory->Read<u64>(ssbo_addr + 8)})'),
   'size-word-not-counted': ('    if (size_word.null_reason) {', '    if (false) {'),
   'report-slot-unmapped-omitted': ('native_storage_null[static_cast<size_t>(NativeStorageNull::SlotUnmapped)].load(std::memory_order_relaxed),', 'u64{0},'),
   'report-table-gpu-written-omitted': ('const u64 table_gpu_written = Take(shared.native_table_entry_gpu_written);', 'const u64 table_gpu_written = 0;'),
   # Inventory 7.9.50: the compute positions past 32, their masks and the wide dispatch statistics.
   'compute-written-ignores-flag': ('channel_state->written_compute_storage_buffers.SetIf(static_cast<u32>(ssbo_index), is_written);', 'channel_state->written_compute_storage_buffers.Set(static_cast<u32>(ssbo_index));'),
   'compute-unbind-keeps-written': ('    channel_state->written_compute_storage_buffers.Reset();\n    channel_state->image_compute_texture_buffers = 0;', '    channel_state->image_compute_texture_buffers = 0;'),
   'compute-unbind-total-kept': ('            channel_state->total_compute_storage_buffers -=\n                channel_state->enabled_compute_storage_buffers.Count();', '            (void)0;'),
   'compute-bound-check-removed': ('    if (ssbo_index >= channel_state->compute_storage_buffers.size()) [[unlikely]] {\n        LOG_ERROR(HW_GPU, "Storage buffer index {} exceeds maximum storage buffer count",\n                  ssbo_index);\n        return;\n    }', '    if (ssbo_index >= channel_state->compute_storage_buffers.size()) [[unlikely]] {\n        ssbo_index = 0;\n    }'),
   'compute-total-on-every-bind': ('        if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {\n            ++channel_state->total_compute_storage_buffers;', '        if (runtime.ShouldLimitDynamicStorageBuffers()) {\n            ++channel_state->total_compute_storage_buffers;'),
   'wide-off-gate-removed': ('    if (!BackStats::Enabled()) {\n        return;\n    }\n    // A null binding', '    // A null binding'),
   'wide-dispatch-not-counted': ('BackStats::Add(BackStats::shared.wide_compute_dispatches, 1);', '(void)0;'),
   'wide-null-by-buffer': ('return channel_state->compute_storage_buffers[index].device_addr == 0;', 'return !channel_state->compute_storage_buffers[index].buffer_id;'),
   'wide-graphics-limit-is-compute': ('channel_state->enabled_compute_storage_buffers, NUM_STORAGE_BUFFERS,', 'channel_state->enabled_compute_storage_buffers, NUM_COMPUTE_STORAGE_BUFFERS,'),
   'report-wide-nulls-omitted': ('const u64 wide_nulls = Take(shared.wide_compute_storage_nulls);', 'const u64 wide_nulls = 0;'),
   'report-wide-dispatches-not-reset': ('const u64 wide_dispatches = Take(shared.wide_compute_dispatches);', 'const u64 wide_dispatches = shared.wide_compute_dispatches.load();'),
 }),
]
if __name__=='__main__':
    names={name for _,_,group in GROUPS for name in group}
    if set(sys.argv[1:])-names: raise SystemExit('unknown mutant')
    # Each group runs only the applicable mode: every counter mutation also has an off-gate mutant.
    off_names={'wide-off-gate-removed','queue-off-gate-removed','copied-off-gate-removed','skipped-off-gate-removed','extent-off-gate-removed','table-off-gate-removed'}
    # Inventory 7.9.37 (7.9-D24): the verification of the memo hits acts only with the part verify (EDEN_BACK_THREAD_STATS=1,verify;
    # docs/back-thread-split-plan.md 3.29).
    verify_names={'memo-verify-skipped','memo-mismatch-not-counted','resolve-verify-skipped','resolve-mismatch-not-counted','uniform-verify-skipped','uniform-mismatch-not-counted'}
    def mode_of(name): return 'off' if name in off_names else 'verify' if name in verify_names else 'on'
    for mode in ('off','on','verify'):
        if mode=='on': os.environ['EDEN_BACK_THREAD_STATS']='1'
        elif mode=='verify': os.environ['EDEN_BACK_THREAD_STATS']='1,verify'
        else: os.environ.pop('EDEN_BACK_THREAD_STATS',None)
        for index,(header,rel,group) in enumerate(GROUPS):
            selected={name:mutation for name,mutation in group.items() if mode_of(name)==mode}
            if sys.argv[1:]: selected={name:m for name,m in selected.items() if name in sys.argv[1:]}
            if not selected: continue
            code=header_mutants.main(ROOT,header,rel,ROOT/'tools/storage-cache-harness/cases.cpp','[storage-cache]',selected,
                OUT/mode/str(index),'storage cache '+mode,[],
                warnings=['-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-tautological-compare','-DFMT_HEADER_ONLY'],
                extra_includes=[recipes.parent,Path(os.environ.get('FMT_INCLUDE','/tmp/native-ir/fmtinc'))],compile_args=['-O1'])
            if code: raise SystemExit(code)
