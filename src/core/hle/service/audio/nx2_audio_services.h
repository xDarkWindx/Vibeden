// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Switch 2 audio services "auddmg:u" (virtual output devices) and "audsmx:u" (sound mixer streams), O1c of
// docs/ocarina-plan.md. The protocol facts come from Eglantine-Community/Eglantine @ 78743f3,
// src/core/hle/service/audio/nx2_audio_device_manager.h; this file is an adaptation, not a copy (see the notes in
// docs/ocarina-plan.md O1c.1). The pure parts are in nx2_sysmix_ring.h and are tested by tools/nx2-audio-harness;
// everything here needs the kernel, the memory and the sink, and compiles only in the Windows build.
//
// Shape: a stream is a ring buffer in the game's memory. audsmx:u creates it (CreateStream), the stream object opens it
// and hands out its events, auddmg:u starts and stops it (AttachStream/DetachStream), and one timer per audsmx:u
// session drains the engaged rings into the normal output sink at the stream's sample rate.
//
// Contracts (O1c.1):
// - One list of streams, owned by LoopProcess through shared_ptr and handed to both services. Not a process global, so
//   a second emulation in the same process starts empty.
// - Every access to a stream, its events and its sink stream is under list.mutex. The timer callback takes the same
//   mutex, so the stream session destructor unlists the stream and closes its events under the lock; the drain can
//   never see a closed event.
// - Each child IPC stream retains the user session, so closing only the parent handle does not stop progress.
//   The list owns stream state, never child IPC objects: no ownership cycle. The final child unlists/closes under
//   the list lock, releases that lock, then releases the parent. The timer runs on the core timing thread and is
//   unscheduled (and waited for) in the retained user session destructor.
// - The game's memory is touched only inside [buffer, buffer + size), which CreateStream checked is mapped and does not
//   wrap, and OpenStream checked holds the whole ring.
// - A command we do not know has no handler: it goes to ReportUnimplementedFunction, with the command number.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include <fmt/ranges.h>

#include "audio_core/audio_core.h"
#include "audio_core/sink/sink.h"
#include "audio_core/sink/sink_stream.h"
#include "common/logging.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/service/audio/errors.h"
#include "core/hle/service/audio/nx2_sysmix_ring.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/service.h"
#include "core/memory.h"

namespace Service::Audio {

struct Nx2SysmixStream {
    u32 id{};
    u32 owner{}; ///< the audsmx:u session whose timer drains this stream
    u64 buffer{};
    u64 size{};
    u32 sample_type{};
    u32 channels{};
    u32 sample_rate{};
    u32 frames{};
    u64 data_offset{Nx2Sysmix::DataOffset};
    bool open{};
    bool engaged{};
    double owed_frames{};
    u32 data_mode{};      ///< command 7's mode; 0 leaves the data event alone
    s32 data_threshold{}; ///< free frames that signal the data event
    Kernel::KEvent* state_event{};
    Kernel::KEvent* data_event{};
    AudioCore::Sink::SinkStream* output{};
    f32 gain{1.0f};
    bool reported_samples{};
    bool reported_bad_indices{};
};

// Shared by audsmx:u (creates) and auddmg:u (starts and stops).
struct Nx2SysmixStreams {
    std::mutex mutex;
    std::map<u32, std::shared_ptr<Nx2SysmixStream>> streams;
    u32 next_id{1};
};

// Engage or disengage streams by id. An id that is not in the list is logged, never ignored silently.
inline void Nx2SetStreamsEngaged(Core::System& system, Nx2SysmixStreams& list, std::span<const u32> ids,
                                 bool engaged) {
    std::scoped_lock lk{list.mutex};
    for (const u32 id : ids) {
        const auto it = list.streams.find(id);
        if (it == list.streams.end()) {
            LOG_WARNING(Service_Audio, "{} of unknown sysmix stream {}", engaged ? "engage" : "disengage", id);
            continue;
        }
        it->second->engaged = engaged;
        it->second->owed_frames = 0;
        if (it->second->state_event) {
            it->second->state_event->Signal(system.Kernel());
        }
    }
}

// Object returned by auddmg:u command 0. Eden-style single stereo 48 kHz output, so one virtual device.
// - 0(u32): u32 count, the device names in the out buffer (0x100 bytes each).
// - 100(u32): the default device's name in the out buffer.
// - 300(16-byte stream format, name buffer): whether the format is supported (result only). Assumption: always yes.
// - 401(u32, name buffer): the device's 0x228-byte property block in the out buffer.
// - 500(16 bytes, name buffer): an event signalled when the device's state changes. Name is a guess (reference).
// - 700(u32 stream id, u32 device functionality, name buffer): attach a stream to the device, which starts it.
// - 800(u32 stream id): detach it (stop).
class INx2AudioVirtualDeviceManager final : public ServiceFramework<INx2AudioVirtualDeviceManager> {
public:
    explicit INx2AudioVirtualDeviceManager(Core::System& system_, std::shared_ptr<Nx2SysmixStreams> streams_)
        : ServiceFramework{system_, "auddmg:u:manager"}, service_context{system_, "auddmg:u:manager"},
          streams{std::move(streams_)}, state_event{service_context.CreateEvent("auddmg:u:StateEvent")} {
        // clang-format off
        static const FunctionInfo functions[] = {
            {0, &INx2AudioVirtualDeviceManager::ListVirtualOutputDevices, "ListVirtualOutputDevices"},
            {100, &INx2AudioVirtualDeviceManager::GetDefaultVirtualOutputDevice, "GetDefaultVirtualOutputDevice"},
            {300, &INx2AudioVirtualDeviceManager::IsStreamFormatSupported, "IsVirtualOutputDeviceStreamFormatSupported"},
            {401, &INx2AudioVirtualDeviceManager::GetVirtualOutputDeviceProperties, "GetVirtualOutputDeviceProperties"},
            {500, &INx2AudioVirtualDeviceManager::AcquireStateChangeEvent, "AcquireVirtualOutputDeviceStateEvent (guessed)"},
            {700, &INx2AudioVirtualDeviceManager::AttachStream, "AttachStream"},
            {800, &INx2AudioVirtualDeviceManager::DetachStream, "DetachStream"},
        };
        // clang-format on
        RegisterHandlers(functions);
    }

