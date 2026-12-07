// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include "common/container/unordered_map.h"
#include <utility>
#include <vector>
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "common/bit_util.h"
#include "common/common_types.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/query_cache/query_cache.h"
#include "video_core/query_cache/sample_segments.h"
#include "video_core/renderer_vulkan/query_value_copy.h"
#include "video_core/download_staging.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "common/scope_exit.h"
#include "video_core/renderer_vulkan/vk_query_cache.h"
#include "video_core/lot_census.h"
#include "video_core/render_pages.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

using Tegra::Engines::Maxwell3D;
using VideoCommon::QueryType;

namespace {
class SamplesQueryBank : public VideoCommon::BankBase {
public:
    // 4096 slots keep a whole frame of occlusion queries inside one bank instead of exhausting 256-slot banks mid-frame
    // and lending draws synchronously to E for samples room; SamplesQueryBank is heap-allocated (32 KiB host_results).
    static constexpr size_t BANK_SIZE = 4096;
    static constexpr size_t QUERY_SIZE = 8;
    explicit SamplesQueryBank(const Device& device_, Scheduler& scheduler_, size_t index_,
                              u64* flag_cpu_base_ = nullptr, u64 flag_gpu_base_ = 0,
                              VkBuffer flag_vk_buf_ = VK_NULL_HANDLE,
                              VkDeviceSize flag_buf_offset_ = 0)
        : BankBase(BANK_SIZE), device{device_}, scheduler{scheduler_}, index{index_},
          flag_cpu_base{flag_cpu_base_}, flag_gpu_base{flag_gpu_base_},
          flag_vk_buf{flag_vk_buf_}, flag_buf_offset{flag_buf_offset_} {
        const auto& dev = device.GetLogical();
        query_pool = dev.CreateQueryPool({
            .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .queryType = VK_QUERY_TYPE_OCCLUSION,
            .queryCount = BANK_SIZE,
            .pipelineStatistics = 0,
        });
        Reset();
    }

    ~SamplesQueryBank() = default;

    void Reset() override {
        ASSERT(references == 0);
        VideoCommon::BankBase::Reset();
        ++generation;
        if (used_hw_queries) {
            if (device.IsHostQueryResetSupported()) {
                const auto& dev = device.GetLogical();
                dev.ResetQueryPool(*query_pool, 0, BANK_SIZE);
            } else {
                scheduler.RequestOutsideRenderPassOperationContext();
                scheduler.Record([pool = *query_pool](vk::CommandBuffer cmdbuf) {
                    cmdbuf.ResetQueryPool(pool, 0, BANK_SIZE);
                });
            }
            used_hw_queries = false;
        }
        const bool had_flag_writes = has_flag_slots || verify_flag_seen.any();
        flag_slot_bits.reset();
        verify_flag_seen.reset();
        verify_nonflag_seen.reset();
        has_flag_slots = false;
        if (had_flag_writes && flag_vk_buf != VK_NULL_HANDLE) {
            // Bank is guaranteed dead on device (last_used_tick < current tick), so zeroing in
            // upload_cmdbuf runs strictly before any draw in the current submission touches this bank.
            scheduler.RecordWithUploadBuffer(
                [buf = flag_vk_buf, off = flag_buf_offset](vk::CommandBuffer,
                                                           vk::CommandBuffer upload) {
                    upload.FillBuffer(buf, off, BANK_SIZE * sizeof(u64), 0);
                });
        }
        if (flag_cpu_base != nullptr && had_flag_writes) {
            std::memset(flag_cpu_base, 0, BANK_SIZE * sizeof(u64));
        }
        host_results.fill(0ULL);
        next_bank = 0;
    }

    void MarkFlagSlot(size_t slot) noexcept {
        flag_slot_bits.set(slot);
        has_flag_slots = true;
    }
    void MarkHwQuerySlot() noexcept {
        used_hw_queries = true;
    }
    void NoteVerifyDraw(size_t slot, bool is_flag) noexcept {
        if (is_flag) {
            verify_flag_seen.set(slot);
        } else {
            verify_nonflag_seen.set(slot);
        }
    }
    [[nodiscard]] bool IsVerifyFlagOnlySlot(size_t slot) const noexcept {
        return verify_flag_seen.test(slot) && !verify_nonflag_seen.test(slot);
    }
    [[nodiscard]] bool HasAnyFlagSlots() const noexcept { return has_flag_slots; }
    [[nodiscard]] bool IsFlagSlot(size_t slot) const noexcept { return flag_slot_bits.test(slot); }
    [[nodiscard]] u64 FlagGpuAddr(size_t slot) const noexcept {
        return flag_gpu_base + slot * sizeof(u64);
    }
    [[nodiscard]] VkDeviceSize FlagBufOffset(size_t slot) const noexcept {
        return flag_buf_offset + slot * sizeof(u64);
    }
    [[nodiscard]] u64 ReadFlagResult(size_t slot) const noexcept {
        return flag_cpu_base != nullptr ? flag_cpu_base[slot] : 0ULL;
    }
    void CopyFlagResultsToHost(size_t start, size_t count) noexcept {
        if (flag_cpu_base != nullptr && count != 0) {
            std::memcpy(&host_results[start], flag_cpu_base + start, count * sizeof(u64));
        }
    }

    /// PD2-E5-B2: the slots Reserve still gives before the bank is closed.
    size_t FreeSlots() const {
        return IsClosed() ? 0 : bank_size - current_slot;
    }
    void AddReference(size_t how_many = 1) {
        BankBase::AddReference(how_many);
        last_used_tick = scheduler.CurrentTick();
    }

    void CloseReference(size_t how_many = 1) {
        ASSERT(how_many <= references.load(std::memory_order_relaxed));
        // Recycling's acquire load of zero must observe the fencing thread's completed reads
        // of host_results, not only its arithmetic reference count.
        references.fetch_sub(how_many, std::memory_order_release);
    }

    [[nodiscard]] bool IsDead() const {
        // Stamped when recorded: the device's completion, not render_thread=on's cap (Scheduler::IsFreeOnDevice).
        return BankBase::IsDead() && scheduler.IsFreeOnDevice(last_used_tick);
    }

    void Sync(size_t start, size_t size) {
        const auto& dev = device.GetLogical();
        const VkResult query_result = dev.GetQueryResults(
            *query_pool, static_cast<u32>(start), static_cast<u32>(size), sizeof(u64) * size,
            &host_results[start], sizeof(u64), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        switch (query_result) {
        case VK_SUCCESS:
            return;
        case VK_ERROR_DEVICE_LOST:
            device.ReportLoss();
            [[fallthrough]];
        default:
            throw vk::Exception(query_result);
        }
    }

    VkQueryPool GetInnerPool() {
        return *query_pool;
    }

    size_t GetIndex() const {
        return index;
    }

    const std::array<u64, BANK_SIZE>& GetResults() const {
        return host_results;
    }

    u64 Generation() const { return generation; }

    size_t next_bank;

private:
    const Device& device;
    Scheduler& scheduler;
    const size_t index;
    vk::QueryPool query_pool;
    std::array<u64, BANK_SIZE> host_results;
    std::bitset<BANK_SIZE> flag_slot_bits{};
    std::bitset<BANK_SIZE> verify_flag_seen{};
    std::bitset<BANK_SIZE> verify_nonflag_seen{};
    u64* flag_cpu_base{};
    u64 flag_gpu_base{};
    VkBuffer flag_vk_buf{VK_NULL_HANDLE};
    VkDeviceSize flag_buf_offset{};
    bool used_hw_queries{true};
    bool has_flag_slots{};
    u64 last_used_tick{};
    u64 generation{};
};

using BaseStreamer = VideoCommon::SimpleStreamer<VideoCommon::HostQueryBase>;

struct HostSyncValues {
    DAddr address;
    size_t size;
    size_t offset;

    static constexpr bool GeneratesBaseBuffer = false;
};

// An empty span still identifies a posted WFI, for which a destination miss is terminal.
thread_local const std::span<const WfiSyncTarget>* t_wfi_sync_targets{};

void ReportMissingWfiTarget(DAddr address, std::size_t size) {
    auto& misses = VideoCommon::RenderView::checks.wfi_sync_target_misses;
    if (misses.fetch_add(1, std::memory_order_relaxed) < 8) {
        LOG_ERROR(Render_Vulkan, "[RenderThread] WFI sync target missing for {:#x}, {} bytes",
                  address, size);
    }
}

class SamplesStreamer : public BaseStreamer {
    using Ledger = VideoCommon::Samples::Ledger;
    using Packet = VideoCommon::Samples::Packet;
    using Span = VideoCommon::Samples::Span;
    static constexpr size_t MaxBanks = VideoCommon::Samples::MaxPackets + 2;
    struct CpuValue {
        DAddr address;
        size_t size;
        u64 value;
        static constexpr bool GeneratesBaseBuffer = true;
    };
    struct Buffers {
        vk::Buffer samples;
        vk::Buffer snapshot;
    };
public:
    explicit SamplesStreamer(size_t id_, QueryCacheRuntime& runtime_,
                             VideoCore::RasterizerInterface* rasterizer_,
                             [[maybe_unused]] TextureCache& texture_cache_, const Device& device_,
                             Scheduler& scheduler_, const MemoryAllocator& memory_allocator_,
                             StagingBufferPool& staging_pool_, ComputePassDescriptorQueue& queue, DescriptorPool& descriptor_pool)
        : BaseStreamer(id_), runtime{runtime_}, rasterizer{rasterizer_}, device{device_},
          scheduler{scheduler_}, memory_allocator{memory_allocator_}, staging_pool{staging_pool_} {
        // An invalid value throws and nobody catches it: log the reason before the process dies, then rethrow.
        try {
            if (const char* value = std::getenv("EDEN_QUERY_SEGMENT_VALUES")) {
                const std::string_view option{value};
                if (option != "0" && option != "1") {
                    throw std::invalid_argument("EDEN_QUERY_SEGMENT_VALUES accepts only 0 or 1");
                }
                diagnose_values = option == "1";
            }
        } catch (const std::invalid_argument& error) {
            LOG_CRITICAL(Render_Vulkan, "[QuerySegments] invalid environment key: {}", error.what());
            throw;
        }
        const auto driver = device.GetDriverID();
        cpu_only = driver == VK_DRIVER_ID_QUALCOMM_PROPRIETARY ||
                   driver == VK_DRIVER_ID_ARM_PROPRIETARY || driver == VK_DRIVER_ID_MESA_TURNIP;
        // query_copy_wait (docs/env-switches.md): auto is resolved here, where the driver is known.
        const auto asked = Core::Policy::Session().query_copy_wait;
        const bool amd = driver == VK_DRIVER_ID_AMD_PROPRIETARY || driver == VK_DRIVER_ID_AMD_OPEN_SOURCE;
        copy_wait = VideoCommon::Samples::ResolveCopyWait(static_cast<u8>(asked), amd);
        static constexpr std::array<const char*, 3> asked_names{"auto", "wait", "last"};
        LOG_INFO(Render_Vulkan, "[QueryCopyWait] query_copy_wait={} on driver {}: {}{}",
                 asked_names.at(static_cast<size_t>(asked)), static_cast<u32>(driver),
                 copy_wait == VideoCommon::Samples::CopyWait::Last
                     ? "last (relaxed: a packet's sample copies wait for its newest query only)"
                     : "wait (every sample copy waits for its queries)",
                 cpu_only ? "; inactive: this driver reads the queries on the CPU" : "");
        if (diagnose_values) {
            LOG_INFO(Render_Vulkan, "[QuerySegments] values enabled, backend={}, driver={}, precise={}; extra snapshot download per checkpoint",
                     cpu_only ? "cpu" : "gpu", static_cast<u32>(driver), Settings::IsGPULevelHigh());
        }
        int requested_flag_mode = 1;
        if (const char* env = std::getenv("EDEN_OCCL_FLAG"); env != nullptr && env[0] != '\0') {
            const int parsed = std::atoi(env);
            requested_flag_mode = (parsed == 0 || parsed == 2) ? parsed : 1;
        }
        if (!cpu_only && device.IsOcclFlagDeviceAddressEnabled()) {
            constexpr size_t total_slots = MaxBanks * SamplesQueryBank::BANK_SIZE + 1;
            constexpr VkDeviceSize total_bytes = total_slots * sizeof(u64);
            // DeviceLocal VRAM flag buffer keeps all fragment BDA stores off PCIe (coalesced in GPU L2);
            // host-visible coherent mirror receives sealed flag runs at Checkpoint for FenceThread reads.
            const VkBufferCreateInfo flag_ci{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = total_bytes,
                .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                         VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                         VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            };
            const VkBufferCreateInfo mirror_ci{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = total_bytes,
                .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            };
            flag_buffer = memory_allocator.CreateBuffer(flag_ci, MemoryUsage::DeviceLocal);
            flag_mirror = memory_allocator.CreateBuffer(mirror_ci, MemoryUsage::Download);
            if (flag_mirror.IsHostVisible() && flag_mirror.IsHostCoherent()) {
                flag_base_bda = device.GetLogical().GetBufferDeviceAddress(*flag_buffer);
                if (flag_base_bda != 0) {
                    flag_sink_bda =
                        flag_base_bda + MaxBanks * SamplesQueryBank::BANK_SIZE * sizeof(u64);
                    flag_mapped = reinterpret_cast<u64*>(flag_mirror.Mapped().data());
                    std::memset(flag_mapped, 0, total_bytes);
                    active_flag_bda = flag_sink_bda;
                    flag_mode = requested_flag_mode;
                    scheduler.RecordWithUploadBuffer(
                        [buf = *flag_buffer, total_bytes](vk::CommandBuffer,
                                                          vk::CommandBuffer upload) {
                            upload.FillBuffer(buf, 0, total_bytes, 0);
                        });
                }
            }
        }
        LOG_INFO(Render_Vulkan,
                 "[OcclFlag] mode={} (requested={}, bda={}, coherent={}, bda_addr={:#x}, boot_gpu_high={})",
                 flag_mode, requested_flag_mode, device.IsOcclFlagDeviceAddressEnabled(),
                 flag_mirror.IsHostCoherent(), flag_base_bda, Settings::IsGPULevelHigh());
        const VkBuffer flag_vk_buf = flag_mapped != nullptr ? *flag_buffer : VK_NULL_HANDLE;
        for (size_t i = 0; i < MaxBanks; ++i) {
            u64* const cpu_base =
                flag_mapped != nullptr ? flag_mapped + i * SamplesQueryBank::BANK_SIZE : nullptr;
            const u64 gpu_base =
                flag_base_bda != 0 ? flag_base_bda + i * SamplesQueryBank::BANK_SIZE * sizeof(u64) : 0;
            const VkDeviceSize buf_off = i * SamplesQueryBank::BANK_SIZE * sizeof(u64);
            bank_pool[i] = std::make_unique<SamplesQueryBank>(device, scheduler, i, cpu_base,
                                                              gpu_base, flag_vk_buf, buf_off);
            bank_pool[i]->Close();
        }
        if (!cpu_only) {
            reducer.emplace(device, scheduler, descriptor_pool, queue);
            carry = CreateBuffer(sizeof(u64));
            for (auto& buffer : buffers) {
                buffer.samples = CreateBuffer(VideoCommon::Samples::MaxSlices * sizeof(u64));
                // The total that enters the packet and the one after each of its steps (7.5.32, 7.5.47).
                buffer.snapshot = CreateBuffer(VideoCommon::Samples::MaxReports * sizeof(u64));
            }
        }
    }

