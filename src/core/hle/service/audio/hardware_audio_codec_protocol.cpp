// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from zortos293/lichii e30c43d (hardware_audio_codec.cpp, namespace Hwacod). Split from the service file here so
// the wire checks and the batch state build and run without the kernel (tools/hwacod-harness).

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

#include "core/hle/ipc.h"
#include "core/hle/service/audio/errors.h"
#include "core/hle/service/audio/hardware_audio_codec_protocol.h"

namespace Service::Audio::Hwacod {
namespace {
constexpr u64 Align(u64 value, u64 alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

bool Contains(u64 total, u64 offset, u64 size) {
    return offset <= total && size <= total - offset;
}

bool Overlaps(u64 a, u64 a_size, u64 b, u64 b_size) {
    return a <= b ? b - a < a_size : a - b < b_size;
}
} // namespace


Result ValidateRequest(std::span<const u32> words, bool domain, RequestShape shape,
                       u32& scalar_offset) {
    R_UNLESS(words.size() >= 2, ResultInvalidArgument);
    IPC::CommandHeader header{};
    std::memcpy(&header, words.data(), sizeof(header));
    R_UNLESS(header.type == IPC::CommandType::Request ||
                 header.type == IPC::CommandType::RequestWithContext, ResultInvalidArgument);
    R_UNLESS(header.num_buf_b_descriptors == 0 && header.num_buf_w_descriptors == 0 &&
                 header.buf_c_descriptor_flags == IPC::CommandHeader::BufferDescriptorCFlag::Disabled,
             ResultInvalidArgument);
    u32 offset = 2;
    if (header.enable_handle_descriptor) {
        R_UNLESS(words.size() > offset, ResultInvalidArgument);
        IPC::HandleDescriptorHeader handles{};
        handles.raw_high = words[offset++];
        R_UNLESS(handles.send_current_pid == 0 && handles.num_handles_to_move == 0 &&
                     handles.num_handles_to_copy == shape.copy_handles, ResultInvalidHandle);
        offset += shape.copy_handles;
    } else {
        R_UNLESS(shape.copy_handles == 0, ResultInvalidHandle);
    }
    const u32 nx = header.num_buf_x_descriptors;
    const u32 na = header.num_buf_a_descriptors;
    if (shape.buffer == InputBuffer::None) {
        R_UNLESS(nx == 0 && na == 0, ResultInvalidArgument);
    } else if (shape.buffer == InputBuffer::Parameter) {
        R_UNLESS(nx == 1 && na == 0, ResultInvalidArgument);
    } else {
        R_UNLESS(nx <= 1 && na <= 1 && nx + na > 0, ResultInvalidArgument);
    }
    R_UNLESS(offset + 2 * nx + 3 * na <= words.size(), ResultInvalidArgument);
    IPC::BufferDescriptorX x{};
    IPC::BufferDescriptorABW a{};
    if (nx) {
        std::memcpy(&x, words.data() + offset, sizeof(x));
    }
    if (na) {
        std::memcpy(&a, words.data() + offset + 2 * nx, sizeof(a));
    }
    if (shape.buffer == InputBuffer::Parameter) {
        R_UNLESS(x.Size() == 0x120, ResultInvalidArgument);
    } else if (shape.buffer == InputBuffer::Tasks) {
        R_UNLESS(!(x.Size() && a.Size()) && (nx || a.Size()), ResultInvalidArgument);
        const u64 size = a.Size() ? a.Size() : x.Size();
        R_UNLESS(size % sizeof(Task) == 0 && size <= 65536 * sizeof(Task), ResultInvalidArgument);
    }
    offset += 2 * nx + 3 * na;
    const u64 raw_end = u64{offset} + header.data_size.Value();
    R_UNLESS(raw_end <= words.size(), ResultInvalidArgument);
    offset = static_cast<u32>(Align(offset, 4));
    if (domain) {
        R_UNLESS(offset + 4 <= raw_end, ResultInvalidArgument);
        IPC::DomainMessageHeader domain_header{};
        std::memcpy(&domain_header, words.data() + offset, sizeof(domain_header));
        R_UNLESS(domain_header.command == IPC::DomainMessageHeader::CommandType::SendMessage &&
                     domain_header.input_object_count == 0 &&
                     domain_header.size == 16 + shape.scalar_bytes, ResultInvalidArgument);
        offset += 4;
    }
    R_UNLESS(offset + 4 + (shape.scalar_bytes + 3) / 4 <= raw_end, ResultInvalidArgument);
    R_UNLESS(words[offset] == 0x49434653 && words[offset + 1] <= 1, ResultInvalidArgument);
    scalar_offset = offset + 4;
    R_UNLESS(raw_end - scalar_offset - (shape.scalar_bytes + 3) / 4 <= 4, ResultInvalidArgument);
    R_SUCCEED();
}

Result ParseParameters(std::span<const u8> bytes, AudioCore::OpusDecoder::CodecConfig& config) {
    R_UNLESS(bytes.size() == 0x120, ResultInvalidArgument);
    u64 kind{};
    s32 rate{}, channels{}, streams{}, coupled{};
    s64 duration{};
    std::memcpy(&kind, bytes.data(), 8);
    std::memcpy(&rate, bytes.data() + 8, 4);
    std::memcpy(&channels, bytes.data() + 12, 4);
    std::memcpy(&duration, bytes.data() + 16, 8);
    std::memcpy(&streams, bytes.data() + 24, 4);
    std::memcpy(&coupled, bytes.data() + 28, 4);
    R_UNLESS(kind != 0, ResultNotSupported);
    R_UNLESS(kind == 1 || kind == 2, ResultInvalidArgument);
    R_UNLESS(rate == 8000 || rate == 12000 || rate == 16000 || rate == 24000 || rate == 48000,
             ResultInvalidOpusSampleRate);
    R_UNLESS(channels > 0 && channels <= (kind == 1 ? 2 : 255), ResultInvalidOpusChannelCount);
    const s64 micros = duration / 1000;
    R_UNLESS(micros == 2500 || micros == 5000 || micros == 10000 || micros == 20000,
             ResultInvalidArgument);
    config = {};
    config.kind = static_cast<AudioCore::OpusDecoder::CodecKind>(kind);
    config.rate = static_cast<u32>(rate);
    config.channels = static_cast<u32>(channels);
    config.frame_samples = static_cast<u32>((u64{config.rate} * duration + 999999999) / 1000000000);
    if (kind == 2) {
        R_UNLESS(streams > 0 && streams <= 255 && coupled >= 0 && coupled <= streams &&
                     streams + coupled <= channels, ResultInvalidArgument);
        config.streams = static_cast<u32>(streams);
        config.coupled = static_cast<u32>(coupled);
        std::memcpy(config.mapping.data(), bytes.data() + 0x20, config.mapping.size());
        for (u32 i = 0; i < config.channels; ++i) {
            R_UNLESS(config.mapping[i] == 255 || config.mapping[i] < streams + coupled,
                     ResultInvalidArgument);
        }
    }
    u32 required{};
    R_RETURN(AudioCore::OpusDecoder::HostDecoder::RequiredBytes(config, required));
}

Result GetManagerSize(u32 io_count, u32& bytes) {
    R_UNLESS(io_count > 0 && io_count <= 65536, ResultInvalidArgument);
    bytes = static_cast<u32>(Align(sizeof(ManagerState) + u64{io_count} * sizeof(IoLease), 64));
    R_SUCCEED();
}

Result ValidateLayout(const SharedMemoryWire& l, u64 transfer_size, u64 process_address,
                      u64 process_size, u64 properties) {
    R_UNLESS(l.version == 1, ResultInvalidRevision);
    R_UNLESS(std::ranges::all_of(l.reserved, [](u32 value) { return value == 0; }) &&
                 (properties & 7) != 0, ResultInvalidArgument);
    R_UNLESS(l.instance_count > 0 && l.instance_count <= 65536 && l.instance_stride > 0 &&
                 l.instance_stride % 64 == 0 && l.input_stride >= 0x600 &&
                 l.input_stride % 64 == 0 && l.output_stride > 0 && l.output_stride % 64 == 0,
             ResultInvalidArgument);
    u32 manager_bytes{};
    R_TRY(GetManagerSize(l.io_count, manager_bytes));
    R_UNLESS(transfer_size > 0 && transfer_size % 4096 == 0 && process_size > 0 &&
                 process_size % 4096 == 0 && process_address % 4096 == 0 &&
                 process_size <= std::numeric_limits<u64>::max() - process_address &&
                 l.transfer_size <= transfer_size && l.process_size <= process_size &&
                 l.transfer_size % 4096 == 0 && l.process_size % 4096 == 0,
             ResultInvalidAddressInfo);
    const u64 queue_bytes = Align(0xc0 + u64{l.io_count} * 0x40, 4096);
    R_UNLESS(l.manager_size >= manager_bytes &&
                 l.instances_size >= u64{l.instance_count} * l.instance_stride &&
                 l.io_size >= u64{l.io_count} * (u64{l.input_stride} + l.output_stride) &&
                 l.transfer_queue_size >= queue_bytes && l.completion_size >= queue_bytes,
             ResultBufferTooSmall);
    const std::array<std::pair<u32, u32>, 3> transfer_regions{{
        {l.manager_offset, l.manager_size}, {l.instances_offset, l.instances_size},
        {l.transfer_queue_offset, l.transfer_queue_size}}};
    for (size_t i = 0; i < transfer_regions.size(); ++i) {
        const auto [offset, size] = transfer_regions[i];
        R_UNLESS(offset % (i == 2 ? 4096 : 64) == 0 &&
                     Contains(l.transfer_size, offset, size), ResultInvalidAddressInfo);
        for (size_t j = 0; j < i; ++j) {
            R_UNLESS(!Overlaps(offset, size, transfer_regions[j].first, transfer_regions[j].second),
                     ResultInvalidAddressInfo);
        }
    }
    R_UNLESS(l.io_offset % 64 == 0 && l.completion_offset % 4096 == 0 &&
                 Contains(l.process_size, l.io_offset, l.io_size) &&
                 Contains(l.process_size, l.completion_offset, l.completion_size) &&
                 !Overlaps(l.io_offset, l.io_size, l.completion_offset, l.completion_size),
             ResultInvalidAddressInfo);
    R_SUCCEED();
}

Completion MakeCompletion(const Task& task, Result result, u32 bytes, s64 duration_ns) {
    return {task.tag, task.instance, task.io, task.sequence, std::max<s64>(0, duration_ns),
            result.IsSuccess() ? bytes : 0, result.raw, {}};
}

Result BatchState::Initialize(u32 io_count, u16 tag) {
    R_UNLESS(!storage && tag != 0, ResultInvalidArgument);
    R_TRY(GetManagerSize(io_count, storage_bytes));
    storage = std::make_unique<u8[]>(storage_bytes);
    new (storage.get()) ManagerState{1, tag, 0, 0, io_count, 0, 0, 0, {}};
    for (u32 i = 0; i < io_count; ++i) {
        new (storage.get() + sizeof(ManagerState) + sizeof(IoLease) * i) IoLease{};
    }
    R_SUCCEED();
}

ManagerState& BatchState::State() {
    return *reinterpret_cast<ManagerState*>(storage.get());
}

const ManagerState& BatchState::State() const {
    return *reinterpret_cast<const ManagerState*>(storage.get());
}
std::span<IoLease> BatchState::Leases() {
    return {reinterpret_cast<IoLease*>(storage.get() + sizeof(ManagerState)), State().io_count};
}
std::span<const IoLease> BatchState::Leases() const {
    return {reinterpret_cast<const IoLease*>(storage.get() + sizeof(ManagerState)), State().io_count};
}
u32 BatchState::StorageBytes() const {
    return storage_bytes;
}

Result BatchState::Reclaim(u32 consumer, u32 producer) {
    auto& s = State();
    const u32 capacity = s.io_count + 1;
    R_UNLESS(consumer < capacity && producer == s.write_index, ResultInvalidArgument);
    const u32 consumed = (consumer + capacity - s.reclaimed_read_index) % capacity;
    R_UNLESS(consumed <= s.outstanding, ResultInvalidArgument);
    u32 count{};
    for (const auto& lease : Leases()) {
        if (lease.occupied &&
            (lease.completion_slot + capacity - s.reclaimed_read_index) % capacity < consumed) {
            ++count;
        }
    }
    R_UNLESS(count == consumed, ResultInvalidArgument);
    for (auto& lease : Leases()) {
        if (lease.occupied &&
            (lease.completion_slot + capacity - s.reclaimed_read_index) % capacity < consumed) {
            lease = {};
        }
    }
    s.reclaimed_read_index = consumer;
    s.outstanding -= consumed;
    R_SUCCEED();
}

Result BatchState::ValidateTasks(std::span<const Task> tasks, std::span<const u8> live_instances,
                                 u32 input_stride) const {
    const auto& s = State();
    R_UNLESS(tasks.size() <= s.io_count - s.outstanding, ResultBufferCountReached);
    std::vector<u8> seen(s.io_count);
    for (const auto& task : tasks) {
        R_UNLESS(task.tag == s.tag && task.instance < live_instances.size() &&
                     live_instances[task.instance] && task.io < s.io_count &&
                     task.input_bytes <= input_stride && task.reset <= 1 && task.notify <= 1 &&
                     task.reserved == 0, ResultInvalidArgument);
        R_UNLESS(!Leases()[task.io].occupied && !seen[task.io], ResultBufferCountReached);
        seen[task.io] = 1;
    }
    R_SUCCEED();
}

void BatchState::Commit(const Task& task) {
    auto& s = State();
    Leases()[task.io] = {1, s.write_index, task.instance, task.sequence, 0};
    s.write_index = (s.write_index + 1) % (s.io_count + 1);
    ++s.outstanding;
}

bool BatchState::HasOutstanding(u32 instance) const {
    return std::ranges::any_of(Leases(), [instance](const IoLease& lease) {
        return lease.occupied && lease.instance == instance;
    });
}

} // namespace Service::Audio::Hwacod