    ~INx2AudioVirtualDeviceManager() override {
        service_context.CloseEvent(state_event);
    }

private:
    void ListVirtualOutputDevices(HLERequestContext& ctx) {
        std::array<u8, Nx2Sysmix::NameSize> names{};
        Nx2Sysmix::CopyName(names.data(), Nx2Sysmix::VirtualDeviceName);
        const u32 count = ctx.GetWriteBufferSize() >= Nx2Sysmix::NameSize ? 1 : 0;
        if (count != 0) {
            ctx.WriteBuffer(names);
        } else {
            LOG_WARNING(Service_Audio, "device list buffer is {:#x} bytes, too small for one name",
                        ctx.GetWriteBufferSize());
        }
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(count);
    }

    void GetDefaultVirtualOutputDevice(HLERequestContext& ctx) {
        std::array<u8, Nx2Sysmix::NameSize> name{};
        Nx2Sysmix::CopyName(name.data(), Nx2Sysmix::VirtualDeviceName);
        ctx.WriteBuffer(name);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void IsStreamFormatSupported(HLERequestContext& ctx) {
        // Assumption (reference): the format is not inspected and the answer is "supported".
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void GetVirtualOutputDeviceProperties(HLERequestContext& ctx) {
        const auto name = ctx.ReadBuffer(0);
        std::array<u8, Nx2Sysmix::PropertyBlockSize> block;
        Nx2Sysmix::BuildDeviceProperties(name, block);
        ctx.WriteBuffer(block);
        LOG_DEBUG(Service_Audio, "called for {}", Common::StringFromBuffer(name));
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void AcquireStateChangeEvent(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, state_event->GetReadableEvent());
    }

    void AttachStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto stream_id = rp.Pop<u32>();
        const auto functionality = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "attach stream {} to {} (functionality {})", stream_id,
                 Common::StringFromBuffer(ctx.ReadBuffer(0)), functionality);
        Nx2SetStreamsEngaged(system, *streams, std::span{&stream_id, 1}, true);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void DetachStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto stream_id = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "detach stream {}", stream_id);
        Nx2SetStreamsEngaged(system, *streams, std::span{&stream_id, 1}, false);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    KernelHelpers::ServiceContext service_context;
    std::shared_ptr<Nx2SysmixStreams> streams;
    Kernel::KEvent* state_event;
};

// "auddmg:u": command 0 (16 bytes and the pid) returns the virtual device manager. Name of the command is a guess.
class INx2AudioDeviceManagerService final : public ServiceFramework<INx2AudioDeviceManagerService> {
public:
    explicit INx2AudioDeviceManagerService(Core::System& system_, std::shared_ptr<Nx2SysmixStreams> streams_)
        : ServiceFramework{system_, "auddmg:u"}, streams{std::move(streams_)} {
        // clang-format off
        static const FunctionInfo functions[] = {
            {0, &INx2AudioDeviceManagerService::OpenVirtualDeviceManager, "OpenVirtualDeviceManager (guessed)"},
        };
        // clang-format on
        RegisterHandlers(functions);
    }

private:
    void OpenVirtualDeviceManager(HLERequestContext& ctx) {
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<INx2AudioVirtualDeviceManager>(ctx, system, streams);
    }