    /// PD2-E5-B2 (docs/draw-path-plan.md 32.3): the room before each limit this counter drains at, for E with R caught
    /// up (render_view.h SamplesPostBudget). Only the next bank is counted, and only when it is already free.
    /// L4-1 (32.53, L4-D6, L4-D11): retires first (R stopped; the fence thread only touches atomics of this path), and with
    /// `with_regions` copies the regions of the tail's reports (the first MaxSampleRegions; more marks the overflow).
    void FillPressure(VideoCommon::RenderView::SamplesPressure& pressure, bool with_regions) {
        namespace S = VideoCommon::Samples;
        ledger.Retire();
        pressure.unbudgeted_mutations = UnbudgetedLedgerMutations(); // BC1-B3: read with the ledger state it describes
        pressure.tail_has_report = ledger.TailHasReport();           // BC1-TRAP-4: a reset's outcome is predicted
        pressure.last_is_zeroing = ledger.LastStepIsZeroing();
        pressure.packets = S::MaxPackets - ledger.InFlight();
        pressure.slices = S::MaxSlices - ledger.Slices();
        pressure.reports = S::MaxReports - ledger.TailReports();
        // e2_samples_budget (promoted from EDEN_SAMPLES_UNIFORM_ALIGN, docs/critical-path-study.md 10.230/10.259):
        // with 64 or more free slots in the current bank the next one is not asked (IsDead reads the device's
        // timeline): fewer slots than the real room only makes the budget stricter.
        const bool uniform_fast = Core::Policy::Session().e2_samples_budget != Core::Policy::E2SamplesBudget::Off;
        pressure.bank_slots = current_bank != nullptr ? current_bank->FreeSlots() : 0;
        if ((!uniform_fast || pressure.bank_slots < 64) && bank_pool[next_bank]->IsDead()) {
            pressure.bank_slots += SamplesQueryBank::BANK_SIZE;
        }
        pressure.region_count = 0;
        pressure.regions_known = with_regions;
        pressure.regions_overflow = false;
        pressure.uniform_from_notes = with_regions;
        pressure.uniform_aligned = true;
        pressure.uniform_width = 0;
        if (with_regions) {
            if (uniform_fast && ledger.TailUniformAligned()) {
                // O(1): no walk of the tail. The regions are not copied, so they count as overflowed: a report that is
                // not of the tail's aligned width then takes the conservative answer (MaySeal true).
                pressure.uniform_aligned = true;
                pressure.uniform_width = ledger.TailUniformWidth();
                pressure.regions_overflow = ledger.TailHasReport();
            } else {
                ledger.ForEachTailRegion([&pressure](std::uint64_t address, std::size_t width) {
                    pressure.NoteRegion(address, width); // L4-D15: a region once, and the uniform alignment facts
                });
            }
        }
    }

    VideoCommon::RenderView::SamplesPressure Pressure(bool with_regions) {
        VideoCommon::RenderView::SamplesPressure pressure;
        FillPressure(pressure, with_regions);
        return pressure;
    }

    /// BC1-B3 (docs/draw-path-plan.md 32.67): ledger mutations made outside a posted packet (E, the front under a fence, a lent
    /// body), which no SamplesPostBudget reservation paid for. Inside a posted packet the budget already counted them, so
    /// they are not counted (one branch). The budget re-reads the counter when it differs from the one its room was taken at.
    void NoteUnbudgetedMutation() {
        if (VideoCommon::RenderPages::playing_packet == 0) {
            unbudgeted_ledger_mutations.fetch_add(1, std::memory_order_relaxed);
        }
    }
    [[nodiscard]] std::uint64_t UnbudgetedLedgerMutations() const {
        return unbudgeted_ledger_mutations.load(std::memory_order_relaxed);
    }

    // Called by draw entry points BEFORE taking either cache lock. No wait is allowed in StartCounter.
    void PrepareCounter() override {
        namespace BackStats = VideoCommon::BackStats;
        // Statistics only: which of Prepare's two drains ran (with the ring full, or after its own seal).
        bool sealed_by_limit = false;
        VideoCommon::Samples::Prepare(
            ledger, [this] { PauseCounter(); },
            [this, &sealed_by_limit] {
                sealed_by_limit = true;
                Count(BackStats::shared.sample_packets_pressure);
                CheckpointFor(VideoCommon::RenderView::SealCause::Slices);
            },
            [this, &sealed_by_limit] {
                Count(sealed_by_limit ? BackStats::shared.sample_drains_after_seal
                                      : BackStats::shared.sample_drains_budget);
                Drain();
            });
        // Resets can abandon slots without creating packets. Bound their physical pools too.
        if (current_bank && current_bank->IsClosed() && !bank_pool[next_bank]->IsDead()) {
            PauseCounter();
            if (ledger.Slices()) {
                Count(BackStats::shared.sample_packets_banks);
                CheckpointFor(VideoCommon::RenderView::SealCause::Other);
            }
            Count(BackStats::shared.sample_drains_banks);
            Drain();
            const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::QueryCounterDrain}; // EDEN_LOT_CENSUS (SB1)
            if (scheduler.CounterSubmitsInPacket(VideoCommon::RenderPages::playing_packet)) {
                // docs/critical-path-study.md 10.152 SB3 (submit_in_packet=on): inside a posted packet the submission is
                // SubmitInPacket (no cap), and the wait is for the tick this thread recorded into, on the device.
                scheduler.WaitTick(scheduler.RecordingTick(), VideoCommon::SubmitInPacket::Reason::SamplesCounterDrain);
            } else {
                scheduler.Finish();
            }
        }
    }

    [[nodiscard]] int EffectiveFlagMode() const noexcept {
        return (flag_mapped != nullptr && !Settings::IsGPULevelHigh()) ? flag_mode : 0;
    }

    void SetNextFlagDraw(bool is_flag) {
        const int mode = EffectiveFlagMode();
        if (mode == 0) {
            next_draw_is_flag = false;
            return;
        }
        if (mode == 2) {
            next_draw_is_flag = false;
            verify_next_is_flag = is_flag;
            if (ledger.Active() && current_bank != nullptr) {
                current_bank->NoteVerifyDraw(active_slot, is_flag);
            }
            return;
        }
        next_draw_is_flag = is_flag;
        if (!ledger.Active()) {
            return;
        }
        if (active_is_flag && !is_flag) {
            // Switching from an open flag slot to a non-flag counted draw in the same query window:
            // close the flag slot (no EndQuery) and open a hardware query slot (summed by Totals).
            PauseCounter();
            StartCounter();
        } else if (!active_is_flag && is_flag) {
            // Hardware query already open in this window: keep it counting and sink the flag store.
            active_flag_bda = flag_sink_bda;
        }
    }

    [[nodiscard]] u64 OcclFlagAddress() const noexcept {
        return active_flag_bda;
    }

    [[nodiscard]] u64 OcclFlagSinkAddress() const noexcept {
        return flag_sink_bda;
    }

    [[nodiscard]] bool IsHwQueryActive() const noexcept {
        return ledger.Active() && !active_is_flag;
    }

    [[nodiscard]] bool IsVerifyMode() const noexcept {
        return EffectiveFlagMode() == 2;
    }

    [[nodiscard]] bool CanDeferVerifyBeginQuery() const noexcept {
        if (EffectiveFlagMode() != 2) {
            return false;
        }
        if (!ledger.Active()) {
            return true;
        }
        return ledger.Slices() < VideoCommon::Samples::MaxSlices &&
               ((current_bank != nullptr && current_bank->FreeSlots() >= 1) ||
                bank_pool[next_bank]->IsDead());
    }

    void DeferNextVerifyBeginQuery() noexcept {
        defer_next_begin_query = true;
        verify_next_is_flag = true;
    }

    [[nodiscard]] std::pair<VkQueryPool, u32> TakeDeferredVerifyBeginQuery() noexcept {
        const VkQueryPool pool = std::exchange(deferred_verify_pool, VK_NULL_HANDLE);
        const u32 slot = std::exchange(deferred_verify_slot, 0U);
        return {pool, slot};
    }

