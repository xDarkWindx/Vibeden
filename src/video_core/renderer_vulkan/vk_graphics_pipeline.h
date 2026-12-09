// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <list>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <type_traits>
#include <vector>

#include <boost/container/static_vector.hpp>

#include "common/container/unordered_map.h"
#include "common/thread_worker.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/draw_path_stats.h"
#include "video_core/draw_split.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/renderer_vulkan/fixed_pipeline_state.h"
#include "video_core/renderer_vulkan/pipeline_helper.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_descriptor_buffer.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/render_view.h"
#include "video_core/texture_cache/buffer_texture_record.h"
#include "video_core/texture_cache/compact_texture_table.h"
#include "video_core/texture_cache/handle_table_cache.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace VideoCore {
class ShaderNotify;
}

namespace Vulkan {

/// HT3 keeps source references separate from the staging allocation, which starts after refusals.
struct HandleTableStaging {
    static constexpr size_t MaxCopies = 8;
    // 256 KiB covers large GPU-modified descriptor/handle tables (e.g. 80 KiB tables that hit 100% refusal at 64 KiB)
    // without forcing synchronous LendDraw; staging memory is allocated on demand from staging_pool.
    static constexpr size_t MaxBytes = 256 * 1024;
    struct HandleFieldLayout {
        u32 table_offset{}; ///< Byte offset of this Copy within the handle table [0..span)
        u32 stride{};       ///< Record stride in bytes (0 = compare full raw buffer)
        u32 count{};        ///< Number of table records
        u32 field_offset{}; ///< Byte offset of the u32 handle word within each record
        u32 excl_count{};   ///< Number of active exclusion words (<= 4)
        std::array<u32, 4> excl_offsets{};
        std::array<u32, 4> excl_masks{};

        bool operator==(const HandleFieldLayout&) const noexcept = default;
    };
    struct Copy {
        VkBuffer source;
        VkDeviceSize source_offset;
        size_t staging_offset;
        size_t capture_offset;
        size_t size;
        HandleFieldLayout layout{};
    };
    boost::container::static_vector<Copy, MaxCopies> copies;
    boost::container::static_vector<WfiSyncTarget, MaxCopies> pinned;
    size_t bytes{};
};

struct SharedCbufTextureArray {
    u64 key{};
    u64 shape{};
    u64 last_draw{};
    u32 count{};
    bool via_header_index{};
    std::vector<u8> bytes;
    VideoCommon::CompactTextureTable compact;
};

struct SharedCbufTextureArrays {
    std::list<SharedCbufTextureArray> entries;
    ::Common::unordered_map<u64, std::list<SharedCbufTextureArray>::iterator> by_key;
    u64 draw{};
};

/// docs/draw-path-plan.md 29 (PD-2 E4b): which part of a draw ConfigureSplitImpl runs on the calling thread. Whole: the draw as
/// before (every policy but render_thread=on, and every lent draw). EHalf (E, a posted draw): the buffer side, its descriptor
/// ranges and its commands, which it detaches into the continuation instead of replaying. RHalf (the render thread, later):
/// the descriptor tables, the texture side, the replay of E's commands and ConfigureDraw, reading the view engine.
namespace RenderHalves {
enum class Phase : u8 { Whole, EHalf, RHalf };
/// What E's half leaves for the render thread's half, by value (one per posted packet).
struct Continuation {
    const void* descriptor_data{};            ///< the draw's payload (the queue's upload start at E's Acquire)
    u64 descriptor_generation{};              ///< guest_descriptor_queue.Generation() at E's Acquire
    DescriptorUpdateEntry* draw_start{};      ///< the first entry of the draw's ranges
    /// The buffer side's commands, replayed by R before its descriptors; only those of packet `number` (PD2-E4-B4).
    VideoCommon::BufferCommands::SlotCommands commands;
    std::vector<VkBuffer> retained_wfi_joins;
    std::uint64_t number{};
    bool replayed{}; ///< R's half replayed them (an exception after the join must not replay them again)
};
inline thread_local Phase phase{Phase::Whole};
inline thread_local Continuation* continuation{};
/// The render thread's view engine (E4c): what the texture side and the R-side reads take instead of the bound engine.
inline thread_local Tegra::Engines::Maxwell3D* view_engine{};
} // namespace RenderHalves

struct GraphicsPipelineCacheKey {
    std::array<u64, 6> unique_hashes;
    FixedPipelineState state;

