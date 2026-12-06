// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <bit>
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <boost/container/small_vector.hpp>

#include "common/assert.h"
#include "common/cityhash.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/shader_info.h"
#include "shader_recompiler/object_pool.h"
#include "video_core/control/channel_state.h"
#include "video_core/dirty_flags.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/memory_manager.h"
#include "video_core/back_thread_stats.h"
#include "video_core/health.h"
#include "video_core/mesh_stats.h"
#include "video_core/quiet_pages.h"
#include "video_core/shader_cache.h"
#include "video_core/shader_environment.h"
#include "video_core/texture_cache/util.h"

namespace VideoCommon {

namespace {
// S15-D40, with H2a (docs/native-shader-gaps.md S16.16) and inventory 7.9.46: the line tools/perf-report reads (its HEALTH
// signs), kept word for word inside NoteProgramDegradations, with its own budget and program counts.
void NoteUntrackedGlobalAccesses(const Shader::Info& info, u64 unique_hash) {
    if (info.untracked_global_accesses == 0 && info.untracked_global_no_low_address == 0 &&
        info.storage_candidates_dropped == 0 && info.undeclared_dynamic_pointer_leaves == 0) {
        return;
    }
    static Common::LogBudget budget;
    static std::atomic<u64> programs{};
    const u64 programs_so_far{++programs};
    if (const auto note = budget.Next(); note.log) {
        LOG_WARNING(Shader,
                    "Storage buffer failed to track for {} global accesses of program {:016x}, and {} more had no "
                    "low address to track, using global memory fallbacks; {} pointer array slots or table entries "
                    "left out at the storage buffer limit, {} dynamic pointer leaves without a descriptor "
                    "(inventory 7.9.46) (programs in this game: {}; in the process: {})",
                    info.untracked_global_accesses, unique_hash, info.untracked_global_no_low_address,
                    info.storage_candidates_dropped, info.undeclared_dynamic_pointer_leaves, note.total,
                    programs_so_far);
    }
}
} // Anonymous namespace

void NoteProgramDegradations(const Shader::Info& info, u64 unique_hash, bool native) {
    NoteUntrackedGlobalAccesses(info, unique_hash);
    // R5 (docs/architecture-plan.md 12.6.6): the session totals of the [Health] block, a program once per session.
    NoteProgramHealth(info, unique_hash, native);
    const std::optional<Shader::DegradationSeverity> worst{Shader::WorstDegradation(info, native)};
    if (!worst) {
        return;
    }
    // One budget and one count per worst severity, so the programs that may draw a wrong image are never hidden behind
    // the many with only a precision or informational entry.
    constexpr size_t severities{3};
    static std::array<Common::LogBudget, severities> budgets;
    static std::array<std::atomic<u64>, severities> programs{};
    const size_t level{static_cast<size_t>(*worst)};
    const u64 programs_so_far{++programs[level]};
    const auto note{budgets[level].Next()};
    if (!note.log) {
        return;
    }
    const std::string entries{Shader::DegradationList(info, native)};
    const std::string_view severity{Shader::SeverityName(*worst)};
    if (*worst == Shader::DegradationSeverity::Image) {
        LOG_WARNING(Shader,
                    "Shader program {:016x} degrades in translation, worst {}:{} (programs whose worst is {} in this "
                    "game: {}; in the process: {})",
                    unique_hash, severity, entries, severity, note.total, programs_so_far);
    } else {
        LOG_INFO(Shader,
                 "Shader program {:016x} degrades in translation, worst {}:{} (programs whose worst is {} in this "
                 "game: {}; in the process: {})",
                 unique_hash, severity, entries, severity, note.total, programs_so_far);
    }
}

void ShaderCache::InvalidateRegion(VAddr addr, size_t size) {
    std::scoped_lock lock{invalidation_mutex};
    DropRejections(addr, size);
    InvalidatePagesInRegion(addr, size);
    RemovePendingShaders();
}

void ShaderCache::InvalidateRegions(std::span<const std::pair<DAddr, std::size_t>> sequences) {
    // From PokeDinner: FlushCaching applies the engine's constant buffer writes to every cache
    // before each draw; one lock and one removal pass for all of them instead of one per range.
    if (sequences.empty()) {
        return;
    }
    std::scoped_lock lock{invalidation_mutex};
    for (const auto& [addr, size] : sequences) {
        DropRejections(addr, size);
        InvalidatePagesInRegion(addr, size);
    }
    RemovePendingShaders();
}

bool ShaderCache::AnyEntryOnPages(std::span<const std::pair<DAddr, std::size_t>> sequences) {
    std::scoped_lock lock{invalidation_mutex};
    // Entries marked for removal still wait for RemovePendingShaders, which every InvalidateRegion(s) runs: not quiet.
    if (!marked_for_removal.empty()) {
        return true;
    }
    for (const auto& [addr, size] : sequences) {
        const u64 page_end = (addr + size + YUZU_PAGESIZE - 1) >> YUZU_PAGEBITS;
        for (u64 page = addr >> YUZU_PAGEBITS; page < page_end; ++page) {
            // RemoveEntryFromInvalidationCache leaves the emptied vector of a page behind: no entry, no work.
            if (const auto it = invalidation_cache.find(page); it != invalidation_cache.end() && !it->second.empty()) {
                return true;
            }
        }
    }
    return false;
}

void ShaderCache::OnCacheInvalidation(VAddr addr, size_t size) {
    std::scoped_lock lock{invalidation_mutex};
    DropRejections(addr, size);
    InvalidatePagesInRegion(addr, size);
}

void ShaderCache::SyncGuestHost() {
    std::scoped_lock lock{invalidation_mutex};
    RemovePendingShaders();
}

ShaderCache::ShaderCache(Tegra::MaxwellDeviceMemoryManager& device_memory_)
    : device_memory{device_memory_} {}

bool ShaderCache::ReadMeshState(MeshState& state) const {
    using Regs = Tegra::Engines::Maxwell3D::Regs;
    const auto& regs{maxwell3d->regs};
    state = {};
    state.control = regs.reg_array[Regs::MeshControl];
    state.shader_a = regs.reg_array[Regs::MeshShaderA];
    state.shader_b = regs.reg_array[Regs::MeshShaderB];
    state.init = regs.reg_array[Regs::MeshInitShader];
    if (!regs.IsShaderConfigEnabled(Regs::ShaderType::Geometry)) {
        return true;
    }
    // The geometry slot holds the address of a header without code (Frizti/Fritchii fritchii-v5.8.4 4f5c531,
    // MeshStateHash; an assumption of the reference): the per-primitive output map of the mesh program.
    const auto& geometry{regs.pipelines[static_cast<size_t>(Regs::ShaderType::Geometry)]};
    const GPUVAddr address{(static_cast<u64>(geometry.reserved[0] & 0xff) << 32) | geometry.reserved[1]};
    if (!gpu_memory->IsFullyMappedRange(address, sizeof(state.header))) {
        // S15-D27: read twice per draw while it lasts; the first 8 and then every power of two, with the count.
        static std::atomic<u64> unmapped{};
        const u64 count{++unmapped};
        if (count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(HW_GPU, "Unmapped mesh primitive header at {:#x} (reads so far: {})", address, count);
        }
        return false;
    }
    gpu_memory->ReadBlockUnsafe(address, state.header.data(), sizeof(state.header));
    state.has_header = true;
    return true;
}

bool ShaderCache::GraphicsStagesUnchanged() const {
    if (maxwell3d->dirty.flags[Dirty::Shaders]) {
        return false;
    }
    if (maxwell3d->regs.IsMeshEnabled() && maxwell3d->GetNativeMacroEngine().native_turing) {
        MeshState now;
        return ReadMeshState(now) && !NeedsRefresh(mesh_state, now.has_header, now.header);
    }
    return true;
}

bool ShaderCache::RefreshStages(std::array<u64, 6>& unique_hashes) try {
    auto& dirty{maxwell3d->dirty.flags};
    // S15-D16: the CPU can rewrite the primitive header without a register write. The bit test comes first, so a draw
    // without the mesh bit pays only it.
    if (maxwell3d->regs.IsMeshEnabled() && maxwell3d->GetNativeMacroEngine().native_turing &&
        !dirty[VideoCommon::Dirty::Shaders]) {
        MeshState now;
        if (!ReadMeshState(now) || NeedsRefresh(mesh_state, now.has_header, now.header)) {
            dirty[VideoCommon::Dirty::Shaders] = true;
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Mesh, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium [Mesh] line (3.38)
                MeshStats::Add(MeshStats::Get().header_refreshes);
            }
        }
    }
    if (!dirty[VideoCommon::Dirty::Shaders]) {
        return last_shaders_valid;
    }
    dirty[VideoCommon::Dirty::Shaders] = false;