    void StartCounter() override {
        if (ledger.Active()) return;
        if (!current_bank || current_bank->IsClosed()) {
            auto& bank = *bank_pool[next_bank];
            if (!bank.IsDead()) {
                throw std::runtime_error("sample query bank budget exhausted before reservation");
            }
            current_bank_id = next_bank;
            next_bank = (next_bank + 1) % MaxBanks;
            bank.Reset();
            current_bank = &bank;
        }
        const auto [reserved, slot] = current_bank->Reserve();
        if (!reserved) throw std::runtime_error("sample query slot reservation failed");
        ledger.Begin(current_bank_id, current_bank->Generation(), slot);
        NoteUnbudgetedMutation();
        current_bank->AddReference();
        active_slot = slot;
        const int mode = EffectiveFlagMode();
        if (mode == 1 && next_draw_is_flag) {
            current_bank->MarkFlagSlot(slot);
            active_is_flag = true;
            active_flag_bda = current_bank->FlagGpuAddr(slot);
            ++flag_slots_opened;
        } else {
            current_bank->MarkHwQuerySlot();
            active_is_flag = false;
            active_flag_bda = (mode == 2) ? current_bank->FlagGpuAddr(slot) : flag_sink_bda;
            if (mode == 2) {
                current_bank->NoteVerifyDraw(slot, verify_next_is_flag);
            }
            ++query_slots_opened;
            if (mode == 2 && defer_next_begin_query) {
                defer_next_begin_query = false;
                deferred_verify_pool = current_bank->GetInnerPool();
                deferred_verify_slot = static_cast<u32>(slot);
            } else {
                scheduler.Record([pool = current_bank->GetInnerPool(), slot](vk::CommandBuffer cmdbuf) {
                    cmdbuf.BeginQuery(pool, static_cast<u32>(slot),
                                     Settings::IsGPULevelHigh() ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
                });
            }
        }
        const u64 total_slots = flag_slots_opened + query_slots_opened;
        if (mode != 0 && (total_slots & 8191ULL) == 0) [[unlikely]] {
            const auto now = std::chrono::steady_clock::now();
            if (flag_last_report.time_since_epoch().count() == 0) {
                flag_last_report = now;
            } else if (now - flag_last_report >= std::chrono::seconds(10)) {
                LOG_INFO(Render_Vulkan,
                         "[OcclFlag] slots: flag={} query={} (all_flag_packets={} mixed_or_hw_packets={} verify_agree={} q0_f1={} q1_f0={})",
                         flag_slots_opened, query_slots_opened, flag_only_packets, hw_packets,
                         verify_agree.load(std::memory_order_relaxed),
                         verify_q0_f1.load(std::memory_order_relaxed),
                         verify_q1_f0.load(std::memory_order_relaxed));
                flag_last_report = now;
            }
        }
    }

    void PauseCounter() override {
        if (!ledger.Active()) return;
        if (!active_is_flag) {
            scheduler.Record([pool = current_bank->GetInnerPool(), slot = active_slot]
                             (vk::CommandBuffer cmdbuf) {
                cmdbuf.EndQuery(pool, static_cast<u32>(slot));
            });
        }
        active_is_flag = false;
        active_flag_bda = flag_sink_bda;
        ledger.Pause();
    }
    void CloseCounter() override { PauseCounter(); }

    void ResetCounter() override {
        // A reset after a report does not seal the packet (inventory 7.5.47): it becomes a zeroing step of the tail, which
        // the reports after it read as zero, and the report before it keeps the value of its own entry. The epoch does
        // not change and the reducer is not dispatched here. A tail without a report is discarded as before, and a
        // tail already at its 256 steps is sealed as before (the drain that makes room runs a fence commit that can seal
        // this tail itself, so the helper looks at the tail again after it); both change the epoch below.
        namespace BackStats = VideoCommon::BackStats;
        switch (VideoCommon::Samples::ResetTail(
            ledger, [this] { PauseCounter(); }, [this] {
                Count(BackStats::shared.sample_packets_reset);
                CheckpointFor(VideoCommon::RenderView::SealCause::Reset);
            },
            [this] {
                Count(BackStats::shared.sample_drains_report);
                Drain();
            })) {
        case VideoCommon::Samples::ResetOutcome::Zeroed:
            NoteUnbudgetedMutation(); // ResetTail's AddZeroing
            Count(BackStats::shared.sample_resets_zeroed);
            return;
        case VideoCommon::Samples::ResetOutcome::AlreadyZero:
            Count(BackStats::shared.sample_resets_already_zero);
            return;
        case VideoCommon::Samples::ResetOutcome::Discard:
        case VideoCommon::Samples::ResetOutcome::Sealed:
            break;
        }
        for (const auto& span : ledger.Tail()) CheckedBank(span).CloseReference(span.count);
        ledger.Reset();
        NoteUnbudgetedMutation();
    }

    size_t WriteCounter(DAddr address, bool has_timestamp, [[maybe_unused]] u32 value,
                        [[maybe_unused]] std::optional<u32> subreport) override {
        // The report does not seal (inventory 7.5.32): it ends the active slice and joins the open tail. Its place is
        // reserved first (7.5-B7, 7.5.37): a full ring is drained here, outside any fence commit and with no lock, so a
        // tail with a report always has a free slot for the seal that follows. A tail already holding MaxReports seals
        // before the report joins (and the ring is made room for again).
        // The region the host synchronization writes for this report. A report that crosses, without being identical to,
        // the region of one already on the tail seals the tail first (7.5-B8): one copy command per packet, with
        // disjoint destinations.
        // Four bytes without a timestamp, eight with one, as CounterReport publishes it to the guest (7.5-B10).
        const size_t width = VideoCommon::Samples::ReportWidth(has_timestamp);
        VideoCommon::Samples::PrepareReport(
            ledger, address, width, [this] { PauseCounter(); },
            [this] {
                const bool full = ledger.ReportsFull();
                Count(full ? VideoCommon::BackStats::shared.sample_packets_reports_full
                           : VideoCommon::BackStats::shared.sample_packets_overlap);
                CheckpointFor(full ? VideoCommon::RenderView::SealCause::Full : VideoCommon::RenderView::SealCause::Cross);
            },
            [this] {
                Count(VideoCommon::BackStats::shared.sample_drains_report);
                Drain();
            });
        Count(VideoCommon::BackStats::shared.sample_reports);
        const auto index = BuildQuery();
        auto* query = GetQuery(index);
        query->guest_address = address;
        query->flags &= ~VideoCommon::QueryFlagBits::IsOrphan;
        if (has_timestamp) query->flags |= VideoCommon::QueryFlagBits::HasTimestamp;
        ledger.AddReport(index, address, width);
        NoteUnbudgetedMutation();
        // The report is not final at creation: the synchronization that seals the tail gives it its position
        // in a packet, and Pop publishes its value, with no mutable global amend (BaseStreamer's amend stays zero).
        return index;
    }

    bool HasPendingSync() const override {
        return VideoCommon::Samples::SyncPending(ledger, !pending_sync.empty());
    }
    [[nodiscard]] bool CpuOnly() const noexcept { return cpu_only; }
    [[nodiscard]] bool DiagnoseValues() const noexcept { return diagnose_values; }
    void PresyncWrites() override {
        // A synchronization seals the tail if, and only if, it has a report (inventory 7.5.32, which replaces
        // 7.5.23's "no synchronization seals"): a tail without one is left open. HasUnsyncedQueries said so
        // before the commit, so the fence this runs in is real. A tail with a report and a full ring cannot arise
        // (WriteCounter reserved the slot); if it does, Presync throws instead of skipping the seal (7.5-B7).
        VideoCommon::Samples::Presync(ledger, [this] { PauseCounter(); }, [this] {
            Count(VideoCommon::BackStats::shared.sample_packets_sync);
            using VideoCommon::RenderView::SealCause;
            CheckpointFor(t_wfi_sync_targets ? SealCause::Sync : SealCause::Other);
        });
        if (cpu_only && !pending_sync.empty()) {
            // Query results are requested only after EndQuery has actually been submitted.
            // This never calls fencing recursively: Pop/operations remain in the normal order.
            const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::QueryPresync}; // EDEN_LOT_CENSUS (SB1)
            scheduler.Finish();
            std::scoped_lock lock{completion_mutex};
            for (const auto& packet : ledger.Packets()) Complete(*packet, false);
        }
    }
    void SyncWrites() override {
        for (const auto& packet : pending_sync) {
            // One copy command takes the values of a packet. Which reports write, and which are skipped (rewritten or
            // invalidated) or covered by a later report at the same address, is VideoCommon::Samples::ReportsToSync.
            const auto selected = VideoCommon::Samples::ReportsToSync(
                *packet, [this](const VideoCommon::Samples::Report& report) {
                    return True(GetQuery(report.query)->flags & (VideoCommon::QueryFlagBits::IsRewritten |
                                                                 VideoCommon::QueryFlagBits::IsInvalidated));
                });
            if (t_wfi_sync_targets != nullptr) {
                namespace RV = VideoCommon::RenderView;
                for (const auto& [report, write] : selected) {
                    if (write) {
                        RV::RequireWfiTarget(*t_wfi_sync_targets, *packet, report->address, report->width, [&] {
                            ReportMissingWfiTarget(report->address, report->width);
                        });
                    }
                }
            }
            std::vector<HostSyncValues> host_values;
            std::vector<CpuValue> cpu_values;
            for (const auto& [report, write] : selected) {
                auto* query = GetQuery(report->query);
                query->flags |= VideoCommon::QueryFlagBits::IsHostSynced;
                if (!write) continue;
                if (cpu_only) {
                    cpu_values.push_back(CpuValue{report->address, report->width, report->absolute});
                } else {
                    host_values.push_back(HostSyncValues{report->address, report->width, report->ReportOffset()});
                }
            }
            if (!cpu_values.empty()) runtime.SyncValues<CpuValue>(cpu_values);
            if (!host_values.empty()) runtime.SyncValues<HostSyncValues>(host_values, *buffers[packet->buffer].snapshot);
        }
        pending_sync.clear();
    }
    // Asked by the fence manager BEFORE the commit (ShouldFlush): a report on the tail makes the fence real,
    // because the commit seals the tail into it (inventory 7.5.32). A tail without a report does not.
    bool HasUnsyncedQueries() const override {
        return VideoCommon::Samples::FlushPending(ledger, !pending_flush.empty());
    }
    void PushUnsyncedQueries() override {
        VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::QuerySamples, !pending_flush.empty()); // EDEN_LOT_CENSUS (SB1)
        std::vector<std::shared_ptr<Packet>> batch = std::move(pending_flush);
        pending_flush.clear();
        // Enqueued after existing report operations and UnregisterPending, never before the report
        // operation has even been registered. Waiting on this flag therefore makes CPU progress too.
        rasterizer->SyncOperation([batch] {
            for (const auto& packet : batch) {
                packet->published.store(true, std::memory_order_release);
                packet->published.notify_all();
            }
        });
        std::scoped_lock lock{flush_mutex};
        flush_sets.push_back(std::move(batch));
    }
    void PopUnsyncedQueries() override {
        std::vector<std::shared_ptr<Packet>> batch;
        {
            std::scoped_lock lock{flush_mutex};
            batch = std::move(flush_sets.front());
            flush_sets.pop_front();
        }
        std::scoped_lock lock{completion_mutex};
        for (const auto& packet : batch) Complete(*packet);
    }

private:
    /// One event of the sample statistics (the medium sample segments line, docs/back-thread-split-plan.md 3.38).
    static void Count(std::atomic<u64>& counter, u64 delta = 1) {
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(counter, delta);
        }
    }
    vk::Buffer CreateBuffer(size_t size) {
        const VkBufferCreateInfo ci{
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = size,
            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };
        return memory_allocator.CreateBuffer(ci, MemoryUsage::DeviceLocal);
    }
    SamplesQueryBank& CheckedBank(const Span& span) {
        auto& bank = *bank_pool.at(span.bank);
        VideoCommon::Samples::ValidateGeneration(span, bank.Generation());
        return bank;
    }
    /// L4-1 (32.53, L4-D10): a seal inside a posted packet (on R) is counted by cause; any cause but a crossing breaks the
    /// samples budget's contract and is logged (the first 8), as Drain does.
    void CheckpointFor(VideoCommon::RenderView::SealCause cause) {
        if (VideoCommon::RenderPages::playing_packet != 0) [[unlikely]] {
            namespace RV = VideoCommon::RenderView;
            const u64 seen = RV::checks.samples_seals_posted[static_cast<std::size_t>(cause)].fetch_add(
                1, std::memory_order_relaxed);
            if (RV::SealOnRenderIsDefect(cause, t_wfi_sync_targets != nullptr,
                                         VideoCommon::E2SamplesBudget::seals_paid.load(std::memory_order_relaxed)) &&
                seen < 8) {
                LOG_ERROR(Render_Vulkan,
                          "[RenderThread] the samples counter sealed ({}) inside posted packet {} (render_thread=on): "
                          "the samples budget should have kept it on E",
                          RV::SealCauseNames[static_cast<std::size_t>(cause)], VideoCommon::RenderPages::playing_packet);
            }
        }
        Checkpoint();
    }
    void Checkpoint() {
        auto packet = ledger.Seal();
        NoteUnbudgetedMutation(); // BC1-D10: with the Seal itself, so no direct caller of Checkpoint escapes the count
        if (!cpu_only) {
            const auto src = *buffers[packet->buffer].samples;
            scheduler.RequestOutsideRenderPassOperationContext();
            bool any_flag = false;
            if (flag_mapped != nullptr) {
                for (const auto& span : packet->spans) {
                    if (CheckedBank(span).HasAnyFlagSlots()) {
                        any_flag = true;
                        break;
                    }
                }
            }
            if (!any_flag) {
                ++hw_packets;
                // One barrier for the packet, then its copies (Samples::PlanCopies): the spans of a packet write disjoint
                // entries of the packed input (Samples::Span::offset), so no copy of the packet waits for another.
                struct Copy {
                    VkQueryPool pool;
                    VideoCommon::Samples::SampleCopy copy;
                };
                const auto plan = VideoCommon::Samples::PlanCopies(packet->spans, copy_wait);
                const auto with_pool = [&](const VideoCommon::Samples::SampleCopy& copy) {
                    if (copy.wait) Count(VideoCommon::BackStats::shared.sample_copies_waited);
                    else Count(VideoCommon::BackStats::shared.sample_copies_unwaited);
                    return Copy{CheckedBank(packet->spans[copy.span]).GetInnerPool(), copy};
                };
                std::optional<Copy> waited;
                if (plan.waited) waited = with_pool(*plan.waited);
                std::vector<Copy> rest;
                rest.reserve(plan.rest.size());
                for (const auto& copy : plan.rest) rest.push_back(with_pool(copy));
                std::vector<VkBufferCopy> verify_mirror_copies;
                if (flag_mode == 2 && flag_mapped != nullptr) {
                    for (const auto& span : packet->spans) {
                        auto& bank = CheckedBank(span);
                        const VkDeviceSize flag_off = bank.FlagBufOffset(span.first);
                        verify_mirror_copies.push_back(VkBufferCopy{
                            .srcOffset = flag_off,
                            .dstOffset = flag_off,
                            .size = span.count * sizeof(u64),
                        });
                    }
                }
                const VkBuffer flag_vk_buf = flag_mapped != nullptr ? *flag_buffer : VK_NULL_HANDLE;
                const VkBuffer mirror_vk_buf = flag_mapped != nullptr ? *flag_mirror : VK_NULL_HANDLE;
                scheduler.Record([waited, rest = std::move(rest), src, flag_vk_buf, mirror_vk_buf,
                                  verify_mirror_copies = std::move(verify_mirror_copies)]
                                 (vk::CommandBuffer cmdbuf) {
                    const auto record = [&](const Copy& c) {
                        cmdbuf.CopyQueryPoolResults(c.pool, static_cast<u32>(c.copy.first), static_cast<u32>(c.copy.count),
                                                    src, c.copy.offset * sizeof(u64), sizeof(u64),
                                                    c.copy.wait ? VK_QUERY_RESULT_WAIT_BIT | VK_QUERY_RESULT_64_BIT
                                                                : VK_QUERY_RESULT_64_BIT);
                    };
                    // Ring reuse: prior readers, as well as writers, precede the packet's query copies.
                    const VkMemoryBarrier before{
                        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                    };
                    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, before);
                    if (!verify_mirror_copies.empty()) {
                        cmdbuf.CopyBuffer(flag_vk_buf, mirror_vk_buf, verify_mirror_copies);
                    }
                    if (waited) {
                        record(*waited);
                        // query_copy_wait=last: the copies without the wait start after the waited one ends, that is after
                        // the packet's newest query is available (relaxed: the older ones are assumed available by then).
                        const VkMemoryBarrier after_wait{
                            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                            .pNext = nullptr,
                            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        };
                        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, after_wait);
                    }
                    for (const auto& c : rest) record(c);
                });
            } else {
                struct QueryRun {
                    VkQueryPool pool;
                    u32 first;
                    u32 count;
                    VkDeviceSize dst_offset;
                };
                std::vector<VkBufferCopy> flag_copies;
                std::vector<VkBufferCopy> flag_mirror_copies;
                std::vector<QueryRun> query_copies;
                for (const auto& span : packet->spans) {
                    auto& bank = CheckedBank(span);
                    size_t i = 0;
                    while (i < span.count) {
                        const bool is_flag = bank.IsFlagSlot(span.first + i);
                        size_t j = i + 1;
                        while (j < span.count && bank.IsFlagSlot(span.first + j) == is_flag) {
                            ++j;
                        }
                        const size_t run_len = j - i;
                        if (is_flag) {
                            const VkDeviceSize flag_off = bank.FlagBufOffset(span.first + i);
                            const VkDeviceSize run_bytes = run_len * sizeof(u64);
                            flag_copies.push_back(VkBufferCopy{
                                .srcOffset = flag_off,
                                .dstOffset = (span.offset + i) * sizeof(u64),
                                .size = run_bytes,
                            });
                            flag_mirror_copies.push_back(VkBufferCopy{
                                .srcOffset = flag_off,
                                .dstOffset = flag_off,
                                .size = run_bytes,
                            });
                        } else {
                            query_copies.push_back(QueryRun{
                                .pool = bank.GetInnerPool(),
                                .first = static_cast<u32>(span.first + i),
                                .count = static_cast<u32>(run_len),
                                .dst_offset = (span.offset + i) * sizeof(u64),
                            });
                        }
                        i = j;
                    }
                }
                const VkBuffer flag_vk_buf = *flag_buffer;
                const VkBuffer mirror_vk_buf = *flag_mirror;
                if (query_copies.empty()) {
                    ++flag_only_packets;
                    scheduler.Record([flag_vk_buf, mirror_vk_buf, src,
                                      flag_copies = std::move(flag_copies),
                                      flag_mirror_copies = std::move(flag_mirror_copies)]
                                     (vk::CommandBuffer cmdbuf) {
                        // All slots are early-Z fragment BDA stores: narrow FRAGMENT|COMPUTE -> TRANSFER barrier,
                        // avoiding ALL_COMMANDS and VK_QUERY_RESULT_WAIT_BIT completely.
                        const VkMemoryBarrier before{
                            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                            .pNext = nullptr,
                            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
                            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                        };
                        cmdbuf.PipelineBarrier(
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, before);
                        if (!flag_copies.empty()) {
                            cmdbuf.CopyBuffer(flag_vk_buf, src, flag_copies);
                            cmdbuf.CopyBuffer(flag_vk_buf, mirror_vk_buf, flag_mirror_copies);
                        }
                    });
                } else {
                    ++hw_packets;
                    const bool wait_last_only =
                        (query_copies.size() > 1 || query_copies.back().count > 1) &&
                        Core::Policy::Session().query_copy_wait != Core::Policy::QueryCopyWait::Wait;
                    if (wait_last_only) {
                        Count(VideoCommon::BackStats::shared.sample_copies_waited);
                        const u64 unwaited_runs =
                            static_cast<u64>(query_copies.size() - 1) +
                            (query_copies.back().count > 1 ? 1ULL : 0ULL);
                        Count(VideoCommon::BackStats::shared.sample_copies_unwaited, unwaited_runs);
                    } else {
                        for ([[maybe_unused]] const auto& q : query_copies) {
                            Count(VideoCommon::BackStats::shared.sample_copies_waited);
                        }
                    }
                    scheduler.Record([flag_vk_buf, mirror_vk_buf, src, wait_last_only,
                                      flag_copies = std::move(flag_copies),
                                      flag_mirror_copies = std::move(flag_mirror_copies),
                                      query_copies = std::move(query_copies)](vk::CommandBuffer cmdbuf) {
                        const VkMemoryBarrier before{
                            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                            .pNext = nullptr,
                            .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                        };
                        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, before);
                        if (!flag_copies.empty()) {
                            cmdbuf.CopyBuffer(flag_vk_buf, src, flag_copies);
                            cmdbuf.CopyBuffer(flag_vk_buf, mirror_vk_buf, flag_mirror_copies);
                        }
                        if (wait_last_only) {
                            // Wait only on the packet's newest HW query; earlier queries on this queue are already done.
                            const QueryRun& last = query_copies.back();
                            const u32 last_idx = last.count - 1;
                            cmdbuf.CopyQueryPoolResults(
                                last.pool, last.first + last_idx, 1, src,
                                last.dst_offset + static_cast<VkDeviceSize>(last_idx) * sizeof(u64),
                                sizeof(u64), VK_QUERY_RESULT_WAIT_BIT | VK_QUERY_RESULT_64_BIT);
                            const VkMemoryBarrier after_wait{
                                .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                .pNext = nullptr,
                                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                            };
                            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                                   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, after_wait);
                            for (size_t idx = 0; idx + 1 < query_copies.size(); ++idx) {
                                const QueryRun& q = query_copies[idx];
                                cmdbuf.CopyQueryPoolResults(
                                    q.pool, q.first, q.count, src, q.dst_offset, sizeof(u64),
                                    VK_QUERY_RESULT_64_BIT);
                            }
                            if (last_idx > 0) {
                                cmdbuf.CopyQueryPoolResults(
                                    last.pool, last.first, last_idx, src, last.dst_offset,
                                    sizeof(u64), VK_QUERY_RESULT_64_BIT);
                            }
                        } else {
                            for (const auto& q : query_copies) {
                                cmdbuf.CopyQueryPoolResults(
                                    q.pool, q.first, q.count, src, q.dst_offset, sizeof(u64),
                                    VK_QUERY_RESULT_WAIT_BIT | VK_QUERY_RESULT_64_BIT);
                            }
                        }
                    });
                }
            }
            reducer->Run(*carry, *buffers[packet->buffer].snapshot, src,
                         VideoCommon::Samples::MakeReducerParams(*packet, gpu_epoch != packet->epoch));
            gpu_epoch = packet->epoch;
            if (diagnose_values) {
                auto& download = downloads[packet->buffer];
                if (download) staging_pool.FreeDeferred(*download);
                // The entries the packet wrote: the one that enters it and one per step (7.5.32, 7.5.47).
                const size_t entries_size = (packet->count + 1) * sizeof(u64);
                download = staging_pool.Request(entries_size, MemoryUsage::Download, true);
                scheduler.Record([src = *buffers[packet->buffer].snapshot, ref = *download, entries_size]
                                 (vk::CommandBuffer cmdbuf) {
                    const VkBufferCopy copy{0, ref.offset, entries_size};
                    cmdbuf.CopyBuffer(src, ref.buffer, copy);
                    const VkMemoryBarrier readback{
                        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                    };
                    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                          VK_PIPELINE_STAGE_HOST_BIT, 0, readback);
                });
            }
        }
        pending_sync.push_back(packet);
        pending_flush.push_back(std::move(packet));
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::QuerySamples); // EDEN_LOT_CENSUS (SB1): the seal, on E or inside a packet on R
    }
    void Complete(Packet& packet, bool gpu_completed = true) {
        if (gpu_completed) packet.gpu_done.store(true, std::memory_order_release);
        if (packet.cpu_done.load(std::memory_order_acquire)) return;
        // Called after fence completion, or Finish on CPU-only drivers. No results of an active
        // query are read. The same logical spans drive the GPU copies and this CPU sum.
        for (const auto& span : packet.spans) {
            auto& bank = CheckedBank(span);
            if (!bank.HasAnyFlagSlots()) {
                bank.Sync(span.first, span.count);
                if (flag_mode == 2 && flag_mapped != nullptr) {
                    for (size_t i = 0; i < span.count; ++i) {
                        const size_t slot = span.first + i;
                        if (!bank.IsVerifyFlagOnlySlot(slot)) continue;
                        const bool q_nz = bank.GetResults()[slot] != 0;
                        const bool f_nz = bank.ReadFlagResult(slot) != 0;
                        if (q_nz == f_nz) {
                            verify_agree.fetch_add(1, std::memory_order_relaxed);
                        } else if (!q_nz && f_nz) {
                            verify_q0_f1.fetch_add(1, std::memory_order_relaxed);
                        } else {
                            verify_q1_f0.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            } else {
                size_t i = 0;
                while (i < span.count) {
                    const bool is_flag = bank.IsFlagSlot(span.first + i);
                    size_t j = i + 1;
                    while (j < span.count && bank.IsFlagSlot(span.first + j) == is_flag) {
                        ++j;
                    }
                    if (is_flag) {
                        bank.CopyFlagResultsToHost(span.first + i, j - i);
                    } else {
                        bank.Sync(span.first + i, j - i);
                    }
                    i = j;
                }
            }
        }
        // Fills the value of every report of the packet (their positions) and returns the total at its end.
        packet.absolute = totals.Complete(packet, [this](const Span& span, size_t index) {
            return CheckedBank(span).GetResults()[span.first + index];
        });
        if (diagnose_values) {
            // Every report position and the end of the packet, CPU against GPU (the reducer's entries).
            bool mismatch = false;
            size_t zeroings = 0;
            for (const auto word : packet.zero) zeroings += static_cast<size_t>(std::popcount(word));
            u64 gpu_value = packet.absolute;
            if (!cpu_only) {
                const auto& download = *downloads[packet.buffer];
                staging_pool.Invalidate(download);
                const auto entry = [&](size_t position) {
                    u64 value;
                    std::memcpy(&value, download.mapped_span.data() + position * sizeof(u64), sizeof(value));
                    return value;
                };
                gpu_value = entry(packet.count);
                mismatch = gpu_value != packet.absolute;
                for (const auto& report : packet.reports) mismatch |= entry(report.slices) != report.absolute;
            }
            if (cpu_only) {
                LOG_INFO(Render_Vulkan, "[QuerySegments] epoch={} end={} steps={} zeroings={} reports={} cpu={} backend=cpu-only precise={}",
                         packet.epoch, packet.end, packet.count, zeroings, packet.reports.size(), packet.absolute, Settings::IsGPULevelHigh());
            } else {
                LOG_INFO(Render_Vulkan, "[QuerySegments] epoch={} end={} steps={} zeroings={} reports={} cpu={} gpu={} backend=gpu precise={}",
                         packet.epoch, packet.end, packet.count, zeroings, packet.reports.size(), packet.absolute, gpu_value, Settings::IsGPULevelHigh());
            }
            if (mismatch) {
                LOG_ERROR(Render_Vulkan, "[QuerySegments] CPU/GPU absolute mismatch");
                throw std::runtime_error("sample segment CPU/GPU absolute mismatch");
            }
        }
        for (const auto& report : packet.reports) {
            auto* query = GetQuery(report.query);
            query->value = report.absolute;
            query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
        }
        for (const auto& span : packet.spans) CheckedBank(span).CloseReference(span.count);
        packet.cpu_done.store(true, std::memory_order_release);
    }
    void Drain() {
        // PD2-E5-B2 alarm (must be 0): a drain signals a fence, which commits on the buffer cache: E's, with R stopped.
        // Inside a posted packet R would do it with E running (SamplesPostBudget should have prevented it).
        if (VideoCommon::RenderPages::playing_packet != 0) [[unlikely]] {
            namespace RV = VideoCommon::RenderView;
            if (RV::checks.samples_drains_posted.fetch_add(1, std::memory_order_relaxed) < 8) {
                LOG_ERROR(Render_Vulkan, "[RenderThread] the samples counter drained inside posted packet {} "
                                         "(render_thread=on): its fence commits on the buffer cache with E running",
                          VideoCommon::RenderPages::playing_packet);
            }
        }
        VideoCommon::Samples::DrainPackets(ledger,
            [this] { rasterizer->SignalFence([] {}); },
            [](Packet& last) { last.published.wait(false, std::memory_order_acquire); });
    }

    QueryCacheRuntime& runtime;
    VideoCore::RasterizerInterface* rasterizer;
    const Device& device;
    Scheduler& scheduler;
    const MemoryAllocator& memory_allocator;
    std::array<std::unique_ptr<SamplesQueryBank>, MaxBanks> bank_pool;
    size_t next_bank{};
    SamplesQueryBank* current_bank{};
    size_t current_bank_id{};
    size_t active_slot{};
    Ledger ledger;
    std::atomic<std::uint64_t> unbudgeted_ledger_mutations{0}; ///< NoteUnbudgetedMutation
    VideoCommon::Samples::Totals totals;
    StagingBufferPool& staging_pool;
    bool diagnose_values{};
    std::array<std::optional<StagingBufferRef>, VideoCommon::Samples::MaxPackets> downloads;
    u64 gpu_epoch{};
    bool cpu_only{};
    /// query_copy_wait (docs/env-switches.md), resolved against the driver at construction.
    VideoCommon::Samples::CopyWait copy_wait{VideoCommon::Samples::CopyWait::Every};
    vk::Buffer carry;
    std::array<Buffers, VideoCommon::Samples::MaxPackets> buffers;
    std::optional<QueriesSegmentSumPass> reducer;
    std::vector<std::shared_ptr<Packet>> pending_sync;
    std::vector<std::shared_ptr<Packet>> pending_flush;
    std::deque<std::vector<std::shared_ptr<Packet>>> flush_sets;
    std::mutex flush_mutex;
    std::mutex completion_mutex;
    vk::Buffer flag_buffer;
    vk::Buffer flag_mirror;
    u64 flag_base_bda{};
    u64 flag_sink_bda{};
    u64* flag_mapped{};
    int flag_mode{};
    bool next_draw_is_flag{};
    bool verify_next_is_flag{};
    bool defer_next_begin_query{};
    VkQueryPool deferred_verify_pool{VK_NULL_HANDLE};
    u32 deferred_verify_slot{};
    bool active_is_flag{};
    u64 active_flag_bda{};
    u64 flag_slots_opened{};
    u64 query_slots_opened{};
    u64 flag_only_packets{};
    u64 hw_packets{};
    std::atomic<u64> verify_agree{};
    std::atomic<u64> verify_q0_f1{};
    std::atomic<u64> verify_q1_f0{};
    std::chrono::steady_clock::time_point flag_last_report{};
};

// Transform feedback queries
class TFBQueryBank : public VideoCommon::BankBase {
public:
    static constexpr size_t BANK_SIZE = 1024;
    static constexpr size_t QUERY_SIZE = 4;
    explicit TFBQueryBank(Scheduler& scheduler_, const MemoryAllocator& memory_allocator,
                          size_t index_)
        : BankBase(BANK_SIZE), scheduler{scheduler_}, index{index_} {
        const VkBufferCreateInfo buffer_ci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = QUERY_SIZE * BANK_SIZE,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };
        buffer = memory_allocator.CreateBuffer(buffer_ci, MemoryUsage::DeviceLocal);
    }

    ~TFBQueryBank() = default;

    void Reset() override {
        ASSERT(references == 0);
        VideoCommon::BankBase::Reset();
    }

    void AddReference(size_t how_many = 1) {
        BankBase::AddReference(how_many);
        last_used_tick = scheduler.CurrentTick();
    }

    [[nodiscard]] bool IsDead() const {
        // Stamped when recorded: the device's completion, not render_thread=on's cap (Scheduler::IsFreeOnDevice).
        return BankBase::IsDead() && scheduler.IsFreeOnDevice(last_used_tick);
    }

    void Sync(StagingBufferRef& stagging_buffer, size_t extra_offset, size_t start, size_t size) {
        scheduler.RequestOutsideRenderPassOperationContext();
        scheduler.Record([this, dst_buffer = stagging_buffer.buffer, extra_offset, start,
                          size](vk::CommandBuffer cmdbuf) {
            std::array<VkBufferCopy, 1> copy{VkBufferCopy{
                .srcOffset = start * QUERY_SIZE,
                .dstOffset = extra_offset,
                .size = size * QUERY_SIZE,
            }};
            cmdbuf.CopyBuffer(*buffer, dst_buffer, copy);
        });
    }

    size_t GetIndex() const {
        return index;
    }

    VkBuffer GetBuffer() const {
        return *buffer;
    }

private:
    Scheduler& scheduler;
    const size_t index;
    vk::Buffer buffer;
    u64 last_used_tick{};
};

class PrimitivesSucceededStreamer;

class TFBCounterStreamer : public BaseStreamer {
public:
    explicit TFBCounterStreamer(size_t id_, QueryCacheRuntime& runtime_, const Device& device_,
                                Scheduler& scheduler_, const MemoryAllocator& memory_allocator_,
                                StagingBufferPool& staging_pool_)
        : BaseStreamer(id_), runtime{runtime_}, device{device_}, scheduler{scheduler_},
          memory_allocator{memory_allocator_}, staging_pool{staging_pool_} {
        buffers_count = 0;
        current_bank = nullptr;
        counter_buffers.fill(VK_NULL_HANDLE);
        offsets.fill(0);
        last_queries.fill(0);
        last_queries_stride.fill(1);
        stream_to_slot.fill(INVALID_SLOT);
        VkBufferUsageFlags counter_buffer_usage =
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (device.IsExtTransformFeedbackSupported()) {
            counter_buffer_usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT;
        }
        const VkBufferCreateInfo buffer_ci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = TFBQueryBank::QUERY_SIZE * NUM_STREAMS,
            .usage = counter_buffer_usage,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };

        counters_buffer = memory_allocator.CreateBuffer(buffer_ci, MemoryUsage::DeviceLocal);
        for (auto& c : counter_buffers) {
            c = *counters_buffer;
        }
        size_t base_offset = 0;
        for (auto& o : offsets) {
            o = base_offset;
            base_offset += TFBQueryBank::QUERY_SIZE;
        }
    }

    ~TFBCounterStreamer() = default;

    void StartCounter() override {
        if (!device.IsExtTransformFeedbackSupported()) {
            return;
        }
        FlushBeginTFB();
        has_started = true;
    }

    void PauseCounter() override {
        CloseCounter();
    }

    void ResetCounter() override {
        CloseCounter();
    }

    void CloseCounter() override {
        if (has_flushed_end_pending) {
            if (scheduler.IsRenderPassActive()) {
                FlushEndTFB();
            }
        }
        runtime.View3DRegs([this](Maxwell3D& maxwell3d) {
            if (maxwell3d.regs.transform_feedback_enabled == 0) {
                streams_mask = 0;
                has_started = false;
            }
        });
    }

    bool HasPendingSync() const override {
        return !pending_sync.empty();
    }

    void SyncWrites() override {
        CloseCounter();
        ::Common::unordered_map<size_t, std::vector<HostSyncValues>> sync_values_stash;
        for (auto q : pending_sync) {
            auto* query = GetQuery(q);
            if (True(query->flags & VideoCommon::QueryFlagBits::IsRewritten)) {
                continue;
            }
            if (True(query->flags & VideoCommon::QueryFlagBits::IsInvalidated)) {
                continue;
            }
            query->flags |= VideoCommon::QueryFlagBits::IsHostSynced;
            sync_values_stash.try_emplace(query->start_bank_id);
            sync_values_stash[query->start_bank_id].emplace_back(HostSyncValues{
                .address = query->guest_address,
                .size = TFBQueryBank::QUERY_SIZE,
                .offset = query->start_slot * TFBQueryBank::QUERY_SIZE,
            });
        }
        for (auto& p : sync_values_stash) {
            auto& bank = bank_pool.GetBank(p.first);
            runtime.template SyncValues<HostSyncValues>(p.second, bank.GetBuffer());
        }
        pending_sync.clear();
    }

    size_t WriteCounter(DAddr address, bool has_timestamp, u32 value,
                        std::optional<u32> subreport_) override {
        auto index = BuildQuery();
        auto* new_query = GetQuery(index);
        new_query->guest_address = address;
        new_query->value = 0;
        new_query->flags &= ~VideoCommon::QueryFlagBits::IsOrphan;
        if (has_timestamp) {
            new_query->flags |= VideoCommon::QueryFlagBits::HasTimestamp;
        }
        if (!device.IsExtTransformFeedbackSupported()) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }
        if (!subreport_) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }
        const size_t subreport = static_cast<size_t>(*subreport_);
        if (subreport >= NUM_STREAMS) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }
        last_queries[subreport] = address;
        if ((streams_mask & (1ULL << subreport)) == 0) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }
        const size_t slot = stream_to_slot[subreport];
        if (slot >= NUM_STREAMS) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }

        scheduler.RequestOutsideRenderPassOperationContext();
        CloseCounter();
        auto [bank_slot, data_slot] = ProduceCounterBuffer(slot);
        new_query->start_bank_id = static_cast<u32>(bank_slot);
        new_query->size_banks = 1;
        new_query->start_slot = static_cast<u32>(data_slot);
        new_query->size_slots = 1;
        pending_sync.push_back(index);
        pending_flush_queries.push_back(index);
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::QueryTfb); // EDEN_LOT_CENSUS (SB1)
        return index;
    }

    std::optional<std::pair<DAddr, size_t>> GetLastQueryStream(size_t stream) {
        if (stream >= NUM_STREAMS) {
            return std::nullopt;
        }
        if (last_queries[stream] != 0) {
            std::pair<DAddr, size_t> result(last_queries[stream], last_queries_stride[stream]);
            return result;
        }
        return std::nullopt;
    }

    Maxwell3D::Regs::PrimitiveTopology GetOutputTopology() const {
        return out_topology;
    }

    u32 GetPatchVertices() const {
        return patch_vertices;
    }

    bool HasUnsyncedQueries() const override {
        return !pending_flush_queries.empty();
    }

    void PushUnsyncedQueries() override {
        VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::QueryTfb, !pending_flush_queries.empty()); // EDEN_LOT_CENSUS (SB1)
        CloseCounter();
        auto staging_ref = staging_pool.Request(
            pending_flush_queries.size() * TFBQueryBank::QUERY_SIZE, MemoryUsage::Download, true);
        size_t offset_base = staging_ref.offset;
        for (auto q : pending_flush_queries) {
            auto* query = GetQuery(q);
            auto& bank = bank_pool.GetBank(query->start_bank_id);
            bank.Sync(staging_ref, offset_base, query->start_slot, 1);
            offset_base += TFBQueryBank::QUERY_SIZE;
            bank.CloseReference();
        }
        static constexpr VkMemoryBarrier WRITE_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        };
        scheduler.RequestOutsideRenderPassOperationContext();
        scheduler.Record([](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   vk::PIPELINE_STAGE_HOST, 0, WRITE_BARRIER);
        });

        std::scoped_lock lk(flush_guard);
        for (auto& str : free_queue) {
            staging_pool.FreeDeferred(str);
        }
        free_queue.clear();
        download_buffers.emplace_back(staging_ref);
        pending_flush_sets.emplace_back(std::move(pending_flush_queries));
    }

    void InvalidateStaging(const StagingBufferRef& ref) {
        staging_pool.Invalidate(ref);
    }

    void PopUnsyncedQueries() override {
        StagingBufferRef staging_ref;
        std::vector<size_t> flushed_queries;
        {
            std::scoped_lock lk(flush_guard);
            staging_ref = download_buffers.front();
            flushed_queries = std::move(pending_flush_sets.front());
            download_buffers.pop_front();
            pending_flush_sets.pop_front();
        }

        // Pop is invoked after the query fence completes.
        const auto download_span = VideoCommon::ReadDownload(*this, staging_ref, [] {});
        size_t offset_base = staging_ref.offset;
        for (auto q : flushed_queries) {
            auto* query = GetQuery(q);
            u32 result = 0;
            std::memcpy(&result, download_span.data() + offset_base, sizeof(u32));
            query->value = static_cast<u64>(result);
            query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            offset_base += TFBQueryBank::QUERY_SIZE;
        }

        {
            std::scoped_lock lk(flush_guard);
            free_queue.emplace_back(staging_ref);
        }
    }