    size_t Hash() const noexcept;

    bool operator==(const GraphicsPipelineCacheKey& rhs) const noexcept;

    bool operator!=(const GraphicsPipelineCacheKey& rhs) const noexcept {
        return !operator==(rhs);
    }

    size_t Size() const noexcept {
        return sizeof(unique_hashes) + state.Size();
    }
};
static_assert(std::has_unique_object_representations_v<GraphicsPipelineCacheKey>);
static_assert(std::is_trivially_copyable_v<GraphicsPipelineCacheKey>);
static_assert(std::is_trivially_constructible_v<GraphicsPipelineCacheKey>);

} // namespace Vulkan

namespace std {
template <>
struct hash<Vulkan::GraphicsPipelineCacheKey> {
    size_t operator()(const Vulkan::GraphicsPipelineCacheKey& k) const noexcept {
        return k.Hash();
    }
};
} // namespace std

namespace Vulkan {

/// SPIR-V modules of the graphics stages, null for unused stages. Shared by the pipelines whose
/// keys differ only in state the shaders do not see (ShaderReuseCache).
using GraphicsShaderModules =
    std::array<vk::ShaderModule, Tegra::Engines::Maxwell3D::Regs::MaxShaderStage>;

class Device;
class PipelineStatistics;
class RenderPassCache;
class RescalingPushConstant;
class RenderAreaPushConstant;
class Scheduler;

class GraphicsPipeline {
    static constexpr size_t NUM_STAGES = Tegra::Engines::Maxwell3D::Regs::MaxShaderStage;

public:
    explicit GraphicsPipeline(
        Scheduler& scheduler, BufferCache& buffer_cache, TextureCache& texture_cache,
        vk::PipelineCache& pipeline_cache, VideoCore::ShaderNotify* shader_notify,
        const Device& device, DescriptorPool& descriptor_pool,
        GuestDescriptorQueue& guest_descriptor_queue,
        DescriptorBufferRing& descriptor_buffer_ring,
        SharedCbufTextureArrays& shared_cbuf_arrays, Common::ThreadWorker* worker_thread,
        PipelineStatistics* pipeline_statistics, RenderPassCache& render_pass_cache,
        const GraphicsPipelineCacheKey& key,
        std::shared_ptr<const GraphicsShaderModules> modules,
        const std::array<const Shader::Info*, NUM_STAGES>& infos,
        VkShaderModule occl_flag_module_ = VK_NULL_HANDLE,
        bool occl_flag_injected_ = false);