    const GPUVAddr base_addr{maxwell3d->regs.program_region.Address()};
    const bool native = maxwell3d->GetNativeMacroEngine().native_turing;
    using ShaderType = Tegra::Engines::Maxwell3D::Regs::ShaderType;
    const bool mesh{native && maxwell3d->regs.IsMeshEnabled()};
    mesh_state = {};
    if (mesh && !ReadMeshState(mesh_state)) {
        mesh_state = {};
        last_shaders_valid = false;
        return false;
    }
    for (size_t index = 0; index < Tegra::Engines::Maxwell3D::Regs::MaxShaderProgram; ++index) {
        if (!maxwell3d->regs.IsShaderConfigEnabled(index)) {
            unique_hashes[index] = 0;
            continue;
        }
        const auto& shader_config{maxwell3d->regs.pipelines[index]};
        const auto program{static_cast<Tegra::Engines::Maxwell3D::Regs::ShaderType>(index)};
        if (program == Tegra::Engines::Maxwell3D::Regs::ShaderType::Pixel &&
            !maxwell3d->regs.rasterize_enable) {
            unique_hashes[index] = 0;
            continue;
        }
        if (mesh && program == ShaderType::Geometry) {
            // A header without code (ReadMeshState): the mesh program's environment reads its output map.
            unique_hashes[index] = 0;
            continue;
        }
        const GPUVAddr shader_addr{native
            ? (static_cast<u64>(shader_config.reserved[0] & 0xff) << 32) | shader_config.reserved[1]
            : base_addr + shader_config.offset};
        const std::optional<VAddr> cpu_shader_addr{gpu_memory->GpuToCpuAddress(shader_addr)};
        if (!cpu_shader_addr) {
            LOG_ERROR(HW_GPU, "Invalid GPU address for shader {:#016x}", shader_addr);
            last_shaders_valid = false;
            return false;
        }
        const ShaderInfo* shader_info{TryGet(*cpu_shader_addr)};
        if (!shader_info) {
            if (native) {
                ThrowIfRejected(*cpu_shader_addr, shader_addr);
            }
            const u32 start_address{native ? 0 : shader_config.offset};
            try {
                // V4.3 (docs/speed-round.md, statistics): a program met for the first time; a native one is lowered
                // in its environment's constructor. A rejected program is not counted (its own line says it).
                ShaderBuildStats::Scope measure{BackStats::Enabled(), ShaderBuildStats::Event::NewProgram};
                GraphicsEnvironment env{*maxwell3d, *gpu_memory, program, native ? shader_addr : base_addr,
                                        start_address, {}, mesh_state};
                shader_info = MakeShaderInfo(env, *cpu_shader_addr);
                measure.AddProgram(shader_info->unique_hash);
                BackStats::ShaderBuildDone(measure.Finish(BackStats::shared.shader_builds));
            } catch (const Shader::Exception& error) {
                if (native) {
                    RememberRejection(*cpu_shader_addr, shader_addr, error.what());
                }
                throw;
            }
        }
        shader_infos[index] = shader_info;
        unique_hashes[index] = shader_info->unique_hash;
        if (mesh && (program == ShaderType::VertexB || program == ShaderType::Tessellation)) {
            // S15.37 contract 1: only these change identity; the same code is a task program with the
            // tessellation slot on and a mesh program without it.
            const bool task{program == ShaderType::VertexB &&
                            maxwell3d->regs.IsShaderConfigEnabled(ShaderType::Tessellation)};
            unique_hashes[index] = mesh_state.ProgramHash(shader_info->unique_hash, task);
        }
    }
    last_shaders_valid = true;
    return true;
} catch (const Shader::Exception& error) {
    auto& native = maxwell3d->GetNativeMacroEngine();
    if (!native.native_turing) throw;
    native.native_execution_failed = true;
    last_shaders_valid = false;
    // Rate-limited: the first 32, then every 1024th with the running total.
    static std::atomic<u64> rejected_native_shaders{};
    const u64 count = ++rejected_native_shaders;
    if (count <= 32 || count % 1024 == 0) {
        LOG_ERROR(HW_GPU, "Native graphics shader rejected: {} (rejections so far: {})", error.what(), count);
    }
    return false;
}

