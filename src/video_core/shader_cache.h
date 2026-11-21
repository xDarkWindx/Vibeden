// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <map>
#include <array>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include "common/container/unordered_map.h"
#include <utility>
#include <vector>

#include "common/common_types.h"
#include <ranges>
#include "video_core/control/channel_state_cache.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/mesh_state.h"
#include "video_core/shader_environment.h"

namespace Shader {
struct Info;
}

namespace Tegra {
class MemoryManager;
}

namespace Tegra::Control {
struct ChannelState;
}

namespace VideoCommon {

/// R4 (docs/architecture-plan.md 12.6; mechanism D of 12.5): the one place that says what the translation of a program
/// gave up (Shader::Info::degradations and the mirrored fields, shader_recompiler/degradation.h). Called once per
/// program, after its emission, by the pipeline caches. Every nonzero entry goes in one line with the program's hash,
/// at Warning when the worst entry is of severity image and at Info otherwise, under a log budget per worst severity that
/// starts again with each game. The S15-D40 line of the untracked global accesses (untracked_global_accesses,
/// untracked_global_no_low_address, storage_candidates_dropped, undeclared_dynamic_pointer_leaves; tools/perf-report
/// reads it) is written as before, with its own budget. The undefined values (S16.16 H3) are said for native programs
/// only (`native`), as before.
void NoteProgramDegradations(const Shader::Info& info, u64 unique_hash, bool native);

class GenericEnvironment;

struct ShaderInfo {
    u64 unique_hash{};
    size_t size_bytes{};
    std::vector<Shader::Ampere::Instruction> native_trap_prefix;
    /// Lowered code of a native program, reused when its pipelines are built.
    std::shared_ptr<const LoweredNativeCode> lowered_native;
};

class ShaderCache : public VideoCommon::ChannelSetupCaches<VideoCommon::ChannelInfo> {
    static constexpr u64 YUZU_PAGEBITS = 14;
    static constexpr u64 YUZU_PAGESIZE = u64(1) << YUZU_PAGEBITS;

    static constexpr size_t NUM_PROGRAMS = 6;

    struct Entry {
        VAddr addr_start;
        VAddr addr_end;
        ShaderInfo* data;

        bool is_memory_marked = true;

        bool Overlaps(VAddr start, VAddr end) const noexcept {
            return start < addr_end && addr_start < end;
        }
    };

public:
    /// @brief Removes shaders inside a given region
    /// @note Checks for ranges
    /// @param addr Start address of the invalidation
    /// @param size Number of bytes of the invalidation
    void InvalidateRegion(VAddr addr, size_t size);

    /// InvalidateRegion for each range, under one lock and one removal pass.
    void InvalidateRegions(std::span<const std::pair<DAddr, std::size_t>> sequences);

    /// docs/draw-path-plan.md 18.2 item 5, statistics only: whether a shader is cached on a page that the ranges touch
    /// (InvalidateRegions would look at its entries). Takes the invalidation lock; changes nothing.
    [[nodiscard]] bool AnyEntryOnPages(std::span<const std::pair<DAddr, std::size_t>> sequences);

    /// docs/draw-path-plan.md 20.1: whether entries wait for RemovePendingShaders (OnCacheInvalidation marks them and leaves
    /// the removal to the next InvalidateRegion(s), whatever range). A batch of quiet pages may skip InvalidateRegions only
    /// when this is false. Any thread, no lock.
    [[nodiscard]] bool HasPendingRemovals() const {
        return pending_removals.load(std::memory_order_seq_cst);
    }

    /// @brief Unmarks a memory region as cached and marks it for removal
    /// @param addr Start address of the CPU write operation
    /// @param size Number of bytes of the CPU write operation
    void OnCacheInvalidation(VAddr addr, size_t size);

    /// @brief Flushes delayed removal operations
    void SyncGuestHost();

    [[nodiscard]] u64 InvalidationGeneration() const noexcept {
        return invalidation_generation.load(std::memory_order_acquire);
    }

    /// Revalidate guest-written mesh headers before reusing a lookup across a flush.
    [[nodiscard]] bool GraphicsStagesUnchanged() const;

protected:
    struct GraphicsEnvironments {
        std::array<GraphicsEnvironment, NUM_PROGRAMS> envs;
        std::array<Shader::Environment*, NUM_PROGRAMS> env_ptrs{};

        std::span<Shader::Environment* const> Span() const noexcept {
            return std::span(env_ptrs.begin(), std::ranges::find(env_ptrs, nullptr));
        }
    };

    explicit ShaderCache(Tegra::MaxwellDeviceMemoryManager& device_memory);

    /// @brief Update the hashes and information of shader stages
    /// @param unique_hashes Shader hashes to store into when a stage is enabled
    /// @return True no success, false on error
    bool RefreshStages(std::array<u64, NUM_PROGRAMS>& unique_hashes);