private:
    void FlushBeginTFB() {
        if (!device.IsExtTransformFeedbackSupported()) [[unlikely]] {
            return;
        }
        if (has_flushed_end_pending) [[unlikely]] {
            return;
        }
        has_flushed_end_pending = true;
        // Refresh buffers state before beginning transform feedback so counters are up-to-date
        UpdateBuffers();
        if (!has_started || buffers_count == 0) {
            // No counter buffers available: begin without counters
            scheduler.Record([](vk::CommandBuffer cmdbuf) {
                cmdbuf.BeginTransformFeedbackEXT(0, 0, nullptr, nullptr);
            });
            return;
        }
        static constexpr VkMemoryBarrier COUNTER_RESUME_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT,
            .dstAccessMask = VK_ACCESS_TRANSFORM_FEEDBACK_COUNTER_READ_BIT_EXT,
        };
        scheduler.Record([this, total = static_cast<u32>(buffers_count)](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT,
                                   VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT, 0,
                                   COUNTER_RESUME_BARRIER);
            cmdbuf.BeginTransformFeedbackEXT(0, total, counter_buffers.data(), offsets.data());
        });
    }

    void FlushEndTFB() {
        if (!device.IsExtTransformFeedbackSupported()) [[unlikely]] {
            return;
        }
        if (!has_flushed_end_pending) [[unlikely]] {
            UNREACHABLE();
            return;
        }
        has_flushed_end_pending = false;

        if (buffers_count == 0) {
            LOG_DEBUG(Render_Vulkan, "EndTransformFeedbackEXT called with no counters (buffers_count=0)");
            scheduler.Record([](vk::CommandBuffer cmdbuf) {
                cmdbuf.EndTransformFeedbackEXT(0, 0, nullptr, nullptr);
            });
        } else {
            LOG_DEBUG(Render_Vulkan, "EndTransformFeedbackEXT called with counters (buffers_count={})", buffers_count);
            scheduler.Record([this,
                              total = static_cast<u32>(buffers_count)](vk::CommandBuffer cmdbuf) {
                cmdbuf.EndTransformFeedbackEXT(0, total, counter_buffers.data(), offsets.data());
            });
        }
    }

    void UpdateBuffers() {
        last_queries.fill(0);
        last_queries_stride.fill(1);
        stream_to_slot.fill(INVALID_SLOT);
        streams_mask = 0; // reset previously recorded streams
        runtime.View3DRegs([this](Maxwell3D& maxwell3d) {
            buffers_count = 0;
            out_topology = maxwell3d.draw_manager.draw_state.topology;
            patch_vertices = (std::max)(maxwell3d.regs.patch_vertices, 1U);
            if (out_topology == Maxwell3D::Regs::PrimitiveTopology::Patches) {
                switch (maxwell3d.regs.tessellation.params.output_primitives.Value()) {
                case Maxwell3D::Regs::Tessellation::OutputPrimitives::Points:
                    out_topology = Maxwell3D::Regs::PrimitiveTopology::Points;
                    break;
                case Maxwell3D::Regs::Tessellation::OutputPrimitives::Lines:
                    out_topology = Maxwell3D::Regs::PrimitiveTopology::LineStrip;
                    break;
                case Maxwell3D::Regs::Tessellation::OutputPrimitives::Triangles_CW:
                case Maxwell3D::Regs::Tessellation::OutputPrimitives::Triangles_CCW:
                    out_topology = Maxwell3D::Regs::PrimitiveTopology::TriangleStrip;
                    break;
                }
            }
            for (size_t i = 0; i < Maxwell3D::Regs::NumTransformFeedbackBuffers; i++) {
                const auto& tf = maxwell3d.regs.transform_feedback;
                if (tf.buffers[i].enable == 0) {
                    continue;
                }
                buffers_count = std::max<size_t>(buffers_count, i + 1);
                const size_t stream = tf.controls[i].stream;
                if (stream >= last_queries_stride.size()) {
                    LOG_WARNING(Render_Vulkan, "TransformFeedback stream {} out of range", stream);
                    continue;
                }
                if ((streams_mask & (1ULL << stream)) != 0) {
                    continue;
                }
                last_queries_stride[stream] = tf.controls[i].stride;
                stream_to_slot[stream] = i;
                streams_mask |= 1ULL << stream;
            }
        });
    }

    std::pair<size_t, size_t> ProduceCounterBuffer(size_t slot_index) {
        if (current_bank == nullptr || current_bank->IsClosed()) {
            current_bank_id =
                bank_pool.ReserveBank([this](std::deque<TFBQueryBank>& queue, size_t index) {
                    queue.emplace_back(scheduler, memory_allocator, index);
                });
            current_bank = &bank_pool.GetBank(current_bank_id);
        }
        auto [dont_care, other] = current_bank->Reserve();
        const size_t slot = other; // workaround to compile bug.
        current_bank->AddReference();

        static constexpr VkMemoryBarrier READ_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        };
        static constexpr VkMemoryBarrier WRITE_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT,
        };
        scheduler.RequestOutsideRenderPassOperationContext();
        scheduler.Record([dst_buffer = current_bank->GetBuffer(),
                          src_buffer = counter_buffers[slot_index],
                          src_offset = offsets[slot_index],
                          slot](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT,
                                   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, READ_BARRIER);
            std::array<VkBufferCopy, 1> copy{VkBufferCopy{
                .srcOffset = src_offset,
                .dstOffset = slot * TFBQueryBank::QUERY_SIZE,
                .size = TFBQueryBank::QUERY_SIZE,
            }};
            cmdbuf.CopyBuffer(src_buffer, dst_buffer, copy);
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, WRITE_BARRIER);
        });
        return {current_bank_id, slot};
    }

    friend class PrimitivesSucceededStreamer;

    static constexpr size_t NUM_STREAMS = 4;
    static constexpr size_t INVALID_SLOT = NUM_STREAMS;

    QueryCacheRuntime& runtime;
    const Device& device;
    Scheduler& scheduler;
    const MemoryAllocator& memory_allocator;
    StagingBufferPool& staging_pool;
    VideoCommon::BankPool<TFBQueryBank> bank_pool;
    size_t current_bank_id;
    TFBQueryBank* current_bank;
    vk::Buffer counters_buffer;

    // syncing queue
    std::vector<size_t> pending_sync;

    // flush levels
    std::vector<size_t> pending_flush_queries;
    std::deque<StagingBufferRef> download_buffers;
    std::deque<std::vector<size_t>> pending_flush_sets;
    std::vector<StagingBufferRef> free_queue;
    std::mutex flush_guard;

    // state machine
    bool has_started{};
    bool has_flushed_end_pending{};
    size_t buffers_count{};
    std::array<VkBuffer, NUM_STREAMS> counter_buffers{};
    std::array<VkDeviceSize, NUM_STREAMS> offsets{};
    std::array<DAddr, NUM_STREAMS> last_queries;
    std::array<size_t, NUM_STREAMS> last_queries_stride;
    std::array<size_t, NUM_STREAMS> stream_to_slot;
    Maxwell3D::Regs::PrimitiveTopology out_topology;
    u32 patch_vertices{1};
    u64 streams_mask;
};