const ShaderInfo* ShaderCache::ComputeShader() {
    const GPUVAddr program_base{kepler_compute->regs.code_loc.Address()};
    const auto& qmd{kepler_compute->launch_description};
    const GPUVAddr shader_addr{program_base + qmd.program_start};
    const std::optional<VAddr> cpu_shader_addr{gpu_memory->GpuToCpuAddress(shader_addr)};
    if (!cpu_shader_addr) {
        LOG_ERROR(HW_GPU, "Invalid GPU address for shader {:#016x}", shader_addr);
        return nullptr;
    }
    if (const ShaderInfo* const shader = TryGet(*cpu_shader_addr)) {
        if (!Shader::Ampere::VerifyTrapGuards(shader->native_trap_prefix, [&](u32 bank, u32 offset) {
                return ReadNativeGuardConstant(*kepler_compute, *gpu_memory, bank, offset);
            })) throw Shader::RuntimeError("Native compute trap guard failed for the current dispatch");
        return shader;
    }
    if (kepler_compute->IsNativeMode()) {
        ThrowIfRejected(*cpu_shader_addr, shader_addr);
    }
    try {
        // V4.3 (docs/speed-round.md, statistics): as in RefreshStages.
        ShaderBuildStats::Scope measure{BackStats::Enabled(), ShaderBuildStats::Event::NewProgram};
        ComputeEnvironment env{*kepler_compute, *gpu_memory, program_base, qmd.program_start};
        const ShaderInfo* const info = MakeShaderInfo(env, *cpu_shader_addr);
        measure.AddProgram(info->unique_hash);
        BackStats::ShaderBuildDone(measure.Finish(BackStats::shared.shader_builds));
        return info;
    } catch (const Shader::Exception& error) {
        if (kepler_compute->IsNativeMode()) {
            RememberRejection(*cpu_shader_addr, shader_addr, error.what());
        }
        throw;
    }
}

