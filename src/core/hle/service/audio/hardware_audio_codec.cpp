// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from zortos293/lichii e30c43d (same path), the Switch 2 hardware audio codec behind hwopus command 100.

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <vector>

#include "common/logging.h"
#include "core/core.h"
#include "core/hle/kernel/k_auto_object.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_page_group.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_transfer_memory.h"
#include "core/hle/service/audio/errors.h"
#include "core/hle/service/audio/hardware_audio_codec.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/memory.h"

namespace Service::Audio {
namespace {
constexpr u64 Align(u64 value, u64 alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

bool Overlaps(u64 a, u64 a_size, u64 b, u64 b_size) {
    return a <= b ? b - a < a_size : a - b < b_size;
}

void ReplyError(HLERequestContext& ctx, Result result) {
    IPC::ResponseBuilder reply{ctx, 2};
    reply.Push(result);
}
}

bool GuardHardwareAudioCodecRequest(HLERequestContext& ctx, Hwacod::RequestShape shape) {
    u32 scalar_offset{};
    const auto result = Hwacod::ValidateRequest(
        {ctx.CommandBuffer(), IPC::COMMAND_BUFFER_LENGTH}, ctx.GetManager()->IsDomain(), shape,
        scalar_offset);
    if (result.IsFailure() || scalar_offset != ctx.GetDataPayloadOffset() + 2) {
        ReplyError(ctx, result.IsFailure() ? result : ResultInvalidArgument);
        return false;
    }
    u64 address{}, size{};
    if (shape.buffer != Hwacod::InputBuffer::None) {
        const auto& a = ctx.BufferDescriptorA();
        const auto& x = ctx.BufferDescriptorX();
        if (!a.empty() && a[0].Size() != 0) {
            if (!x.empty() && x[0].Size() != 0) {
                ReplyError(ctx, ResultInvalidArgument);
                return false;
            }
            address = a[0].Address();
            size = a[0].Size();
        } else if (!x.empty()) {
            address = x[0].Address();
            size = x[0].Size();
        }
        const bool valid_size = shape.buffer == Hwacod::InputBuffer::Parameter
                                    ? size == 0x120
                                    : size % sizeof(Hwacod::Task) == 0 && size <= 65536 * sizeof(Hwacod::Task);
        if (!valid_size || size > std::numeric_limits<u64>::max() - address ||
            (size && !ctx.GetMemory().IsValidVirtualAddressRange(address, size))) {
            ReplyError(ctx, ResultInvalidArgument);
            return false;
        }
    }
    return true;
}

Result HardwareAudioCodecTags::Acquire(u16& tag) {
    std::scoped_lock lock{mutex};
    for (u32 i = 0; i < 65535; ++i) {
        const u16 candidate = next;
        next = next == 65535 ? 1 : static_cast<u16>(next + 1);
        if (!live[candidate]) {
            live.set(candidate);
            tag = candidate;
            R_SUCCEED();
        }
    }
    R_THROW(ResultOutOfSessions);
}

void HardwareAudioCodecTags::Release(u16 tag) {
    std::scoped_lock lock{mutex};
    live.reset(tag);
}

struct IHardwareAudioCodecManagerSession::Impl {
    Impl(Core::System& system_, std::shared_ptr<HardwareAudioCodecTags> tags_)
        : system{system_}, tags{std::move(tags_)}, transfer{system.Kernel()},
          process{system.Kernel()}, context{system, "hwacod"} {}

    ~Impl() {
        instances.clear();
        context.CloseEvent(event);
        if (locked) {
            const auto result = process->GetPageTable().UnlockForTransferMemory(address, size, *pages);
            if (result.IsFailure()) {
                LOG_ERROR(Service_Audio, "hwacod unlock failed: {:#x}", result.raw);
            }
            pages->Close(system.Kernel());
        }
        if (pages) {
            pages->Finalize();
        }
        if (tag) {
            tags->Release(tag);
        }
    }

    Result Reclaim() {
        R_UNLESS(!faulted, ResultOperationFailed);
        u32 consumer{}, producer{};
        R_UNLESS(process->GetMemory().Read32Acquire(ring + 0x44, consumer) &&
                     process->GetMemory().Read32Acquire(ring + 4, producer), ResultInvalidAddressInfo);
        R_RETURN(batch.Reclaim(consumer, producer));
    }

    Result Fault() {
        faulted = true;
        event->Signal(system.Kernel());
        LOG_ERROR(Service_Audio, "hwacod manager {} lost completion publication", tag);
        R_THROW(ResultOperationFailed);
    }