class PrimitivesQueryBase : public VideoCommon::QueryBase {
public:
    // Default constructor
    PrimitivesQueryBase()
        : VideoCommon::QueryBase(0, VideoCommon::QueryFlagBits::IsHostManaged, 0) {}

    // Parameterized constructor
    PrimitivesQueryBase(bool has_timestamp, DAddr address)
        : VideoCommon::QueryBase(address, VideoCommon::QueryFlagBits::IsHostManaged, 0) {
        if (has_timestamp) {
            flags |= VideoCommon::QueryFlagBits::HasTimestamp;
        }
    }

    u64 stride{};
    DAddr dependant_address{};
    Maxwell3D::Regs::PrimitiveTopology topology{Maxwell3D::Regs::PrimitiveTopology::Points};
    u32 patch_vertices{1};
    size_t dependant_index{};
    bool dependant_manage{};
};

class PrimitivesSucceededStreamer : public VideoCommon::SimpleStreamer<PrimitivesQueryBase> {
public:
    explicit PrimitivesSucceededStreamer(size_t id_, QueryCacheRuntime& runtime_,
                                         TFBCounterStreamer& tfb_streamer_,
                                         Tegra::MaxwellDeviceMemoryManager& device_memory_)
        : VideoCommon::SimpleStreamer<PrimitivesQueryBase>(id_), runtime{runtime_},
          tfb_streamer{tfb_streamer_}, device_memory{device_memory_} {
        MakeDependent(&tfb_streamer);
    }