void ShaderCache::GetGraphicsEnvironments(GraphicsEnvironments& result,
                                          const std::array<u64, NUM_PROGRAMS>& unique_hashes) {
    size_t env_index{};
    const GPUVAddr base_addr{maxwell3d->regs.program_region.Address()};
    const bool native = maxwell3d->GetNativeMacroEngine().native_turing;
    for (size_t index = 0; index < NUM_PROGRAMS; ++index) {
        if (unique_hashes[index] == 0) {
            continue;
        }
        const auto program{static_cast<Tegra::Engines::Maxwell3D::Regs::ShaderType>(index)};
        auto& env{result.envs[index]};
        const auto& config = maxwell3d->regs.pipelines[index];
        const u32 start_address{native ? 0 : config.offset};
        const GPUVAddr address = native
            ? (static_cast<u64>(config.reserved[0] & 0xff) << 32) | config.reserved[1]
            : base_addr;
        env = GraphicsEnvironment{*maxwell3d, *gpu_memory, program, address, start_address,
                                 shader_infos[index]->lowered_native, mesh_state};
        env.SetCachedSize(shader_infos[index]->size_bytes);
        result.env_ptrs[env_index++] = &env;
    }
}

namespace {
constexpr size_t REJECT_PREFIX_BYTES = 512;

// Number of leading bytes of the shader that are mapped (0 when too little is readable to tell
// two shaders apart).
size_t MappedPrefix(const Tegra::MemoryManager& gpu_memory, GPUVAddr gpu_addr) {
    size_t size = REJECT_PREFIX_BYTES;
    while (size >= 16 && !gpu_memory.IsFullyMappedRange(gpu_addr, size)) {
        size /= 2;
    }
    return size >= 16 ? size : 0;
}

u64 PrefixHash(const Tegra::MemoryManager& gpu_memory, GPUVAddr gpu_addr, size_t size) {
    std::array<u8, REJECT_PREFIX_BYTES> bytes;
    gpu_memory.ReadBlockUnsafe(gpu_addr, bytes.data(), size);
    return Common::CityHash64(reinterpret_cast<const char*>(bytes.data()), size);
}

// S4 (docs/history/native-shader-gaps-record.md): a rejected shader is translated once and then answered from
// `rejected_shaders`, so the translation count must stay near the number of distinct rejected shaders. These
// counters, on the slow paths only (a translation, or a memo entry dropped), say whether it does: "remembered"
// growing with time means the memo is being dropped ("invalidated by a write" / "prefix changed") and the shader is
// translated again. Rate-limited like the rejection logs: the first 32 events, then every 1024th.
void NoteRejectionEvent(const char* what, u64 address) {
    static std::atomic<u64> remembered{}, invalidated{}, changed{};
    std::atomic<u64>& counter = what[0] == 'r' ? remembered : what[0] == 'i' ? invalidated : changed;
    const u64 count = ++counter;
    if (count <= 32 || count % 1024 == 0) {
        LOG_WARNING(HW_GPU, "Native shader rejection {} at {:#x} (remembered {}, dropped by write {}, dropped by prefix {})",
                    what, address, remembered.load(), invalidated.load(), changed.load());
    }
}
} // Anonymous namespace

