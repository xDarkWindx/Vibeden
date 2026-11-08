// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Deterministic collaborators for the real nx2_audio_services.h. No host audio or kernel IPC.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "common/common_types.h"
namespace fmt {
template<class T> std::string join(const T&, const char*) { return {}; }
}
namespace FakeAudio {
inline u32 events{}, signals{}, outputs{}, appended{};
template<class... T> void Log(T&&...) {}
}
#define LOG_DEBUG(category, ...) FakeAudio::Log(__VA_ARGS__)
#define LOG_INFO(category, ...) FakeAudio::Log(__VA_ARGS__)
#define LOG_WARNING(category, ...) FakeAudio::Log(__VA_ARGS__)
#define LOG_ERROR(category, ...) FakeAudio::Log(__VA_ARGS__)
namespace Common {
inline std::string StringFromBuffer(std::span<const u8> b) { return {b.begin(), b.end()}; }
}
namespace Kernel {
struct KernelCore {};
struct KEvent {
    KEvent() { ++FakeAudio::events; }
    ~KEvent() { --FakeAudio::events; }
    u32 signals{};
    void Signal(KernelCore&) { ++signals; ++FakeAudio::signals; }
    KEvent& GetReadableEvent() { return *this; }
};
}
namespace Core {
class System;
namespace Timing {
struct EventType { std::function<std::optional<std::chrono::nanoseconds>(s64, std::chrono::nanoseconds)> callback; };
template<class F> auto CreateEvent(const char*, F f) { return std::make_shared<EventType>(EventType{f}); }
struct Timing {
    std::vector<std::shared_ptr<EventType>> events;
    void ScheduleLoopingEvent(std::chrono::nanoseconds, std::chrono::nanoseconds, std::shared_ptr<EventType> e) { events.push_back(e); }
    void UnscheduleEvent(std::shared_ptr<EventType> e) { std::erase(events, e); }
    void Tick() { const auto current = events; for (auto& e : current) e->callback(0, {}); }
    void Shutdown() { events.clear(); }
};
}
namespace Memory {
struct Memory {
    std::vector<u8> bytes = std::vector<u8>(0x20000);
    bool IsValidVirtualAddressRange(u64 addr, u64 size) { return addr <= bytes.size() && size <= bytes.size() - addr; }
    u32 Read32(u64 addr) { u32 v; std::memcpy(&v, bytes.data()+addr, 4); return v; }
    void Write32(u64 addr, u32 v) { std::memcpy(bytes.data()+addr, &v, 4); }
    void ReadBlock(u64 addr, void* dst, u64 size) {
        // Memory::WalkBlock does not call memcpy for an empty range.
        if (size != 0) std::memcpy(dst, bytes.data()+addr, size);
    }
};
}
}
namespace AudioCore::Sink {
enum class StreamType { Out };
struct SinkBuffer { u32 frames; u64 a, b; bool flag; };
struct SinkStream {
    SinkStream() { ++FakeAudio::outputs; }
    ~SinkStream() { --FakeAudio::outputs; }
    bool paused{true};
    void SetSystemVolume(f32) {}
    bool IsPaused() { return paused; }
    void Stop() { paused = true; }
    void Start() { paused = false; }
    void ClearQueue() {}
    u32 GetQueueSize() { return 0; }
    void AppendBuffer(const SinkBuffer&, const std::vector<s16>&) { ++FakeAudio::appended; }
};
struct Sink {
    std::map<SinkStream*, std::unique_ptr<SinkStream>> streams;
    SinkStream* AcquireSinkStream(Core::System&, u32, const char*, StreamType) {
        auto p = std::make_unique<SinkStream>(); auto* raw=p.get(); streams.emplace(raw,std::move(p)); return raw;
    }
    void CloseStream(SinkStream* p) { streams.erase(p); }
};
}
namespace AudioCore {
struct AudioCore { Sink::Sink sink; Sink::Sink& GetOutputSink() { return sink; } };
}
namespace Core {
class System {
public:
    Timing::Timing timing;
    Memory::Memory memory;
    Kernel::KernelCore kernel;
    ::AudioCore::AudioCore audio;
    Timing::Timing& CoreTiming() { return timing; }
    Memory::Memory& ApplicationMemory() { return memory; }
    Kernel::KernelCore& Kernel() { return kernel; }
    ::AudioCore::AudioCore& AudioCore() { return audio; }
};
}
namespace Service {
inline constexpr u32 ResultSuccess=0, ResultInvalidArgument=1;
struct HLERequestContext;
class SessionRequestHandler : public std::enable_shared_from_this<SessionRequestHandler> {
public:
    virtual ~SessionRequestHandler()=default;
    virtual void Dispatch(u32, HLERequestContext&)=0;
};
struct HLERequestContext {
    std::vector<u64> request, reply;
    std::vector<u8> read_buffer, write_buffer=std::vector<u8>(0x300);
    std::shared_ptr<SessionRequestHandler> object;
    std::vector<Kernel::KEvent*> copies;
    std::span<const u8> ReadBuffer(u32=0) { return read_buffer; }
    u64 GetWriteBufferSize() { return write_buffer.size(); }
    template<class T> void WriteBuffer(const T& b) { write_buffer.assign(b.begin(),b.end()); }
};
template<class D> class ServiceFramework : public SessionRequestHandler {
protected:
    Core::System& system;
    struct FunctionInfo { u32 id; void(D::*fn)(HLERequestContext&); const char* name; };
    std::map<u32,void(D::*)(HLERequestContext&)> functions;
    template<size_t N> void RegisterHandlers(const FunctionInfo(&infos)[N]) { for (auto& i: infos) functions[i.id]=i.fn; }
public:
    ServiceFramework(Core::System& s,const char*) : system{s} {}
    void Dispatch(u32 id,HLERequestContext& c) override { (static_cast<D*>(this)->*functions.at(id))(c); }
};
namespace KernelHelpers {
struct ServiceContext {
    Core::System& system;
    ServiceContext(Core::System& s,const char*) : system{s} {}
    Kernel::KEvent* CreateEvent(std::string&&) { return new Kernel::KEvent; }
    void CloseEvent(Kernel::KEvent* e) { delete e; }
};
}
}
namespace IPC {
struct RequestParser {
    Service::HLERequestContext& ctx; size_t at{};
    RequestParser(Service::HLERequestContext& c):ctx{c} {}
    template<class T> T Pop() { return static_cast<T>(ctx.request.at(at++)); }
};
struct ResponseBuilder {
    Service::HLERequestContext& ctx;
    ResponseBuilder(Service::HLERequestContext& c,u32,u32=0,u32=0):ctx{c} {}
    template<class T> void Push(T v) { ctx.reply.push_back(static_cast<u64>(v)); }
    template<class... T> void PushCopyObjects(Service::HLERequestContext&,T&... e) { (ctx.copies.push_back(&e),...); }
    template<class T,class... A> void PushIpcInterface(Service::HLERequestContext&,A&&... a) { ctx.object=std::make_shared<T>(std::forward<A>(a)...); }
};
}