    ~PrimitivesSucceededStreamer() = default;

    void ResetCounter() override {
        tfb_streamer.ResetCounter();
    }

    size_t WriteCounter(DAddr address, bool has_timestamp, u32 value,
                        std::optional<u32> subreport_) override {
        auto index = BuildQuery();
        auto* new_query = GetQuery(index);
        new_query->guest_address = address;
        new_query->value = 0;
        if (has_timestamp) {
            new_query->flags |= VideoCommon::QueryFlagBits::HasTimestamp;
        }
        if (!subreport_) {
            new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            return index;
        }
        const size_t subreport = static_cast<size_t>(*subreport_);
        auto dependant_address_opt = tfb_streamer.GetLastQueryStream(subreport);
        bool must_manage_dependance = false;
        new_query->topology = tfb_streamer.GetOutputTopology();
        new_query->patch_vertices = tfb_streamer.GetPatchVertices();
        if (dependant_address_opt) {
            auto [dep_address, stride] = *dependant_address_opt;
            new_query->dependant_address = dep_address;
            new_query->stride = stride;
        } else {
            new_query->dependant_index =
                tfb_streamer.WriteCounter(address, has_timestamp, value, subreport_);
            auto* dependant_query = tfb_streamer.GetQuery(new_query->dependant_index);
            dependant_query->flags |= VideoCommon::QueryFlagBits::IsInvalidated;
            must_manage_dependance = true;
            if (True(dependant_query->flags & VideoCommon::QueryFlagBits::IsFinalValueSynced)) {
                new_query->value = 0;
                new_query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
                if (must_manage_dependance) {
                    tfb_streamer.Free(new_query->dependant_index);
                }
                return index;
            }
            new_query->stride = 1;
            runtime.View3DRegs([new_query, subreport](Maxwell3D& maxwell3d) {
                new_query->patch_vertices = (std::max)(maxwell3d.regs.patch_vertices, 1U);
                for (size_t i = 0; i < Maxwell3D::Regs::NumTransformFeedbackBuffers; i++) {
                    const auto& tf = maxwell3d.regs.transform_feedback;
                    if (tf.buffers[i].enable == 0) {
                        continue;
                    }
                    if (tf.controls[i].stream != subreport) {
                        continue;
                    }
                    new_query->stride = tf.controls[i].stride;
                    break;
                }
            });
        }

        new_query->dependant_manage = must_manage_dependance;
        pending_flush_queries.push_back(index);
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::QueryPrimitives); // EDEN_LOT_CENSUS (SB1)
        return index;
    }

    bool HasUnsyncedQueries() const override {
        return !pending_flush_queries.empty();
    }

    void PushUnsyncedQueries() override {
        VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::QueryPrimitives, !pending_flush_queries.empty()); // EDEN_LOT_CENSUS (SB1)
        std::scoped_lock lk(flush_guard);
        pending_flush_sets.emplace_back(std::move(pending_flush_queries));
        pending_flush_queries.clear();
    }

    void PopUnsyncedQueries() override {
        std::vector<size_t> flushed_queries;
        {
            std::scoped_lock lk(flush_guard);
            flushed_queries = std::move(pending_flush_sets.front());
            pending_flush_sets.pop_front();
        }

        for (auto q : flushed_queries) {
            auto* query = GetQuery(q);
            if (True(query->flags & VideoCommon::QueryFlagBits::IsFinalValueSynced)) {
                continue;
            }

            query->flags |= VideoCommon::QueryFlagBits::IsFinalValueSynced;
            u64 num_vertices = 0;
            // Protect against stride == 0 (avoid divide-by-zero). Use fallback stride=1 and warn.
            u64 safe_stride = query->stride == 0 ? 1 : query->stride;
            if (query->stride == 0) {
                LOG_WARNING(Render_Vulkan, "TransformFeedback query has stride 0; using 1 to avoid div-by-zero (addr={:#x})", query->dependant_address);
            }
            if (query->dependant_manage) {
                auto* dependant_query = tfb_streamer.GetQuery(query->dependant_index);
                num_vertices = dependant_query->value / safe_stride;
                tfb_streamer.Free(query->dependant_index);
            } else {
                u8* pointer = device_memory.GetPointer<u8>(query->dependant_address);
                if (pointer != nullptr) {
                    u32 result;
                    std::memcpy(&result, pointer, sizeof(u32));
                    num_vertices = static_cast<u64>(result) / safe_stride;
                }
            }
            query->value = [&]() -> u64 {
                const auto saturating_subtract = [](u64 value, u64 amount) {
                    return value > amount ? value - amount : 0;
                };
                switch (query->topology) {
                case Maxwell3D::Regs::PrimitiveTopology::Points:
                    return num_vertices;
                case Maxwell3D::Regs::PrimitiveTopology::Lines:
                    return num_vertices / 2;
                case Maxwell3D::Regs::PrimitiveTopology::LineLoop:
                    return num_vertices > 1 ? num_vertices : 0;
                case Maxwell3D::Regs::PrimitiveTopology::LineStrip:
                    return saturating_subtract(num_vertices, 1);
                case Maxwell3D::Regs::PrimitiveTopology::LinesAdjacency:
                    return num_vertices / 4;
                case Maxwell3D::Regs::PrimitiveTopology::LineStripAdjacency:
                    return saturating_subtract(num_vertices, 3);
                case Maxwell3D::Regs::PrimitiveTopology::Triangles:
                    return num_vertices / 3;
                case Maxwell3D::Regs::PrimitiveTopology::TrianglesAdjacency:
                    return num_vertices / 6;
                case Maxwell3D::Regs::PrimitiveTopology::TriangleFan:
                case Maxwell3D::Regs::PrimitiveTopology::TriangleStrip:
                    return saturating_subtract(num_vertices, 2);
                case Maxwell3D::Regs::PrimitiveTopology::TriangleStripAdjacency:
                    return num_vertices > 4 ? (num_vertices - 4) / 2 : 0;
                case Maxwell3D::Regs::PrimitiveTopology::Quads:
                    return num_vertices / 4;
                case Maxwell3D::Regs::PrimitiveTopology::QuadStrip:
                    return num_vertices > 2 ? (num_vertices - 2) / 2 : 0;
                case Maxwell3D::Regs::PrimitiveTopology::Polygon:
                    return num_vertices >= 3 ? 1U : 0U;
                case Maxwell3D::Regs::PrimitiveTopology::Patches:
                    return num_vertices / std::max<u64>(query->patch_vertices, 1U);
                default:
                    return num_vertices;
                }
            }();
        }
    }