void ShaderCache::ThrowIfRejected(VAddr cpu_addr, GPUVAddr gpu_addr) {
    std::string error;
    {
        std::scoped_lock lock{lookup_mutex};
        const auto it = rejected_shaders.find(cpu_addr);
        if (it == rejected_shaders.end()) {
            return;
        }
        const size_t size = MappedPrefix(*gpu_memory, gpu_addr);
        if (size == it->second.prefix_size && PrefixHash(*gpu_memory, gpu_addr, size) == it->second.prefix_hash) {
            error = it->second.error;
        } else {
            rejected_shaders.erase(it);
            NoteRejectionEvent("prefix changed", cpu_addr);
            return;
        }
    }
    throw Shader::RuntimeError("{}", error);
}

void ShaderCache::DropRejections(VAddr addr, size_t size) {
    std::scoped_lock lock{lookup_mutex};
    if (rejected_shaders.empty()) {
        return;
    }
    const VAddr first = addr > max_rejected_prefix ? addr - max_rejected_prefix : 0;
    for (auto it = rejected_shaders.lower_bound(first);
         it != rejected_shaders.end() && it->first < addr + size;) {
        if (addr < it->first + it->second.prefix_size) {
            NoteRejectionEvent("invalidated by a write", it->first);
            it = rejected_shaders.erase(it);
        } else {
            ++it;
        }
    }
}