    bool HasDynamicVertexInput() const noexcept { return key.state.dynamic_vertex_input; }
    /// A task/mesh pipeline (B4, docs/native-shader-gaps.md S15.44 step 7): no vertex input, no index buffer.
    bool IsMeshPipeline() const noexcept { return is_mesh_pipeline; }
    /// PD2-E5-D1 (docs/draw-path-plan.md 32.20 item 5): the fragment shader writes no depth, sample mask or
    /// memory and binds no image or storage buffer, so a draw with no color write can skip its fragment stage (OCCL_LEAN).
    bool IsFragmentOcclLeanEligible() const noexcept { return fragment_occl_lean_eligible; }
    /// EDEN_OCCL_FLAG: either a lean fragment stage or a depth-only pipeline with no fragment stage.
    bool IsFragmentOcclFlagEligible() const noexcept { return fragment_occl_flag_eligible; }
    /// EDEN_OCCL_FLAG: colour-writing Lean fragment stage without subgroup/quad/helper/A2C ops.
    bool IsFragmentOcclColourEligible() const noexcept { return fragment_occl_colour_eligible; }
    /// EDEN_OCCL_FLAG: discarding fragment stage without depth/sample/memory writes or subgroup/quad/A2C ops.
    bool IsFragmentOcclDiscardEligible() const noexcept { return fragment_occl_discard_eligible; }
    /// True when this pipeline writes the EDEN_OCCL_FLAG BDA slot (host shader or injected guest fragment).
    bool IsOcclFlag() const noexcept { return occl_flag_module != VK_NULL_HANDLE || occl_flag_injected; }
    bool IsOcclFlagDiscard() const noexcept { return occl_flag_is_discard; }
    [[nodiscard]] GraphicsPipeline* OcclParent() const noexcept { return occl_flag_parent; }
    [[nodiscard]] VkPipeline Handle() const noexcept { return *pipeline; }
    [[nodiscard]] bool HasShaderStores() const noexcept { return has_shader_stores; }
    [[nodiscard]] bool SupportsPrepassDynamicState() const noexcept {
        return key.state.extended_dynamic_state != 0 &&
               (key.state.extended_dynamic_state_3_blend != 0 ||
                key.state.color_write_enable_dynamic != 0);
    }
    [[nodiscard]] VkPipelineLayout PipelineLayout() const noexcept { return *pipeline_layout; }
    [[nodiscard]] VkShaderStageFlags PushConstantStages() const noexcept { return push_constant_stages; }
    [[nodiscard]] const std::shared_ptr<const GraphicsShaderModules>& SpvModules() const noexcept {
        return spv_modules;
    }
    [[nodiscard]] const GraphicsPipelineCacheKey& Key() const noexcept { return key; }
    [[nodiscard]] const std::array<Shader::Info, NUM_STAGES>& StageInfos() const noexcept {
        return stage_infos;
    }
    [[nodiscard]] const std::array<u32, 5>& UniformBufferMasks() const noexcept {
        return enabled_uniform_buffer_masks;
    }
    [[nodiscard]] const VideoCommon::UniformBufferSizes& UniformBufferSizes() const noexcept {
        return uniform_buffer_sizes;
    }
    [[nodiscard]] bool UsesDescriptorBuffer() const noexcept { return uses_descriptor_buffer; }
    /// OCCL_LEAN (pipeline cache owned, draw thread only): cached pixel-less sibling and state
    /// (0 = unchecked, 1 = sibling ready, 2 = ineligible/failed/vertex-differs).
    GraphicsPipeline* occl_sibling{};
    u8 occl_sibling_state{};
    /// EDEN_OCCL_FLAG (pipeline cache owned, draw thread only): cached early-Z flag sibling and state.
    GraphicsPipeline* occl_flag_sibling{};
    u8 occl_flag_sibling_state{};
    /// EDEN_OCCL_FLAG colour variant (prologue BDA store in guest fragment) and discard-no-writes variant (epilogue store).
    GraphicsPipeline* occl_flag_colour{};
    u8 occl_flag_colour_state{};
    GraphicsPipeline* occl_flag_discard{};
    u8 occl_flag_discard_state{};
    /// EDEN_OCCL_FLAG layout-compatible host pre-pass variant (full descriptor layout + vulkan_occl_flag.frag).
    GraphicsPipeline* occl_flag_prepass_compat{};
    u8 occl_flag_prepass_compat_state{};
    /// EDEN_OCCL_FLAG back-pointer from a discard-direct variant to its parent full pipeline.
    GraphicsPipeline* occl_flag_parent{};
    bool occl_flag_is_discard{};
    /// With a task program the draw launches task workgroups, else mesh workgroups.
    bool HasTaskProgram() const noexcept { return has_task_program; }
    /// docs/draw-path-plan.md 29 (PD-2 E3 forecast): texture or image buffer descriptors in any stage (the buffer cache
    /// fills them while it binds, so such a draw stays lent once draws post).
    bool HasTexelBuffers() const noexcept {
        return has_texel_buffers;
    }
    bool HasBufferTextureSource() const noexcept {
        return has_buffer_texture_source;
    }
    /// P2-B (10.257): storage image descriptors written by any graphics stage (may modify/register overlapping images on R).
    bool HasWrittenImages() const noexcept {
        for (const Shader::Info& info : stage_infos) {
            for (const auto& desc : info.image_descriptors) {
                if (desc.is_written) {
                    return true;
                }
            }
        }
        return false;
    }
    /// docs/draw-path-plan.md 29 (PD-2 E4a) and 31 (E4e): reads, on E at the draw's place, what this pipeline's texture side
    /// will read of the game's memory for its handles, from `engine`'s constant buffer bindings, into `capture` (sealed):
    /// the words of plain texture and image descriptors (the secondary bank included) and of index programs, the block of
    /// a constant buffer array, the records' span of a buffer-backed table and the resolved record of a one-element
    /// descriptor. Takes the buffer cache's mutex (E only) to ask whether a table's or record's bytes are GPU-modified.
    /// Posted when everything was captured; HandleTableGpuModified when a table or record reads bytes the GPU wrote (R
    /// must not download them: the draw is lent); HandleTables when a path cannot be captured (an array past 32-bit
    /// offsets or over the syncpoint shim, a root or mapping the legacy path throws for, an invalid exclusion field).
    [[nodiscard]] VideoCommon::RenderView::LendReason CaptureHandles(const Tegra::Engines::Maxwell3D& engine,
                                                                     Tegra::MemoryManager& memory,
                                                                     VideoCommon::RenderView::HandleCapture& capture,
                                                                     bool record_index_words = true,
                                                                     HandleTableStaging* staged = nullptr) const;
    bool SupportsAlphaToCoverage() const noexcept {
        return fragment_has_color0_output;
    }