    std::shared_ptr<Nx2SysmixStreams> streams;
};

// The stream object audsmx:u command 1 returns. Commands (request -> reply):
// - 0(u32 sample type, u32 channels, u32 sample rate, u32 frames, u32 prefill, u32 flags): open.
// - 1: close. 2: u32 state (0 created, 1 open, 2 open and engaged). 3: f32 gain. 4(f32 gain, s64 ramp ns): set the
//   gain; the ramp is ignored (assumption).
// - 5 / 6: acquire (copy handle) / release the state-change event.
// - 7(u32 mode, s32 threshold) / 8: acquire (copy handle) / release the data event.
// - 9(s64 ns): clock the stream (accepted, ignored: assumption). 10(s32 frames) -> u32 / 11(s32 frames) -> u32:
//   prime / purge, which echo the request (assumption). 12(name buffer): rename (accepted, ignored).
class INx2SysmixStreamSession final : public ServiceFramework<INx2SysmixStreamSession> {
public:
    explicit INx2SysmixStreamSession(Core::System& system_, std::shared_ptr<Nx2SysmixStreams> streams_,
                                     std::shared_ptr<Nx2SysmixStream> stream_,
                                     std::shared_ptr<SessionRequestHandler> user_session_)
        : ServiceFramework{system_, "audsmx:u:stream"}, service_context{system_, "audsmx:u:stream"},
          streams{std::move(streams_)}, stream{std::move(stream_)}, user_session{std::move(user_session_)} {
        // clang-format off
        static const FunctionInfo functions[] = {
            {0, &INx2SysmixStreamSession::OpenStream, "OpenStream"},
            {1, &INx2SysmixStreamSession::CloseStream, "CloseStream"},
            {2, &INx2SysmixStreamSession::GetStreamState, "GetStreamState"},
            {3, &INx2SysmixStreamSession::GetStreamGain, "GetStreamGain"},
            {4, &INx2SysmixStreamSession::SetStreamGain, "SetStreamGain"},
            {5, &INx2SysmixStreamSession::AcquireStateChangeEvent, "AcquireStreamStateChangeEvent"},
            {6, &INx2SysmixStreamSession::Succeed, "ReleaseStreamStateChangeEvent"},
            {7, &INx2SysmixStreamSession::AcquireDataEvent, "AcquireStreamDataEvent"},
            {8, &INx2SysmixStreamSession::Succeed, "ReleaseStreamDataEvent"},
            {9, &INx2SysmixStreamSession::Succeed, "ClockStream"},
            {10, &INx2SysmixStreamSession::EchoFrames, "PrimeStream"},
            {11, &INx2SysmixStreamSession::EchoFrames, "PurgeStream"},
            {12, &INx2SysmixStreamSession::Succeed, "RenameStream"},
        };
        // clang-format on
        RegisterHandlers(functions);
        std::scoped_lock lk{streams->mutex};
        stream->state_event = service_context.CreateEvent("audsmx:u:StreamStateEvent");
        stream->data_event = service_context.CreateEvent("audsmx:u:StreamDataEvent");
    }

    ~INx2SysmixStreamSession() override {
        // The drain timer signals these events under the lock: unlist the stream and close under it.
        std::scoped_lock lk{streams->mutex};
        streams->streams.erase(stream->id);
        CloseOutputLocked();
        service_context.CloseEvent(stream->state_event);
        service_context.CloseEvent(stream->data_event);
        stream->state_event = nullptr;
        stream->data_event = nullptr;
    }

private:
    void CloseOutputLocked() {
        if (stream->output) {
            system.AudioCore().GetOutputSink().CloseStream(stream->output);
            stream->output = nullptr;
        }
    }