void ShaderCache::RememberRejection(VAddr cpu_addr, GPUVAddr gpu_addr, const char* error) {
    const size_t size = MappedPrefix(*gpu_memory, gpu_addr);
    if (size == 0) {
        return;
    }
    const u64 hash = PrefixHash(*gpu_memory, gpu_addr, size);
    std::scoped_lock lock{lookup_mutex};
    max_rejected_prefix = (std::max)(max_rejected_prefix, size);
    rejected_shaders.insert_or_assign(cpu_addr, RejectedShader{hash, size, error});
    NoteRejectionEvent("remembered", cpu_addr);
}

ShaderInfo* ShaderCache::TryGet(VAddr addr) const {
    static constexpr std::size_t kFastShaderEntries = 256;
    struct FastShaderSlot {
        const ShaderCache* owner{};
        u64 gen{};
        VAddr addr{~VAddr{0}};
        ShaderInfo* info{};
    };
    thread_local std::array<FastShaderSlot, kFastShaderEntries> fast_cache{};
    const u64 gen = invalidation_generation.load(std::memory_order_acquire);
    const std::size_t idx = static_cast<std::size_t>(((addr >> 6) ^ (addr >> 14)) & (kFastShaderEntries - 1));
    FastShaderSlot& slot = fast_cache[idx];
    if (slot.owner == this && slot.gen == gen && slot.addr == addr) [[likely]] {
        return slot.info;
    }

    std::scoped_lock lock{lookup_mutex};

    const auto it = lookup_cache.find(addr);
    if (it == lookup_cache.end()) {
        return nullptr;
    }
    ShaderInfo* const info = it->second->data;
    if (invalidation_generation.load(std::memory_order_acquire) == gen) {
        slot = FastShaderSlot{.owner = this, .gen = gen, .addr = addr, .info = info};
    }
    return info;
}

void ShaderCache::Register(std::unique_ptr<ShaderInfo> data, VAddr addr, size_t size) {
    std::scoped_lock lock{invalidation_mutex, lookup_mutex};

    const VAddr addr_end = addr + size;
    // docs/draw-path-plan.md 20.1: an entry on these pages makes a write over them do work (InvalidatePagesInRegion drops it),
    // so their quiet bits go, in the critical section that registers it (AnyEntryOnPages, the classification, takes the same
    // mutex). This is where today's own window sits: the code was read by the environment before this call, and a write
    // between that read and this registration finds no entry either way.
    // The shader owner's map goes with it (docs/critical-path-study.md 10.126).
    VideoCommon::ArmSessionQuietPages(VideoCommon::QuietOwner::Shader, addr, size);
    Entry* const entry = NewEntry(addr, addr_end, data.get());

    const u64 page_end = (addr_end + YUZU_PAGESIZE - 1) >> YUZU_PAGEBITS;
    for (u64 page = addr >> YUZU_PAGEBITS; page < page_end; ++page) {
        invalidation_cache[page].push_back(entry);
    }

    storage.push_back(std::move(data));

    device_memory.UpdatePagesCachedCount(addr, size, 1);
}

void ShaderCache::InvalidatePagesInRegion(VAddr addr, size_t size) {
    const VAddr addr_end = addr + size;
    const u64 page_end = (addr_end + YUZU_PAGESIZE - 1) >> YUZU_PAGEBITS;
    for (u64 page = addr >> YUZU_PAGEBITS; page < page_end; ++page) {
        auto it = invalidation_cache.find(page);
        if (it == invalidation_cache.end()) {
            continue;
        }
        InvalidatePageEntries(it->second, addr, addr_end);
    }
}