    u32 FragmentStoreMask() const noexcept {
        return fragment_store_mask;
    }

    /// Color targets this pipeline may write. The guest GPU leaves render targets that the
    /// fragment shader does not output untouched, while Vulkan leaves their contents undefined
    /// (NVIDIA overwrites them), so unwritten targets get a zero write mask.
    u32 WrittenColorTargets() const noexcept {
        return fragment_store_mask;
    }

    size_t PipelineHash() const noexcept {
        return key.Hash();
    }

    bool SupportsAlphaToOne() const noexcept {
        return fragment_has_color0_output;
    }

    bool UsesExtendedDynamicState() const noexcept {
        return key.state.extended_dynamic_state != 0;
    }
    GraphicsPipeline& operator=(GraphicsPipeline&&) noexcept = delete;
    GraphicsPipeline(GraphicsPipeline&&) noexcept = delete;

    GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;
    GraphicsPipeline(const GraphicsPipeline&) = delete;

    void AddTransition(GraphicsPipeline* transition);

    bool Configure(bool is_indexed) {
        return configure_func(this, is_indexed);
    }

    [[nodiscard]] static constexpr u64 PipelineKeyFingerprint(const GraphicsPipelineCacheKey& k) noexcept {
        return k.unique_hashes[1] ^ (k.unique_hashes[5] * 0x9E3779B97F4A7C15ULL) ^
               (k.unique_hashes[0] * 0xBF58476D1CE4E5B9ULL) ^
               static_cast<u64>(k.state.raw1) ^ (static_cast<u64>(k.state.raw2) << 32);
    }

    [[nodiscard]] GraphicsPipeline* Next(const GraphicsPipelineCacheKey& current_key) noexcept {
        const u64 fp = PipelineKeyFingerprint(current_key);
        if (pipeline_key_hash == fp && key == current_key) {
            return this;
        }
        const std::size_t n = transition_hashes.size();
        if (n == 0) {
            return nullptr;
        }
        const std::size_t hint = last_transition_hint;
        if (hint < n && transition_hashes[hint] == fp && transition_keys[hint] == current_key) [[likely]] {
            return transitions[hint];
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (transition_hashes[i] == fp && transition_keys[i] == current_key) {
                last_transition_hint = static_cast<u32>(i);
                return transitions[i];
            }
        }
        return nullptr;
    }

    [[nodiscard]] bool IsBuilt() const noexcept {
        return is_built.load(std::memory_order::relaxed);
    }