    void OpenStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto sample_type = rp.Pop<u32>();
        const auto channels = rp.Pop<u32>();
        const auto sample_rate = rp.Pop<u32>();
        const auto frames = rp.Pop<u32>();
        const auto prefill = rp.Pop<u32>();
        const auto flags = rp.Pop<u32>();
        LOG_INFO(Service_Audio,
                 "stream {} open: sample type {}, {} channels, {} Hz, {} frames, prefill {}, flags {:#x}",
                 stream->id, sample_type, channels, sample_rate, frames, prefill, flags);
        const u64 data_offset = Nx2Sysmix::DataOffsetFor(flags);
        if (!Nx2Sysmix::IsOpenValid(sample_type, channels, frames, data_offset, stream->size)) {
            LOG_ERROR(Service_Audio, "stream {} open refused: ring of {} frames does not fit {:#x} bytes", stream->id,
                      frames, stream->size);
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidArgument);
            return;
        }
        {
            std::scoped_lock lk{streams->mutex};
            CloseOutputLocked();
            stream->sample_type = sample_type;
            stream->channels = channels;
            stream->sample_rate = sample_rate;
            stream->frames = frames;
            stream->data_offset = data_offset;
            if (Nx2Sysmix::IsOutputSupported(sample_type, channels, sample_rate)) {
                stream->output = system.AudioCore().GetOutputSink().AcquireSinkStream(
                    system, Nx2Sysmix::OutputChannels(channels), "NX2 Sysmix", AudioCore::Sink::StreamType::Out);
                stream->output->SetSystemVolume(stream->gain);
            } else {
                LOG_WARNING(Service_Audio,
                            "stream {} has no sound output: type {} channels {} rate {} (drained silently)",
                            stream->id, sample_type, channels, sample_rate);
            }
            stream->owed_frames = 0;
            stream->open = true;
            stream->state_event->Signal(system.Kernel());
        }
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void CloseStream(HLERequestContext& ctx) {
        {
            std::scoped_lock lk{streams->mutex};
            stream->open = false;
            CloseOutputLocked();
            stream->state_event->Signal(system.Kernel());
        }
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void GetStreamState(HLERequestContext& ctx) {
        u32 state{};
        {
            std::scoped_lock lk{streams->mutex};
            state = stream->open ? (stream->engaged ? 2 : 1) : 0;
        }
        LOG_DEBUG(Service_Audio, "stream {} state {}", stream->id, state);
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(state);
    }

    void GetStreamGain(HLERequestContext& ctx) {
        std::scoped_lock lk{streams->mutex};
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(stream->gain);
    }

    void SetStreamGain(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const f32 gain = rp.Pop<f32>();
        std::scoped_lock lk{streams->mutex};
        stream->gain = std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 0.0f;
        if (stream->output) {
            stream->output->SetSystemVolume(stream->gain);
        }
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void AcquireStateChangeEvent(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, stream->state_event->GetReadableEvent());
    }

    void AcquireDataEvent(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto mode = rp.Pop<u32>();
        const auto threshold = rp.Pop<s32>();
        LOG_INFO(Service_Audio, "stream {} data event: mode {}, threshold {}", stream->id, mode, threshold);
        {
            // The game waits on this before its first write, so signal at once when the ring already has room (it
            // is empty right after OpenStream); the drain timer keeps it up afterwards.
            std::scoped_lock lk{streams->mutex};
            stream->data_mode = mode;
            stream->data_threshold = threshold;
            if (mode != 0 && stream->open && static_cast<s64>(stream->frames) >= threshold) {
                stream->data_event->Signal(system.Kernel());
            }
        }
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, stream->data_event->GetReadableEvent());
    }

    void EchoFrames(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto frames = rp.Pop<s32>();
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push<u32>(static_cast<u32>(std::max(frames, 0)));
    }

