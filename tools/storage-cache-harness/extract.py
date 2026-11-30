#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile the actual cache recipes with fake allocation/driver sinks, never a copied decision.
The complete BufferCache/rasterizers still require the emulator build. Fail closed on missing anchors.
"""
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[2]

def block(source, anchor):
    start = source.index(anchor)
    brace = source.index('{', start)
    level = 1
    end = brace + 1
    while level:
        level += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

def generate(root=ROOT):
    cache = (root/'src/video_core/buffer_cache/buffer_cache.h').read_text()
    base = (root/'src/video_core/buffer_cache/buffer_cache_base.h').read_text()
    stats = (root/'src/video_core/back_thread_stats.cpp').read_text()
    mm = (root/'src/video_core/memory_manager.cpp').read_text()
    vk = (root/'src/video_core/renderer_vulkan/vk_rasterizer.cpp').read_text()
    gl = (root/'src/video_core/renderer_opengl/gl_rasterizer.cpp').read_text()
    result = []
    pages = base[base.index('#ifdef YUZU_LEGACY\n    static constexpr u32 CACHING_PAGEBITS'):]
    pages = pages[:pages.index('\n', pages.index('static constexpr u64 CACHING_PAGESIZE'))]
    result.append(pages.replace('static constexpr', 'inline constexpr'))
    result.append('template<class P> class BufferCache;')
    result.append((ROOT/'tools/storage-cache-harness/fakes.h').read_text())
    for anchor in ['typename BufferCache<P>::OverlapResult BufferCache<P>::ResolveOverlaps',
                   'void BufferCache<P>::JoinOverlap', 'BufferId BufferCache<P>::CreateBuffer',
                   'void BufferCache<P>::PopAsyncBuffers', 'Binding BufferCache<P>::ComputeStorageBufferBinding',
                   'Binding BufferCache<P>::StorageBufferBinding', 'Binding BufferCache<P>::NativeStorageBinding(',
                   'Binding BufferCache<P>::NativeStorageBindingAt', 'Binding BufferCache<P>::ComputeNativeStorageBinding',
                   'void BufferCache<P>::ApplyNativeStorageEffects',
                   'VideoCommon::NativeStorageUse BufferCache<P>::SynchronizeAndMarkStorageBinding',
                   # Inventory 7.9.37 (P3): the resolution memo, its inputs and the epoch.
                   'BufferId BufferCache<P>::FindBuffer',
                   'void BufferCache<P>::ResolveStorageBinding', 'void BufferCache<P>::UpdateStorageBuffers',
                   'void BufferCache<P>::UpdateComputeStorageBuffers', 'void BufferCache<P>::Register',
                   # Inventory 7.9.50: the compute positions past 32, their masks and the wide dispatch statistics.
                   'void BufferCache<P>::UnbindComputeStorageBuffers', 'void BufferCache<P>::BindComputeStorageBuffer',
                   'void BufferCache<P>::NoteWideComputeStorageStats',
                   'void BufferCache<P>::Unregister',
                   # Inventory 7.9.37 (P4): the uniform memo.
                   'void BufferCache<P>::BindGraphicsUniformBuffer', 'void BufferCache<P>::DisableGraphicsUniformBuffer',
                   'void BufferCache<P>::UpdateUniformBuffers']:
        result.append('template<class P>\n' + block(cache, anchor))
    # Inventory 7.9.37 (P1): the three writers of the page table, over a fake page table that records what it sees.
    # docs/speed-round.md V8.3: the writers' side of the DeviceContiguousSize memo, as is.
    result.append(block(mm, 'class MemoryManager::ContiguousChange {')
                  .replace('MemoryManager::ContiguousChange', 'FakeMemoryManager::ContiguousChange', 1)
                  .replace('MemoryManager& manager', 'FakeMemoryManager& manager') + ';')
    for anchor in ['GPUVAddr MemoryManager::Map(', 'GPUVAddr MemoryManager::MapSparse(', 'void MemoryManager::Unmap(',
                   'void MemoryManager::UnmapNow(', 'GPUVAddr MemoryManager::MapSparseNow(',
                   'std::size_t MemoryManager::DeviceContiguousSize(']:
        result.append(block(mm, anchor).replace('MemoryManager::', 'FakeMemoryManager::', 1))
    result.append('template<class P>\ntemplate <bool insert>\n' + block(cache, 'void BufferCache<P>::ChangeRegister'))
    result.append('template<class P>\n' + block(base, 'void QueueDownload').replace('void QueueDownload', 'void BufferCache<P>::QueueDownload',1))
    # The whole report block, including counter exchange and real format arguments.
    pos = stats.index('const u64 native_bindings = Take(')
    result.append('inline void ReportStorage(double seconds, u64 draws = 0) { using namespace VideoCommon; using namespace VideoCommon::BackStats;\n'
                  'struct { u64 draws; } d{draws};\n'
                  'const auto per_s = [seconds](u64 n) { return double(n)/seconds; };\n'
                  'const auto avg = [](u64 n, u64 d) { return d ? double(n)/d : 0.; };\n'
                  # docs/back-thread-split-plan.md 3.38: the harness captures every line in its full form.
                  'const auto full_form = [](auto, auto) { return true; }; constexpr const char* NOT_MEASURED = ""; (void)NOT_MEASURED;\n'
                  + block(stats[stats.rfind('{', 0, pos):], '{') + '\n}')
    # The windows line (7.9.19, M6) is the block that holds it and its guard (docs/back-thread-split-plan.md 3.29).
    pos = stats.index('const u64 multi_range = Take(shared.native_ssbo_multi_range);')
    win = block(stats[stats.rfind('{', 0, pos):], '{')
    result.append('inline void ReportWindows(double seconds) { using namespace VideoCommon; using namespace VideoCommon::BackStats;\n'
                  'const auto per_s = [seconds](u64 n) { return double(n)/seconds; };\n'
                  'const auto full_form = [](auto, auto) { return true; }; constexpr const char* NOT_MEASURED = ""; (void)NOT_MEASURED;\n'
                  + win + '\n}')
    vk = vk[vk.index('void RasterizerVulkan::DispatchCompute()'):]
    result.append('inline void VkOutcome(VideoCommon::WorkOutcomes::Event event, Engine& engine) {\n'
                  'namespace BackStats = VideoCommon::BackStats; using WorkEvent = VideoCommon::WorkOutcomes::Event;\n'
                  'auto* kepler_compute = &engine; bool outcome_noted = false; const int command_work_begin = 0;\n'
                  + block(vk, 'const auto note_outcome =') + '; note_outcome(event); (void)outcome_noted;\n}')
    gl = gl[gl.index('void RasterizerOpenGL::DispatchCompute()'):]
    indirect = gl[gl.index('        glDispatchComputeIndirect('):gl.index('        return;', gl.index('        glDispatchComputeIndirect('))]
    direct = gl[gl.index('    glDispatchCompute(qmd.'):gl.index('    ++num_queued_commands;', gl.index('    glDispatchCompute(qmd.'))]
    result.append('inline void GlRecorded(bool indirect, Engine& engine) { auto* kepler_compute=&engine; int offset=0;\n'
                  'struct {u32 grid_dim_x=1,grid_dim_y=1,grid_dim_z=1;} qmd;\n'
                  'if (indirect) {\n' + indirect + '\n} else {\n' + direct + '\n}\n}')
    return '\n'.join(result)

if __name__ == '__main__':
    Path(sys.argv[1]).write_text(generate())