    template <typename Spec>
    static auto MakeConfigureSpecFunc() {
        return [](GraphicsPipeline* pl, bool is_indexed) { return pl->ConfigureImpl<Spec>(is_indexed); };
    }

    void SetEngine(Tegra::Engines::Maxwell3D* maxwell3d_, Tegra::MemoryManager* gpu_memory_) {
        // docs/draw-path-plan.md 29 (PD-2 E4d): E sets them while the render thread may read them for an earlier posted
        // draw; they change only at a channel bind (the render thread is caught up then), so an equal value is not written.
        if (maxwell3d != maxwell3d_) {
            maxwell3d = maxwell3d_;
        }
        if (gpu_memory != gpu_memory_) {
            gpu_memory = gpu_memory_;
        }
    }
    /// PD2-E4-B2: the descriptor entries a draw with this pipeline acquires.
    [[nodiscard]] u32 NumDescriptorEntries() const noexcept {
        return num_descriptor_entries;
    }
    /// PD-2 E4d: whether ConfigureSplitImpl takes this pipeline (no texture or image buffer descriptors).
    [[nodiscard]] bool UsesSplitBody() const noexcept {
        return split_body;
    }

private:
    template <typename Spec>
    bool ConfigureImpl(bool is_indexed);

    /// draw_sides=split: the same draw in the order pre-step, texture side, buffer side, join (docs/draw-path-plan.md 24.3).
    template <typename Spec>
    bool ConfigureSplitImpl(bool is_indexed);

    /// Dedicated fast path for E's half of a posted draw (buffer side only, no texture scratch or dirty-flag overlay).
    template <typename Spec>
    bool ConfigureEHalf(bool is_indexed);

    /// `writes_depth_stencil`: the draw may write depth or stencil (Scheduler::RequestRenderpass, policy feedback_barrier).
    bool ConfigureDraw(const RescalingPushConstant& rescaling, const RenderAreaPushConstant& render_are,
                       const void* descriptor_data, u64 descriptor_generation, bool writes_depth_stencil);

    const VideoCommon::CompactTextureTable* LookupOrDecodeSharedCbufArray(
        const Shader::TextureDescriptor& desc, u64 primary_inside, u64 secondary_inside,
        bool via_header_index, std::span<const u8> view, bool stats,
        VideoCommon::CompactTextureStats& compact_stats);

    void MakePipeline(VkRenderPass render_pass);

    void Validate();

    const GraphicsPipelineCacheKey key;
    const u64 pipeline_key_hash{PipelineKeyFingerprint(key)};
    u32 last_transition_hint{0};
    Tegra::Engines::Maxwell3D* maxwell3d;
    Tegra::MemoryManager* gpu_memory;
    const Device& device;
    TextureCache& texture_cache;
    BufferCache& buffer_cache;
    vk::PipelineCache& pipeline_cache;
    Scheduler& scheduler;
    GuestDescriptorQueue& guest_descriptor_queue;
    DescriptorBufferRing& descriptor_buffer_ring;
    SharedCbufTextureArrays& shared_cbuf_arrays;

    bool (*configure_func)(GraphicsPipeline*, bool){};

    std::vector<u64> transition_hashes;
    std::vector<GraphicsPipelineCacheKey> transition_keys;
    std::vector<GraphicsPipeline*> transitions;

    std::shared_ptr<const GraphicsShaderModules> spv_modules;

    std::array<Shader::Info, NUM_STAGES> stage_infos;