    void Succeed(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    KernelHelpers::ServiceContext service_context;
    std::shared_ptr<Nx2SysmixStreams> streams;
    std::shared_ptr<Nx2SysmixStream> stream;
    // Released after the destructor body has unlocked the list, before the timer waits for an active callback.
    std::shared_ptr<SessionRequestHandler> user_session;
};

// The session audsmx:u command 0 returns. Commands:
// - 1(u32 kind, u32 creation flags, u64 pid, u64 buffer address, u64 buffer size, name buffer): u32 stream id and
//   the stream object.
// - 2 / 3(buffer of u32 stream ids): engage / disengage those streams.
class INx2SysmixUserSession final : public ServiceFramework<INx2SysmixUserSession> {
public:
    explicit INx2SysmixUserSession(Core::System& system_, std::shared_ptr<Nx2SysmixStreams> streams_)
        : ServiceFramework{system_, "audsmx:u:session"}, streams{std::move(streams_)} {
        // clang-format off
        static const FunctionInfo functions[] = {
            {1, &INx2SysmixUserSession::CreateStream, "CreateStream"},
            {2, &INx2SysmixUserSession::EngageStreams, "EngageStreams"},
            {3, &INx2SysmixUserSession::DisengageStreams, "DisengageStreams"},
        };
        // clang-format on
        RegisterHandlers(functions);
        drain_timer = Core::Timing::CreateEvent(
            "audsmx:u drain", [streams = streams, &system = system, owner = session_id](
                                  s64, std::chrono::nanoseconds) -> std::optional<std::chrono::nanoseconds> {
                Drain(system, *streams, owner);
                return std::nullopt;
            });
        system.CoreTiming().ScheduleLoopingEvent(DrainInterval, DrainInterval, drain_timer);
    }

    ~INx2SysmixUserSession() override {
        // Wait=default: returns only when no callback is running, so the lambda's &system cannot outlive the use.
        system.CoreTiming().UnscheduleEvent(drain_timer);
    }

private:
    static constexpr std::chrono::nanoseconds DrainInterval{std::chrono::milliseconds{5}};
    static constexpr u32 MaxQueuedBuffers = 8; // reference: stop feeding the sink when it holds this many

    // One timer tick: for every open stream of this session, signal the data event when there is room, and for engaged
    // ones take one interval's worth of frames out of the ring into the sink. Frames owed while the ring is empty are
    // dropped (an underrun plays silence). The data event is signalled for open streams engaged or not, because the
    // game fills the ring before it engages the stream.
    static void Drain(Core::System& system, Nx2SysmixStreams& list, u32 owner) {
        std::scoped_lock lk{list.mutex};
        auto& memory = system.ApplicationMemory();
        for (auto& [id, stream] : list.streams) {
            if (stream->owner != owner || !stream->open) {
                continue;
            }
            DrainStream(system, memory, *stream);
        }
    }

    static void DrainStream(Core::System& system, Core::Memory::Memory& memory, Nx2SysmixStream& stream) {
        using namespace Nx2Sysmix;
        const u32 capacity = Capacity(stream.frames);
        const u32 write = memory.Read32(stream.buffer + WriteIndexOffset);
        const u32 read = memory.Read32(stream.buffer + ReadIndexOffset);
        if (!AreIndicesValid(write, read, capacity)) {
            if (!stream.reported_bad_indices) {
                stream.reported_bad_indices = true;
                LOG_ERROR(Service_Audio, "stream {}: ring indices out of range (write {}, read {}, capacity {})",
                          stream.id, write, read, capacity);
            }
            return;
        }
        u32 filled = FilledFrames(write, read, capacity);
        if (!stream.engaged && stream.output && !stream.output->IsPaused()) {
            stream.output->Stop();
            stream.output->ClearQueue();
        }
        if (stream.engaged) {
            const u32 owed = TakeOwedFrames(stream.owed_frames, stream.sample_rate,
                                            std::chrono::duration<double>(DrainInterval).count());
            if (stream.output && stream.output->GetQueueSize() >= MaxQueuedBuffers) {
                return; // sink is behind: leave the ring alone, the game's frames are not lost
            }
            const u32 taken = std::min(filled, owed);
            if (stream.output && owed != 0) {
                const u32 bytes = SampleBytes(stream.sample_type);
                const u64 stride = u64{stream.channels} * bytes;
                std::vector<u8> input(std::size_t{taken} * stride);
                const SplitRead split = SplitRingRead(read, taken, capacity);
                const u64 data = stream.buffer + stream.data_offset;
                memory.ReadBlock(data + read * stride, input.data(), split.first * stride);
                if (split.second != 0) {
                    memory.ReadBlock(data, input.data() + split.first * stride, split.second * stride);
                }
                std::vector<s16> samples;
                const s32 peak = ConvertFrames(input, taken, stream.channels, bytes, owed, samples);
                AudioCore::Sink::SinkBuffer buffer{owed, 0, 0, false};
                stream.output->AppendBuffer(buffer, samples);
                stream.output->Start();
                if (peak != 0 && !stream.reported_samples) {
                    stream.reported_samples = true;
                    LOG_INFO(Service_Audio, "stream {} output active: {} frames, PCM16 peak {}", stream.id, taken,
                             peak);
                }
            }
            if (taken != 0) {
                memory.Write32(stream.buffer + ReadIndexOffset, (read + taken) % capacity);
                filled -= taken;
            }
        }
        if (stream.data_event && stream.data_mode != 0 &&
            static_cast<s64>(FreeFrames(filled, capacity)) >= stream.data_threshold) {
            stream.data_event->Signal(system.Kernel());
        }
    }