    Core::System& system;
    std::shared_ptr<HardwareAudioCodecTags> tags;
    Kernel::KScopedAutoObject<Kernel::KTransferMemory> transfer;
    Kernel::KScopedAutoObject<Kernel::KProcess> process;
    KernelHelpers::ServiceContext context;
    Kernel::KEvent* event{};
    std::optional<Kernel::KPageGroup> pages;
    bool locked{}, faulted{};
    u16 tag{};
    u32 logged_batches{}, logged_errors{};
    u64 address{}, size{}, ring{};
    Hwacod::SharedMemoryWire layout{};
    Hwacod::BatchState batch;
    std::vector<std::unique_ptr<AudioCore::OpusDecoder::HostDecoder>> instances;
    std::vector<u8> live;
};

IHardwareAudioCodecManagerSession::IHardwareAudioCodecManagerSession(
    Core::System& system_, std::shared_ptr<HardwareAudioCodecTags> tags)
    : ServiceFramework{system_, "IHardwareAudioCodecManagerSession"},
      impl{std::make_unique<Impl>(system_, std::move(tags))} {
    static const FunctionInfo functions[] = {
        {0, &IHardwareAudioCodecManagerSession::Dispatch, "InitializeInstance"},
        {1, &IHardwareAudioCodecManagerSession::Dispatch, "FinalizeInstance"},
        {10, &IHardwareAudioCodecManagerSession::Dispatch, "Execute"},
    };
    RegisterHandlers(functions);
}

IHardwareAudioCodecManagerSession::~IHardwareAudioCodecManagerSession() = default;

Result IHardwareAudioCodecManagerSession::Initialize(
    const Hwacod::SharedMemoryWire& layout, u64 transfer_size, u64 process_address,
    u64 process_size, u64 properties, Kernel::KTransferMemory* transfer, Kernel::KProcess* process) {
    R_UNLESS(transfer && process && transfer->IsInitialized() && process->IsInitialized() &&
                 !process->IsTerminated(), ResultInvalidHandle);
    R_TRY(Hwacod::ValidateLayout(layout, transfer_size, process_address, process_size, properties));
    R_UNLESS(transfer_size <= transfer->GetSize() &&
                 process->GetPageTable().Contains(process_address, process_size), ResultInvalidAddressInfo);
    R_UNLESS(transfer->GetOwner() != process ||
                 !Overlaps(GetInteger(transfer->GetSourceAddress()), transfer->GetSize(),
                           process_address, process_size), ResultInvalidAddressInfo);
    auto& p = *impl;
    p.transfer.SetObject(transfer);
    p.process.SetObject(process);
    p.address = process_address;
    p.size = process_size;
    p.layout = layout;
    p.pages.emplace(system.Kernel(), process->GetPageTable().GetBlockInfoManager());
    R_TRY(process->GetPageTable().LockForTransferMemory(
        &*p.pages, process_address, process_size, Kernel::KMemoryPermission::UserReadWrite));
    p.locked = true;
    for (u64 current = process_address; current < process_address + process_size;) {
        Kernel::KMemoryInfo info{};
        Kernel::Svc::PageInfo page_info{};
        R_TRY(process->GetPageTable().QueryInfo(&info, &page_info, current));
        R_UNLESS(info.m_state == Kernel::KMemoryState::Normal && info.m_size > 0 &&
                     info.m_address <= current && current - info.m_address < info.m_size &&
                     info.m_size <= std::numeric_limits<u64>::max() - info.m_address,
                 ResultInvalidAddressInfo);
        current = info.m_address + info.m_size;
    }
    R_TRY(p.tags->Acquire(p.tag));
    R_TRY(p.batch.Initialize(layout.io_count, p.tag));
    p.instances.resize(layout.instance_count);
    p.live.resize(layout.instance_count);
    p.event = p.context.CreateEvent("hwacod completion");
    R_UNLESS(p.event, ResultOutOfSessions);
    auto& memory = process->GetMemory();
    p.ring = process_address + layout.completion_offset;
    u32 consumer{};
    R_UNLESS(memory.Read32Acquire(p.ring + 0x44, consumer) && consumer == 0, ResultInvalidArgument);
    const std::array<u8, 64> server_line{};
    R_UNLESS(memory.WriteBlock(p.ring, server_line.data(), server_line.size()), ResultInvalidAddressInfo);
    const Hwacod::Completion empty{};
    for (u32 i = 0; i <= layout.io_count; ++i) {
        R_UNLESS(memory.WriteBlock(p.ring + 0x80 + u64{i} * sizeof(empty), &empty, sizeof(empty)),
                 ResultInvalidAddressInfo);
    }
    LOG_INFO(Service_Audio,
             "hwacod opened tag={} instances={} io={} state_stride={} input_stride={} output_stride={} tmem={} process={}",
             p.tag, layout.instance_count, layout.io_count, layout.instance_stride,
             layout.input_stride, layout.output_stride, transfer_size, process_size);
    R_SUCCEED();
}

u16 IHardwareAudioCodecManagerSession::GetTag() const {
    return impl->tag;
}
Kernel::KReadableEvent* IHardwareAudioCodecManagerSession::GetEvent() {
    return &impl->event->GetReadableEvent();
}

void IHardwareAudioCodecManagerSession::Dispatch(HLERequestContext& ctx) {
    try {
        switch (ctx.GetCommand()) {
        case 0:
            if (GuardHardwareAudioCodecRequest(ctx, {4, 0, Hwacod::InputBuffer::Parameter})) {
                CmifReplyWrap<true, &IHardwareAudioCodecManagerSession::InitializeInstance>(ctx);
            }
            break;
        case 1:
            if (GuardHardwareAudioCodecRequest(ctx, {4, 0, Hwacod::InputBuffer::None})) {
                CmifReplyWrap<true, &IHardwareAudioCodecManagerSession::FinalizeInstance>(ctx);
            }
            break;
        case 10:
            if (GuardHardwareAudioCodecRequest(ctx, {0, 0, Hwacod::InputBuffer::Tasks})) {
                CmifReplyWrap<true, &IHardwareAudioCodecManagerSession::Execute>(ctx);
            }
            break;
        }
    } catch (const std::bad_alloc&) {
        ReplyError(ctx, ResultLibOpusAllocFail);
    }
}

Result IHardwareAudioCodecManagerSession::InitializeInstance(
    u32 id, InBuffer<BufferAttr_HipcPointer> bytes) {
    auto& p = *impl;
    R_UNLESS(!p.faulted, ResultOperationFailed);
    R_UNLESS(id < p.instances.size() && !p.instances[id], ResultInvalidArgument);
    AudioCore::OpusDecoder::CodecConfig config{};
    R_TRY(Hwacod::ParseParameters(bytes, config));
    R_UNLESS(Align(u64{config.frame_samples} * config.channels * sizeof(s16), 64) <= p.layout.output_stride,
             ResultBufferTooSmall);
    auto decoder = std::make_unique<AudioCore::OpusDecoder::HostDecoder>();
    R_TRY(decoder->Initialize(config, p.layout.instance_stride));
    p.instances[id] = std::move(decoder);
    p.live[id] = 1;
    ++p.batch.State().live_instances;
    R_SUCCEED();
}

Result IHardwareAudioCodecManagerSession::FinalizeInstance(u32 id) {
    auto& p = *impl;
    R_TRY(p.Reclaim());
    R_UNLESS(id < p.instances.size() && p.instances[id], ResultInvalidArgument);
    R_UNLESS(!p.batch.HasOutstanding(id), ResultBufferCountReached);
    p.instances[id].reset();
    p.live[id] = 0;
    --p.batch.State().live_instances;
    R_SUCCEED();
}

Result IHardwareAudioCodecManagerSession::Execute(InBuffer<BufferAttr_HipcAutoSelect> bytes) {
    auto& p = *impl;
    R_TRY(p.Reclaim());
    R_UNLESS(bytes.size() % sizeof(Hwacod::Task) == 0 &&
                 bytes.size() / sizeof(Hwacod::Task) <= p.layout.io_count, ResultInvalidArgument);
    std::vector<Hwacod::Task> tasks(bytes.size() / sizeof(Hwacod::Task));
    if (!bytes.empty()) {
        std::memcpy(tasks.data(), bytes.data(), bytes.size());
    }
    R_TRY(p.batch.ValidateTasks(tasks, p.live, p.layout.input_stride));
    R_SUCCEED_IF(tasks.empty());
    auto& memory = p.process->GetMemory();
    std::vector<std::vector<u8>> packets(tasks.size());
    std::vector<s16> pcm(p.layout.output_stride / sizeof(s16));
    for (size_t i = 0; i < tasks.size(); ++i) {
        const auto& task = tasks[i];
        packets[i].resize(task.input_bytes);
        const u64 input = p.address + p.layout.io_offset +
                          u64{task.io} * (u64{p.layout.input_stride} + p.layout.output_stride);
        R_UNLESS(memory.ReadBlock(input, packets[i].data(), packets[i].size()), ResultInvalidAddressInfo);
    }
    R_TRY(p.Reclaim());
    R_TRY(p.batch.ValidateTasks(tasks, p.live, p.layout.input_stride));
    u32 successful{}, failed{};
    u64 output_total{};
    for (size_t i = 0; i < tasks.size(); ++i) {
        const auto& task = tasks[i];
        auto& decoder = *p.instances[task.instance];
        u32 samples{};
        const auto start = std::chrono::steady_clock::now();
        const auto result = decoder.Decode(packets[i], pcm, task.reset != 0, samples);
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        const u32 output_bytes = result.IsSuccess() ? samples * decoder.GetConfig().channels * sizeof(s16) : 0;
        const u64 output = p.address + p.layout.io_offset +
                           u64{task.io} * (u64{p.layout.input_stride} + p.layout.output_stride) + p.layout.input_stride;
        const auto completion = Hwacod::MakeCompletion(task, result, output_bytes, elapsed);
        const u32 current = p.batch.State().write_index;
        const u32 next = (current + 1) % (p.layout.io_count + 1);
        if ((output_bytes && !memory.WriteBlock(output, pcm.data(), output_bytes)) ||
            !memory.WriteBlock(p.ring + 0x80 + u64{current} * sizeof(completion), &completion, sizeof(completion)) ||
            !memory.WriteExclusive32(p.ring + 4, next, current)) {
            R_RETURN(p.Fault());
        }
        p.batch.Commit(task);
        if (task.notify) {
            p.event->Signal(system.Kernel());
        }
        if (result.IsSuccess()) {
            ++successful;
            output_total += output_bytes;
        } else {
            ++failed;
            if (p.logged_errors < 4) {
                ++p.logged_errors;
                LOG_INFO(Service_Audio, "hwacod decode error tag={} instance={} io={} result={:#x}",
                         p.tag, task.instance, task.io, result.raw);
            }
        }
    }
    if (p.logged_batches < 3) {
        ++p.logged_batches;
        LOG_INFO(Service_Audio, "hwacod completed tag={} tasks={} decoded={} errors={} pcm_bytes={} producer={}",
                 p.tag, tasks.size(), successful, failed, output_total, p.batch.State().write_index);
    }
    R_SUCCEED();
}

IClientSession::IClientSession(Core::System& system_, std::shared_ptr<HardwareAudioCodecTags> tags_)
    : ServiceFramework{system_, "IClientSession"}, tags{std::move(tags_)} {
    static const FunctionInfo functions[] = {
        {0, &IClientSession::Dispatch, "GetInstanceSize"},
        {1, &IClientSession::Dispatch, "GetManagerSize"},
        {10, &IClientSession::Dispatch, "OpenManager"},
    };
    RegisterHandlers(functions);
}

IClientSession::~IClientSession() = default;

void IClientSession::Dispatch(HLERequestContext& ctx) {
    try {
        switch (ctx.GetCommand()) {
        case 0:
            if (GuardHardwareAudioCodecRequest(ctx, {0, 0, Hwacod::InputBuffer::Parameter})) {
                CmifReplyWrap<true, &IClientSession::GetInstanceSize>(ctx);
            }
            break;
        case 1:
            if (GuardHardwareAudioCodecRequest(ctx, {4, 0, Hwacod::InputBuffer::None})) {
                CmifReplyWrap<true, &IClientSession::GetManagerSize>(ctx);
            }
            break;
        case 10:
            if (GuardHardwareAudioCodecRequest(ctx, {0x80, 2, Hwacod::InputBuffer::None})) {
                CmifReplyWrap<true, &IClientSession::OpenManager>(ctx);
            }
            break;
        }
    } catch (const std::bad_alloc&) {
        ReplyError(ctx, ResultLibOpusAllocFail);
    }
}

Result IClientSession::GetInstanceSize(Out<u32> bytes, InBuffer<BufferAttr_HipcPointer> parameters) {
    AudioCore::OpusDecoder::CodecConfig config{};
    R_TRY(Hwacod::ParseParameters(parameters, config));
    R_RETURN(AudioCore::OpusDecoder::HostDecoder::RequiredBytes(config, *bytes));
}

Result IClientSession::GetManagerSize(Out<u32> bytes, u32 io_count) {
    R_RETURN(Hwacod::GetManagerSize(io_count, *bytes));
}

Result IClientSession::OpenManager(
    Out<u32> tag, OutCopyHandle<Kernel::KReadableEvent> event,
    Out<SharedPointer<IHardwareAudioCodecManagerSession>> child, Hwacod::SharedMemoryWire layout,
    u64 transfer_size, u64 process_address, u64 process_size, u64 properties,
    InCopyHandle<Kernel::KTransferMemory> transfer, InCopyHandle<Kernel::KProcess> process) {
    auto manager = std::make_shared<IHardwareAudioCodecManagerSession>(system, tags);
    R_TRY(manager->Initialize(layout, transfer_size, process_address, process_size, properties,
                              transfer.Get(), process.Get()));
    *tag = manager->GetTag();
    *event = manager->GetEvent();
    *child = std::move(manager);
    R_SUCCEED();
}

}