private:
    QueryCacheRuntime& runtime;
    TFBCounterStreamer& tfb_streamer;
    Tegra::MaxwellDeviceMemoryManager& device_memory;

    // syncing queue
    std::vector<size_t> pending_sync;

    // flush levels
    std::vector<size_t> pending_flush_queries;
    std::deque<std::vector<size_t>> pending_flush_sets;
    std::mutex flush_guard;
};

} // namespace

struct QueryCacheRuntimeImpl {
    QueryCacheRuntimeImpl(QueryCacheRuntime& runtime, VideoCore::RasterizerInterface* rasterizer_, Tegra::MaxwellDeviceMemoryManager& device_memory_, Vulkan::BufferCache& buffer_cache_, const Device& device_, const MemoryAllocator& memory_allocator_, Scheduler& scheduler_, StagingBufferPool& staging_pool_, ComputePassDescriptorQueue& compute_pass_descriptor_queue, DescriptorPool& descriptor_pool, TextureCache& texture_cache_)
        : rasterizer{rasterizer_}, device_memory{device_memory_}, buffer_cache{buffer_cache_}
        , device{device_}, memory_allocator{memory_allocator_}, scheduler{scheduler_}
        , staging_pool{staging_pool_}, guest_streamer(0, runtime)
        , sample_streamer(size_t(QueryType::ZPassPixelCount64), runtime, rasterizer, texture_cache_, device, scheduler, memory_allocator, staging_pool, compute_pass_descriptor_queue, descriptor_pool)
        , tfb_streamer(size_t(QueryType::StreamingByteCount), runtime, device, scheduler, memory_allocator, staging_pool)
        , primitives_succeeded_streamer(size_t(QueryType::StreamingPrimitivesSucceeded), runtime, tfb_streamer, device_memory_)
        , primitives_needed_minus_succeeded_streamer(size_t(QueryType::StreamingPrimitivesNeededMinusSucceeded), runtime, 0u)
        , hcr_setup{}, hcr_is_set{}, is_hcr_running{}, maxwell3d{} {

        hcr_setup.sType = VK_STRUCTURE_TYPE_CONDITIONAL_RENDERING_BEGIN_INFO_EXT;
        hcr_setup.pNext = nullptr;
        hcr_setup.flags = 0;

        VkBufferUsageFlags hcr_buffer_usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (device.IsExtConditionalRendering()) {
            conditional_resolve_pass.emplace(device, scheduler, descriptor_pool, compute_pass_descriptor_queue);
            hcr_buffer_usage |= VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT;
        }

        const VkBufferCreateInfo buffer_ci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = sizeof(u32),
            .usage = hcr_buffer_usage,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };
        hcr_resolve_buffer = memory_allocator.CreateBuffer(buffer_ci, MemoryUsage::DeviceLocal);
    }

    VideoCore::RasterizerInterface* rasterizer;
    Tegra::MaxwellDeviceMemoryManager& device_memory;
    Vulkan::BufferCache& buffer_cache;

    const Device& device;
    const MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    StagingBufferPool& staging_pool;

    // Streamers
    VideoCommon::GuestStreamer<QueryCacheParams> guest_streamer;
    SamplesStreamer sample_streamer;
    TFBCounterStreamer tfb_streamer;
    PrimitivesSucceededStreamer primitives_succeeded_streamer;
    VideoCommon::StubStreamer<QueryCacheParams> primitives_needed_minus_succeeded_streamer;
    /// docs/critical-path-study.md 10.129 W1 (wfi_guest_sync=verify), E only: what the guest streamer's SyncWrites wrote
    /// between BeginGuestSyncCapture and EndGuestSyncCapture.
    std::vector<VideoCommon::SyncValuesStruct> guest_sync_capture;

    std::vector<std::pair<DAddr, DAddr>> little_cache;
    std::vector<std::pair<VkBuffer, VkDeviceSize>> buffers_to_upload_to;
    std::vector<size_t> redirect_cache;
    std::vector<std::vector<VkBufferCopy>> copies_setup;

    // Host conditional rendering data
    std::optional<ConditionalRenderingResolvePass> conditional_resolve_pass;
    vk::Buffer hcr_resolve_buffer;
    VkConditionalRenderingBeginInfoEXT hcr_setup;
    VkBuffer hcr_buffer;
    size_t hcr_offset;
    bool hcr_is_set;
    bool is_hcr_running;

    // maxwell3d
    Maxwell3D* maxwell3d;
};

QueryCacheRuntime::QueryCacheRuntime(VideoCore::RasterizerInterface* rasterizer, Tegra::MaxwellDeviceMemoryManager& device_memory_, Vulkan::BufferCache& buffer_cache_, const Device& device_, const MemoryAllocator& memory_allocator_, Scheduler& scheduler_, StagingBufferPool& staging_pool_, ComputePassDescriptorQueue& compute_pass_descriptor_queue, DescriptorPool& descriptor_pool, TextureCache& texture_cache_) {
    impl = std::make_unique<QueryCacheRuntimeImpl>(
        *this, rasterizer, device_memory_, buffer_cache_, device_, memory_allocator_, scheduler_,
        staging_pool_, compute_pass_descriptor_queue, descriptor_pool, texture_cache_);
}

VideoCommon::RenderView::SamplesPressure QueryCacheRuntime::SamplesPressure(bool with_regions) {
    return impl->sample_streamer.Pressure(with_regions);
}

void QueryCacheRuntime::FillSamplesPressure(VideoCommon::RenderView::SamplesPressure& out, bool with_regions) {
    impl->sample_streamer.FillPressure(out, with_regions);
}

std::uint64_t QueryCacheRuntime::UnbudgetedLedgerMutations() const {
    return impl->sample_streamer.UnbudgetedLedgerMutations();
}

bool QueryCacheRuntime::SamplesDiagnoseValues() const noexcept {
    return impl->sample_streamer.DiagnoseValues();
}

void QueryCacheRuntime::SetNextOcclFlagDraw(bool is_flag) {
    impl->sample_streamer.SetNextFlagDraw(is_flag);
}

u64 QueryCacheRuntime::OcclFlagAddress() const noexcept {
    return impl->sample_streamer.OcclFlagAddress();
}

u64 QueryCacheRuntime::OcclFlagSinkAddress() const noexcept {
    return impl->sample_streamer.OcclFlagSinkAddress();
}

bool QueryCacheRuntime::IsOcclHwQueryActive() const noexcept {
    return impl->sample_streamer.IsHwQueryActive();
}

bool QueryCacheRuntime::IsOcclVerifyMode() const noexcept {
    return impl->sample_streamer.IsVerifyMode();
}

bool QueryCacheRuntime::CanDeferVerifyBeginQuery() const noexcept {
    return impl->sample_streamer.CanDeferVerifyBeginQuery();
}

void QueryCacheRuntime::DeferNextVerifyBeginQuery() noexcept {
    impl->sample_streamer.DeferNextVerifyBeginQuery();
}

std::pair<VkQueryPool, u32> QueryCacheRuntime::TakeDeferredVerifyBeginQuery() noexcept {
    return impl->sample_streamer.TakeDeferredVerifyBeginQuery();
}

bool QueryCacheRuntime::SamplesCpuOnly() const noexcept {
    return impl->sample_streamer.CpuOnly();
}

bool QueryCacheRuntime::CounterStreamersHavePendingSync() const {
    return impl->tfb_streamer.HasPendingSync() || impl->primitives_succeeded_streamer.HasPendingSync() ||
           impl->primitives_needed_minus_succeeded_streamer.HasPendingSync();
}

bool QueryCacheRuntime::GuestStreamerHasPendingSync() const {
    return impl->guest_streamer.HasPendingSync();
}

namespace {
VideoCommon::RenderView::WfiGuestValue ToWfiGuestValue(const VideoCommon::SyncValuesStruct& value) {
    return {static_cast<std::uint64_t>(value.address), value.value, value.size};
}
} // Anonymous namespace

void QueryCacheRuntime::PeekGuestSync(std::vector<VideoCommon::RenderView::WfiGuestValue>& values,
                                      std::vector<std::size_t>& ids) const {
    impl->guest_streamer.PeekPendingSync([&](std::size_t id, const VideoCommon::SyncValuesStruct& value) {
        ids.push_back(id);
        values.push_back(ToWfiGuestValue(value));
    });
}

void QueryCacheRuntime::TakeGuestSync(std::vector<VideoCommon::RenderView::WfiGuestValue>& values) {
    impl->guest_streamer.TakePendingSync(
        [&](const VideoCommon::SyncValuesStruct& value) { values.push_back(ToWfiGuestValue(value)); });
}

bool QueryCacheRuntime::GuestQueryStillSyncs(std::size_t query_id) const {
    return impl->guest_streamer.StillSyncs(query_id);
}

void QueryCacheRuntime::BeginGuestSyncCapture() {
    impl->guest_sync_capture.clear();
    impl->guest_streamer.SetSyncCapture(&impl->guest_sync_capture);
}

void QueryCacheRuntime::EndGuestSyncCapture(std::vector<VideoCommon::RenderView::WfiGuestValue>& written) {
    impl->guest_streamer.SetSyncCapture(nullptr);
    for (const auto& value : impl->guest_sync_capture) {
        written.push_back(ToWfiGuestValue(value));
    }
    impl->guest_sync_capture.clear();
}

void QueryCacheRuntime::NotifyWFISamplesOnly(std::span<const WfiSyncTarget> targets,
                                             std::span<const VideoCommon::RenderView::WfiGuestValue> guest_values) {
    auto& samples = impl->sample_streamer;
    const bool samples_pending = samples.HasPendingSync();
    if (!samples_pending && guest_values.empty()) {
        return;
    }
    t_wfi_sync_targets = &targets;
    SCOPE_EXIT { t_wfi_sync_targets = nullptr; };
    if (samples_pending) {
        samples.PresyncWrites();
    }
    Barriers(true);
    if (!guest_values.empty()) {
        // docs/critical-path-study.md 10.129 W1: the guest streamer's values E took for this packet, in NotifyWFI's order
        // (the guest streamer, id 0, synchronizes before the samples one). As SyncValues does for them on E: the values go
        // into a staging buffer and RecordQueryValueCopies copies them into the destinations; here the destinations are
        // the targets E obtained (their pages hold every value: E noted them before obtaining), not ObtainCPUBuffer,
        // which the render thread may not call. The staging buffer is the pool's, requested here: the pool takes its
        // mutex on the render thread and stamps the entry with this tick, so it is reused only once the GPU finished the
        // copy recorded below in the same tick.
        std::size_t total_size = 0;
        for (const auto& value : guest_values) {
            total_size += value.size;
        }
        const StagingBufferRef ref = impl->staging_pool.Request(total_size, MemoryUsage::Upload);
        std::vector<std::pair<VkBuffer, VkDeviceSize>> destinations;
        std::vector<std::vector<VkBufferCopy>> copies;
        const WfiSyncTarget* previous = nullptr;
        std::size_t accumulated = 0;
        for (const auto& value : guest_values) {
            const auto* target = VideoCommon::RenderView::FindWfiSyncTarget(targets, value.address, value.size);
            if (target == nullptr) {
                VideoCommon::RenderThread::PublishFatalHalt();
                ReportMissingWfiTarget(value.address, value.size);
                VideoCommon::RenderThread::ThrowIfFatalHalt();
            }
            if (target != previous) {
                destinations.emplace_back(target->handle, target->offset);
                copies.emplace_back();
                previous = target;
            }
            copies.back().push_back({
                .srcOffset = ref.offset + accumulated,
                .dstOffset = target->offset + value.address - target->first,
                .size = value.size,
            });
            std::memcpy(ref.mapped_span.data() + accumulated, &value.value, value.size);
            accumulated += value.size;
        }
        impl->scheduler.RequestOutsideRenderPassOperationContext();
        impl->scheduler.Record([src_buffer = ref.buffer, destinations = std::move(destinations),
                                copies = std::move(copies)](vk::CommandBuffer cmdbuf) {
            RecordQueryValueCopies(cmdbuf, src_buffer, destinations, copies);
        });
    }
    if (samples_pending) {
        samples.SyncWrites();
    }
    Barriers(false);
}

void QueryCacheRuntime::Bind3DEngine(Maxwell3D* maxwell3d) {
    impl->maxwell3d = maxwell3d;
}

template <typename Func>
void QueryCacheRuntime::View3DRegs(Func&& func) {
    if (impl->maxwell3d) {
        func(*impl->maxwell3d);
    }
}

void QueryCacheRuntime::EndHostConditionalRendering() {
    PauseHostConditionalRendering();
    impl->hcr_is_set = false;
    impl->is_hcr_running = false;
    impl->hcr_buffer = VkBuffer{};
    impl->hcr_offset = 0;
}

void QueryCacheRuntime::PauseHostConditionalRendering() {
    if (!impl->hcr_is_set) {
        return;
    }
    if (impl->is_hcr_running) {
        impl->scheduler.Record(
            [](vk::CommandBuffer cmdbuf) { cmdbuf.EndConditionalRenderingEXT(); });
    }
    impl->is_hcr_running = false;
}

void QueryCacheRuntime::ResumeHostConditionalRendering() {
    if (!impl->hcr_is_set) {
        return;
    }
    if (!impl->is_hcr_running) {
        impl->scheduler.Record([hcr_setup = impl->hcr_setup](vk::CommandBuffer cmdbuf) {
            cmdbuf.BeginConditionalRenderingEXT(hcr_setup);
        });
    }
    impl->is_hcr_running = true;
}