    /// Handles of the buffer-backed (and constant buffer array) texture arrays as read at their last draws (see ConfigureImpl),
    /// four tables per descriptor (TC-M1, docs/draw-path-plan.md 32.96). Pure function of the inputs kept with each, so a draw
    /// whose handle records are byte-identical reuses them; the texture and sampler lookups still run on every draw.
    VideoCommon::HandleTableCache<4> buffer_texture_handles;
    /// Per constant-buffer texture descriptor on this pipeline: the key of the shared decode it last used.
    std::vector<std::pair<const Shader::TextureDescriptor*, u64>> shared_array_keys;
    /// The one record a one-element buffer-backed descriptor read at its last draw (S13c): its pair, and the table of
    /// one element built from it, kept while the pair is the same. Same lifetime rules as above.
    struct SingleRecordHandle {
        const Shader::TextureDescriptor* desc{};
        VideoCommon::SingleRecordKey key;
        VideoCommon::CompactTextureTable table;
    };
    std::deque<SingleRecordHandle> single_record_handles;
    /// docs/speed-round.md V10.3 item 1, statistics only: this pipeline's last draw as BackStats::draw_coherence saw
    /// it (written only with the statistics on; 88 bytes).
    VideoCommon::DrawPathStats::Snapshot coherence_last{};
    /// docs/draw-path-plan.md 7.1 (DP0), statistics only: the last 8 distinct hashes of each draw field of this pipeline.
    /// Allocated at the pipeline's first measured draw, read and written only by the draw thread, dies with the pipeline.
    std::unique_ptr<VideoCommon::DrawPathStats::SimulationState> simulation_state;
    std::array<u32, 5> enabled_uniform_buffer_masks{};
    VideoCommon::UniformBufferSizes uniform_buffer_sizes{};
    u32 num_descriptor_entries{};
    size_t num_image_elements{};
    u32 num_textures{};
    bool fragment_has_color0_output{};
    bool fragment_occl_lean_eligible{}; ///< computed once in the constructor, see IsFragmentOcclLeanEligible
    bool fragment_occl_flag_eligible{}; ///< computed once in the constructor, see IsFragmentOcclFlagEligible
    bool fragment_occl_colour_eligible{}; ///< colour-writing Lean fragment eligible for prologue BDA flag store
    bool fragment_occl_discard_eligible{}; ///< discarding fragment eligible for epilogue BDA flag store (no Z/S writes)
    bool occl_flag_injected{}; ///< true when guest fragment SPIR-V has BDA occl_flag_store injected
    VkShaderModule occl_flag_module{VK_NULL_HANDLE}; ///< non-owning host fragment module owned by PipelineCache
    bool has_shader_stores{}; ///< any graphics stage writes storage buffers, storage images, or global memory
    bool has_texel_buffers{};
    bool has_buffer_texture_source{};
    u8 capture_stages_mask{};
    bool is_mesh_pipeline{};
    bool has_task_program{};
    /// Stages of the push constant range: every graphics stage, plus task and mesh in a mesh pipeline.
    VkShaderStageFlags push_constant_stages{VK_SHADER_STAGE_ALL_GRAPHICS};
    u32 fragment_store_mask{0xff};

    vk::DescriptorSetLayout descriptor_set_layout;
    DescriptorAllocator descriptor_allocator;
    vk::PipelineLayout pipeline_layout;
    vk::DescriptorUpdateTemplate descriptor_update_template;
    vk::Pipeline pipeline;

    DescriptorBufferLayout descriptor_buffer_layout;
    /// The last payload this pipeline wrote, read in place from the descriptor queue's ring while unchanged.
    const DescriptorUpdateEntry* last_descriptor_payload{};
    u64 last_descriptor_payload_generation{};
    VkDeviceSize last_descriptor_buffer_offset{};
    u32 last_descriptor_buffer_chunk{};
    u64 last_descriptor_buffer_generation{};

    std::condition_variable build_condvar;
    std::mutex build_mutex;
    std::atomic_bool is_built{false};
    bool uses_push_descriptor{false};
    bool uses_descriptor_buffer{false};
    bool uses_bindless_texture_heap{false};
    /// The pipeline takes the split body (docs/draw-path-plan.md 24.3): the entry ranges tile the layout and no stage has
    /// texture or image buffer descriptors (their view and their binding need both caches). Set by the constructor.
    bool split_body{false};
    /// Why the pipeline takes the legacy body (valid when not split_body).
    VideoCommon::DrawSides::LegacyReason legacy_under_split_reason{VideoCommon::DrawSides::LegacyReason::TextureBuffers};
    /// Where each (stage, side) writes its entries in the range a draw acquires (video_core/draw_split.h).
    VideoCommon::DrawSplit::DrawRanges descriptor_ranges{};
};

} // namespace Vulkan