    void CreateStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto kind = rp.Pop<u32>();
        const auto flags = rp.Pop<u32>();
        [[maybe_unused]] const auto pid = rp.Pop<u64>();
        const auto buffer = rp.Pop<u64>();
        const auto size = rp.Pop<u64>();
        const auto name = Common::StringFromBuffer(ctx.ReadBuffer(0));
        if (!Nx2Sysmix::IsBufferUsable(buffer, size) || !system.ApplicationMemory().IsValidVirtualAddressRange(buffer, size)) {
            LOG_ERROR(Service_Audio, "stream '{}' refused: buffer {:#x} size {:#x} is not a mapped range with room for the ring",
                      name, buffer, size);
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidArgument);
            return;
        }
        auto stream = std::make_shared<Nx2SysmixStream>();
        stream->buffer = buffer;
        stream->size = size;
        {
            std::scoped_lock lk{streams->mutex};
            stream->id = streams->next_id++;
            if (streams->next_id == 0) {
                streams->next_id = 1; // 0 is never an id
            }
            stream->owner = session_id;
            streams->streams.emplace(stream->id, stream);
        }
        LOG_INFO(Service_Audio, "stream {} '{}': kind {}, flags {:#x}, buffer {:#x} size {:#x}", stream->id, name, kind,
                 flags, buffer, size);
        IPC::ResponseBuilder rb{ctx, 3, 0, 1};
        rb.Push(ResultSuccess);
        rb.Push(stream->id);
        rb.PushIpcInterface<INx2SysmixStreamSession>(ctx, system, streams, stream, shared_from_this());
    }

    void SetEngaged(HLERequestContext& ctx, bool engaged) {
        const auto buffer = ctx.ReadBuffer(0);
        std::vector<u32> ids(buffer.size() / sizeof(u32));
        std::memcpy(ids.data(), buffer.data(), ids.size() * sizeof(u32));
        Nx2SetStreamsEngaged(system, *streams, ids, engaged);
        LOG_INFO(Service_Audio, "{} streams {}", engaged ? "engage" : "disengage", fmt::join(ids, ","));
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void EngageStreams(HLERequestContext& ctx) {
        SetEngaged(ctx, true);
    }

    void DisengageStreams(HLERequestContext& ctx) {
        SetEngaged(ctx, false);
    }

    static inline std::atomic<u32> next_session_id{1};
    const u32 session_id = next_session_id++;
    std::shared_ptr<Nx2SysmixStreams> streams;
    std::shared_ptr<Core::Timing::EventType> drain_timer;
};

// "audsmx:u": command 0 (16 bytes, the pid and a copy handle) returns the user session. Name of the command is a guess.
class INx2AudioSoundMixerService final : public ServiceFramework<INx2AudioSoundMixerService> {
public:
    explicit INx2AudioSoundMixerService(Core::System& system_, std::shared_ptr<Nx2SysmixStreams> streams_)
        : ServiceFramework{system_, "audsmx:u"}, streams{std::move(streams_)} {
        // clang-format off
        static const FunctionInfo functions[] = {
            {0, &INx2AudioSoundMixerService::OpenUserSession, "OpenUserSession (guessed)"},
        };
        // clang-format on
        RegisterHandlers(functions);
    }

private:
    void OpenUserSession(HLERequestContext& ctx) {
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<INx2SysmixUserSession>(ctx, system, streams);
    }

    std::shared_ptr<Nx2SysmixStreams> streams;
};

} // namespace Service::Audio