void QueryCacheRuntime::HostConditionalRenderingCompareValueImpl(VideoCommon::LookupData object,
                                                                 bool is_equal) {
    {
        std::scoped_lock lk(impl->buffer_cache.mutex);
        static constexpr auto sync_info = VideoCommon::ObtainBufferSynchronize::FullSynchronize;
        const auto post_op = VideoCommon::ObtainBufferOperation::DoNothing;
        const auto [buffer, offset] =
            impl->buffer_cache.ObtainCPUBuffer(object.address, 8, sync_info, post_op);
        impl->hcr_buffer = buffer->Handle();
        impl->hcr_offset = offset;
    }
    if (impl->hcr_is_set) {
        if (impl->hcr_setup.buffer == impl->hcr_buffer &&
            impl->hcr_setup.offset == impl->hcr_offset) {
            return;
        }
    }
    bool was_running = impl->is_hcr_running;
    if (was_running) {
        PauseHostConditionalRendering();
    }
    impl->hcr_setup.buffer = impl->hcr_buffer;
    impl->hcr_setup.offset = impl->hcr_offset;
    impl->hcr_setup.flags = is_equal ? VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT : 0;
    impl->hcr_is_set = true;
    impl->is_hcr_running = false;
    if (was_running) {
        ResumeHostConditionalRendering();
    }
}

void QueryCacheRuntime::HostConditionalRenderingCompareBCImpl(DAddr address, bool is_equal,
                                                              bool compare_to_zero) {
    VkBuffer to_resolve;
    u32 to_resolve_offset;
    const u32 resolve_size = compare_to_zero ? 8 : 24;
    {
        std::scoped_lock lk(impl->buffer_cache.mutex);
        const auto sync_info = VideoCommon::ObtainBufferSynchronize::FullSynchronize;
        const auto post_op = VideoCommon::ObtainBufferOperation::DoNothing;
        const auto [buffer, offset] =
            impl->buffer_cache.ObtainCPUBuffer(address, resolve_size, sync_info, post_op);
        to_resolve = buffer->Handle();
        to_resolve_offset = static_cast<u32>(offset);
    }
    bool was_running = impl->is_hcr_running;
    if (was_running) {
        PauseHostConditionalRendering();
    }
    impl->conditional_resolve_pass->Resolve(*impl->hcr_resolve_buffer, to_resolve,
                                            to_resolve_offset, compare_to_zero);
    impl->hcr_setup.buffer = *impl->hcr_resolve_buffer;
    impl->hcr_setup.offset = 0;
    impl->hcr_setup.flags = is_equal ? 0 : VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT;
    impl->hcr_is_set = true;
    impl->is_hcr_running = false;
    if (was_running) {
        ResumeHostConditionalRendering();
    }
}

bool QueryCacheRuntime::HostConditionalRenderingCompareValue(VideoCommon::LookupData object_1,
                                                             [[maybe_unused]] bool qc_dirty) {
    const auto driver = impl->device.GetDriverID();
    if (driver == VK_DRIVER_ID_QUALCOMM_PROPRIETARY || driver == VK_DRIVER_ID_ARM_PROPRIETARY ||
        driver == VK_DRIVER_ID_MESA_TURNIP) {
        EndHostConditionalRendering();
        return false; // Exact CPU fallback; the synchronized snapshot is uploaded by NotifyWFI.
    }
    if (!impl->device.IsExtConditionalRendering()) {
        return false;
    }
    HostConditionalRenderingCompareBCImpl(object_1.address, true, true);
    return true;
}

bool QueryCacheRuntime::HostConditionalRenderingCompareValues(VideoCommon::LookupData object_1,
                                                              VideoCommon::LookupData object_2,
                                                              bool qc_dirty, bool equal_check) {
    const auto driver = impl->device.GetDriverID();
    if (driver == VK_DRIVER_ID_QUALCOMM_PROPRIETARY || driver == VK_DRIVER_ID_ARM_PROPRIETARY ||
        driver == VK_DRIVER_ID_MESA_TURNIP) {
        EndHostConditionalRendering();
        return false; // Exact CPU fallback; the synchronized snapshot is uploaded by NotifyWFI.
    }
    if (!impl->device.IsExtConditionalRendering()) {
        return false;
    }

    const auto check_in_bc = [&](DAddr address) {
        return impl->buffer_cache.IsRegionGpuModified(address, 8);
    };
    const auto check_value = [&](DAddr address) {
        u8* ptr = impl->device_memory.GetPointer<u8>(address);
        u64 value{};
        if (ptr != nullptr) {
            std::memcpy(&value, ptr, sizeof(value));
        }
        return value == 0;
    };
    std::array<VideoCommon::LookupData*, 2> objects{&object_1, &object_2};
    std::array<bool, 2> is_in_bc{};
    std::array<bool, 2> is_in_qc{};
    std::array<bool, 2> is_in_ac{};
    std::array<bool, 2> is_null{};
    {
        std::scoped_lock lk(impl->buffer_cache.mutex);
        for (size_t i = 0; i < 2; i++) {
            is_in_qc[i] = objects[i]->found_query != nullptr;
            is_in_bc[i] = !is_in_qc[i] && check_in_bc(objects[i]->address);
            is_in_ac[i] = is_in_qc[i] || is_in_bc[i];
        }
    }

    if (!is_in_ac[0] && !is_in_ac[1]) {
        EndHostConditionalRendering();
        return false;
    }

    if (!qc_dirty && !is_in_bc[0] && !is_in_bc[1]) {
        EndHostConditionalRendering();
        return false;
    }

    auto driver_id = impl->device.GetDriverID();
    const bool is_gpu_high = Settings::IsGPULevelHigh();

    if (!is_gpu_high && driver_id == VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS) {
        EndHostConditionalRendering();
        return true;
    }

    for (size_t i = 0; i < 2; i++) {
        is_null[i] = !is_in_ac[i] && check_value(objects[i]->address);
    }

    for (size_t i = 0; i < 2; i++) {
        if (is_null[i]) {
            size_t j = (i + 1) % 2;
            HostConditionalRenderingCompareValueImpl(*objects[j], equal_check);
            return true;
        }
    }

    if (!is_gpu_high) {
        EndHostConditionalRendering();
        return true;
    }

    if (!is_in_bc[0] && !is_in_bc[1]) {
        EndHostConditionalRendering();
        return true;
    }
    HostConditionalRenderingCompareBCImpl(object_1.address, equal_check);
    return true;
}

QueryCacheRuntime::~QueryCacheRuntime() = default;

VideoCommon::StreamerInterface* QueryCacheRuntime::GetStreamerInterface(QueryType query_type) {
    switch (query_type) {
    case QueryType::Payload:
        return &impl->guest_streamer;
    case QueryType::ZPassPixelCount64:
        return &impl->sample_streamer;
    case QueryType::StreamingByteCount:
        return &impl->tfb_streamer;
    case QueryType::StreamingPrimitivesNeeded:
    case QueryType::VtgPrimitivesOut:
    case QueryType::StreamingPrimitivesSucceeded:
        return &impl->primitives_succeeded_streamer;
    case QueryType::StreamingPrimitivesNeededMinusSucceeded:
        return &impl->primitives_needed_minus_succeeded_streamer;
    default:
        return nullptr;
    }
}

void QueryCacheRuntime::Barriers(bool is_prebarrier) {
    static constexpr VkMemoryBarrier READ_BARRIER{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
    };
    static constexpr VkMemoryBarrier WRITE_BARRIER{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
    };
    impl->scheduler.RequestOutsideRenderPassOperationContext();
    if (is_prebarrier) {
        impl->scheduler.Record([](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER,
                                   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, READ_BARRIER);
        });
    } else {
        impl->scheduler.Record([](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER_HOST, 0, WRITE_BARRIER);
        });
    }
}

template <typename SyncValuesType>
void QueryCacheRuntime::SyncValues(std::span<SyncValuesType> values, VkBuffer base_src_buffer) {
    if (values.size() == 0) {
        return;
    }
    if constexpr (!SyncValuesType::GeneratesBaseBuffer) {
        if (t_wfi_sync_targets) {
            // SamplesStreamer validated all writes before marking them host-synced.
            std::vector<std::pair<VkBuffer, VkDeviceSize>> destinations;
            std::vector<std::vector<VkBufferCopy>> copies;
            const WfiSyncTarget* previous = nullptr;
            for (const auto& value : values) {
                const auto* target = VideoCommon::RenderView::FindWfiSyncTarget(
                    *t_wfi_sync_targets, value.address, value.size);
                if (target == nullptr) {
                    VideoCommon::RenderThread::PublishFatalHalt();
                    ReportMissingWfiTarget(value.address, value.size);
                    VideoCommon::RenderThread::ThrowIfFatalHalt();
                }
                if (target != previous) {
                    destinations.emplace_back(target->handle, target->offset);
                    copies.emplace_back();
                    previous = target;
                }
                copies.back().push_back({
                    .srcOffset = value.offset,
                    .dstOffset = target->offset + value.address - target->first,
                    .size = value.size,
                });
            }
            impl->scheduler.RequestOutsideRenderPassOperationContext();
            impl->scheduler.Record([base_src_buffer, destinations = std::move(destinations),
                                    copies = std::move(copies)](vk::CommandBuffer cmdbuf) {
                RecordQueryValueCopies(cmdbuf, base_src_buffer, destinations, copies);
            });
            return;
        }
    }
    impl->redirect_cache.clear();
    impl->little_cache.clear();
    size_t total_size = 0;
    for (auto& sync_val : values) {
        total_size += sync_val.size;
        bool found = false;
        DAddr base = Common::AlignDown(sync_val.address, Core::DEVICE_PAGESIZE);
        DAddr base_end = base + Core::DEVICE_PAGESIZE;
        for (size_t i = 0; i < impl->little_cache.size(); i++) {
            const auto set_found = [&] {
                impl->redirect_cache.push_back(i);
                found = true;
            };
            auto& loc = impl->little_cache[i];
            if (base < loc.second && loc.first < base_end) {
                set_found();
                break;
            }
            if (loc.first == base_end) {
                loc.first = base;
                set_found();
                break;
            }
            if (loc.second == base) {
                loc.second = base_end;
                set_found();
                break;
            }
        }
        if (!found) {
            impl->redirect_cache.push_back(impl->little_cache.size());
            impl->little_cache.emplace_back(base, base_end);
        }
    }

    // Vulkan part.
    std::scoped_lock lk(impl->buffer_cache.mutex);
    impl->buffer_cache.BufferOperations([&] {
        impl->buffers_to_upload_to.clear();
        for (auto& pair : impl->little_cache) {
            static constexpr auto sync_info = VideoCommon::ObtainBufferSynchronize::FullSynchronize;
            const auto post_op = VideoCommon::ObtainBufferOperation::DoNothing;
            const auto [buffer, offset] = impl->buffer_cache.ObtainCPUBuffer(
                pair.first, static_cast<u32>(pair.second - pair.first), sync_info, post_op);
            impl->buffers_to_upload_to.emplace_back(buffer->Handle(), offset);
        }
    });

    VkBuffer src_buffer;
    [[maybe_unused]] StagingBufferRef ref;
    impl->copies_setup.clear();
    impl->copies_setup.resize(impl->little_cache.size());
    if constexpr (SyncValuesType::GeneratesBaseBuffer) {
        ref = impl->staging_pool.Request(total_size, MemoryUsage::Upload);
        size_t current_offset = ref.offset;
        size_t accumulated_size = 0;
        for (size_t i = 0; i < values.size(); i++) {
            size_t which_copy = impl->redirect_cache[i];
            impl->copies_setup[which_copy].emplace_back(VkBufferCopy{
                .srcOffset = current_offset + accumulated_size,
                .dstOffset = impl->buffers_to_upload_to[which_copy].second + values[i].address -
                             impl->little_cache[which_copy].first,
                .size = values[i].size,
            });
            std::memcpy(ref.mapped_span.data() + accumulated_size, &values[i].value,
                        values[i].size);
            accumulated_size += values[i].size;
        }
        src_buffer = ref.buffer;
    } else {
        for (size_t i = 0; i < values.size(); i++) {
            size_t which_copy = impl->redirect_cache[i];
            impl->copies_setup[which_copy].emplace_back(VkBufferCopy{
                .srcOffset = values[i].offset,
                .dstOffset = impl->buffers_to_upload_to[which_copy].second + values[i].address -
                             impl->little_cache[which_copy].first,
                .size = values[i].size,
            });
        }
        src_buffer = base_src_buffer;
    }

    impl->scheduler.RequestOutsideRenderPassOperationContext();
    impl->scheduler.Record([src_buffer, dst_buffers = std::move(impl->buffers_to_upload_to), vk_copies = std::move(impl->copies_setup)](vk::CommandBuffer cmdbuf) {
        // A transfer-write to transfer-write barrier before every copy command (7.5-B9, query_value_copy.h).
        RecordQueryValueCopies(cmdbuf, src_buffer, dst_buffers, vk_copies);
    });
}

} // namespace Vulkan

namespace VideoCommon {

template class QueryCacheBase<Vulkan::QueryCacheParams>;

} // namespace VideoCommon