void ShaderCache::RemovePendingShaders() {
    if (marked_for_removal.empty()) {
        return;
    }
    // Remove duplicates
    std::ranges::sort(marked_for_removal);
    marked_for_removal.erase(std::unique(marked_for_removal.begin(), marked_for_removal.end()),
                             marked_for_removal.end());
    // Linear growth anyways - maybe consider static_vector instead?
    boost::container::small_vector<ShaderInfo*, 16> removed_shaders;
    std::scoped_lock lock{lookup_mutex};
    for (Entry* const entry : marked_for_removal) {
        removed_shaders.push_back(entry->data);
        auto const it = lookup_cache.find(entry->addr_start);
        ASSERT(it != lookup_cache.end());
        lookup_cache.erase(it);
    }
    marked_for_removal.clear();
    pending_removals.store(false, std::memory_order_seq_cst);

    if (!removed_shaders.empty()) {
        // Remove the given shaders from the cache
        std::erase_if(storage, [&removed_shaders](const std::unique_ptr<ShaderInfo>& shader) {
            return std::ranges::find(removed_shaders, shader.get()) != removed_shaders.end();
        });
    }
}

void ShaderCache::InvalidatePageEntries(std::vector<Entry*>& entries, VAddr addr, VAddr addr_end) {
    size_t index = 0;
    while (index < entries.size()) {
        Entry* const entry = entries[index];
        if (!entry->Overlaps(addr, addr_end)) {
            ++index;
            continue;
        }

        UnmarkMemory(entry);
        RemoveEntryFromInvalidationCache(entry);
        marked_for_removal.push_back(entry);
        invalidation_generation.fetch_add(1, std::memory_order_release);
        pending_removals.store(true, std::memory_order_seq_cst);
    }
}

void ShaderCache::RemoveEntryFromInvalidationCache(const Entry* entry) {
    const u64 page_end = (entry->addr_end + YUZU_PAGESIZE - 1) >> YUZU_PAGEBITS;
    for (u64 page = entry->addr_start >> YUZU_PAGEBITS; page < page_end; ++page) {
        const auto entries_it = invalidation_cache.find(page);
        ASSERT(entries_it != invalidation_cache.end());
        std::vector<Entry*>& entries = entries_it->second;

        const auto entry_it = std::ranges::find(entries, entry);
        ASSERT(entry_it != entries.end());
        entries.erase(entry_it);
    }
}

void ShaderCache::UnmarkMemory(Entry* entry) {
    if (!entry->is_memory_marked) {
        return;
    }
    entry->is_memory_marked = false;

    const VAddr addr = entry->addr_start;
    const size_t size = entry->addr_end - addr;
    device_memory.UpdatePagesCachedCount(addr, size, -1);
}

ShaderCache::Entry* ShaderCache::NewEntry(VAddr addr, VAddr addr_end, ShaderInfo* data) {
    auto entry = std::make_unique<Entry>(Entry{addr, addr_end, data});
    Entry* const entry_pointer = entry.get();

    lookup_cache.emplace(addr, std::move(entry));
    return entry_pointer;
}

const ShaderInfo* ShaderCache::MakeShaderInfo(GenericEnvironment& env, VAddr cpu_addr) {
    auto info = std::make_unique<ShaderInfo>();
    if (const std::optional<u64> cached_hash{env.Analyze()}) {
        info->unique_hash = *cached_hash;
        info->size_bytes = env.CachedSizeBytes();
    } else {
        // Slow path, not really hit on commercial games
        // Build a control flow graph to get the real shader size
        Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_block;
        Shader::Maxwell::Flow::CFG cfg{env, flow_block, env.StartAddress()};
        info->unique_hash = env.CalculateHash();
        info->size_bytes = env.ReadSizeBytes();
    }
    info->native_trap_prefix = env.NativeTrapPrefix();
    info->lowered_native = env.LoweredNative();
    const size_t size_bytes{env.SourceSizeBytes() ? env.SourceSizeBytes() : info->size_bytes};
    const ShaderInfo* const result{info.get()};
    Register(std::move(info), cpu_addr, size_bytes);
    return result;
}

} // namespace VideoCommon