    /// @brief Returns information about the current compute shader
    /// @return Pointer to a valid shader, nullptr on error
    const ShaderInfo* ComputeShader();

    /// @brief Collect the current graphics environments
    void GetGraphicsEnvironments(GraphicsEnvironments& result,
                                 const std::array<u64, NUM_PROGRAMS>& unique_hashes);

    std::array<const ShaderInfo*, NUM_PROGRAMS> shader_infos{};
    bool last_shaders_valid = false;
    /// B4 (docs/native-shader-gaps.md S15.37 S15-B4): the mesh state the current task and mesh programs were refreshed
    /// with, the one copy the environments take. Off (control 0) while the mesh bit is off or the program is not native.
    MeshState mesh_state{};

    Tegra::MaxwellDeviceMemoryManager& device_memory;

private:
    /// @brief The mesh registers and, with the geometry slot on, its primitive header (S15.37)
    /// @return False when the header address is not mapped
    bool ReadMeshState(MeshState& state) const;

    /// @brief Tries to obtain a cached shader starting in a given address
    /// @note Doesn't check for ranges, the given address has to be the start of the shader
    /// @param addr Start address of the shader, this doesn't cache for region
    /// @return Pointer to a valid shader, nullptr when nothing is found
    ShaderInfo* TryGet(VAddr addr) const;

    /// @brief Rethrows the remembered rejection of the shader at a given address, if any
    /// @note The remembered entry is dropped when the first bytes of the shader changed
    void ThrowIfRejected(VAddr cpu_addr, GPUVAddr gpu_addr);

    /// @brief Remembers that the shader at a given address was rejected by the compiler
    void RememberRejection(VAddr cpu_addr, GPUVAddr gpu_addr, const char* error);

    /// @brief Forgets remembered rejections overlapping a written region
    /// @pre invalidation_mutex is locked
    void DropRejections(VAddr addr, size_t size);

    /// @brief Register in the cache a given entry
    /// @param data Shader to store in the cache
    /// @param addr Start address of the shader that will be registered
    /// @param size Size in bytes of the shader
    void Register(std::unique_ptr<ShaderInfo> data, VAddr addr, size_t size);

    /// @brief Invalidate pages in a given region
    /// @pre invalidation_mutex is locked
    void InvalidatePagesInRegion(VAddr addr, size_t size);

    /// @brief Remove shaders marked for deletion
    /// @pre invalidation_mutex is locked
    void RemovePendingShaders();

    /// @brief Invalidates entries in a given range for the passed page
    /// @param entries         Vector of entries in the page, it will be modified on overlaps
    /// @param addr            Start address of the invalidation
    /// @param addr_end        Non-inclusive end address of the invalidation
    /// @pre invalidation_mutex is locked
    void InvalidatePageEntries(std::vector<Entry*>& entries, VAddr addr, VAddr addr_end);

    /// @brief Removes all references to an entry in the invalidation cache
    /// @param entry Entry to remove from the invalidation cache
    /// @pre invalidation_mutex is locked
    void RemoveEntryFromInvalidationCache(const Entry* entry);

    /// @brief Unmarks an entry from the rasterizer cache
    /// @param entry Entry to unmark from memory
    void UnmarkMemory(Entry* entry);

    /// @brief Creates a new entry in the lookup cache and returns its pointer
    /// @pre lookup_mutex is locked
    Entry* NewEntry(VAddr addr, VAddr addr_end, ShaderInfo* data);

    /// @brief Create a new shader entry and register it
    const ShaderInfo* MakeShaderInfo(GenericEnvironment& env, VAddr cpu_addr);


    mutable std::mutex lookup_mutex;
    std::mutex invalidation_mutex;

    ::Common::unordered_map<u64, std::unique_ptr<Entry>> lookup_cache;
    ::Common::unordered_map<u64, std::vector<Entry*>> invalidation_cache;
    std::vector<std::unique_ptr<ShaderInfo>> storage;
    std::vector<Entry*> marked_for_removal;
    /// marked_for_removal is not empty; written under invalidation_mutex, read without it (HasPendingRemovals).
    std::atomic<bool> pending_removals{false};
    std::atomic<u64> invalidation_generation{};

    /// Shaders whose environment could not be built (native dry run and lowering both failed). Without
    /// this every draw or dispatch analysed and lowered the same rejected shader again.
    struct RejectedShader {
        u64 prefix_hash;
        size_t prefix_size;
        std::string error;
    };
    /// Ordered by address so invalidations only visit rejections that can overlap them.
    std::map<u64, RejectedShader> rejected_shaders;
    size_t max_rejected_prefix{};
};

} // namespace VideoCommon
