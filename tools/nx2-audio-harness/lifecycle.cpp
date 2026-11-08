// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the complete production services with deterministic IPC, timing, memory, event and sink collaborators.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "core/hle/service/audio/nx2_audio_services.h"

namespace {
using namespace Service;
using namespace Service::Audio;
HLERequestContext Call(const std::shared_ptr<SessionRequestHandler>& object, u32 command,
                       std::vector<u64> request = {}) {
    HLERequestContext ctx;
    ctx.request = std::move(request);
    object->Dispatch(command, ctx);
    REQUIRE_FALSE(ctx.reply.empty());
    REQUIRE(ctx.reply[0] == ResultSuccess);
    return ctx;
}
void Open(const std::shared_ptr<SessionRequestHandler>& stream) {
    Call(stream, 0, {Nx2Sysmix::SampleTypePcm16, 2, 48000, 16, 0, 0});
}
}

TEST_CASE("nx2 lifecycle child keeps drain after closing the user handle", "[nx2-audio-lifecycle]") {
    const bool already_open = GENERATE(false, true);
    REQUIRE(FakeAudio::events == 0);
    REQUIRE(FakeAudio::outputs == 0);
    Core::System system;
    auto list = std::make_shared<Nx2SysmixStreams>();
    auto parent = std::make_shared<INx2SysmixUserSession>(system, list);
    std::weak_ptr<SessionRequestHandler> owner = parent;
    auto first = Call(parent, 1, {0, 0, 1, 0x2000, 0x2000});
    auto second = Call(parent, 1, {0, 0, 1, 0x6000, 0x2000});
    const u32 id = static_cast<u32>(first.reply.at(1));
    auto stream = std::move(first.object);
    auto other = std::move(second.object);
    auto state = Call(stream, 5).copies.at(0);
    auto data = Call(stream, 7, {1, 1}).copies.at(0);
    if (already_open) Open(stream);
    parent.reset(); // independent parent IPC handle closed, child still usable
    REQUIRE_FALSE(owner.expired());
    REQUIRE(system.CoreTiming().events.size() == 1);
    if (!already_open) Open(stream);
    REQUIRE(Call(stream, 2).reply.at(1) == 1);
    REQUIRE(state->signals > 0);
    // Attach through the other service after closing the parent, then run its real drain body.
    auto manager = std::make_shared<INx2AudioVirtualDeviceManager>(system, list);
    Call(manager, 700, {id, 0});
    REQUIRE(Call(stream, 2).reply.at(1) == 2);
    system.ApplicationMemory().Write32(0x2000 + Nx2Sysmix::WriteIndexOffset, 4);
    const u32 data_signals = data->signals;
    const u32 appended = FakeAudio::appended;
    system.CoreTiming().Tick();
    REQUIRE(system.ApplicationMemory().Read32(0x2000 + Nx2Sysmix::ReadIndexOffset) == 4);
    REQUIRE(data->signals > data_signals);
    REQUIRE(FakeAudio::appended == appended + 1);
    Call(manager, 800, {id});
    REQUIRE(Call(stream, 2).reply.at(1) == 1);
    Call(stream, 1);
    REQUIRE(Call(stream, 2).reply.at(1) == 0);
    stream.reset();
    REQUIRE_FALSE(owner.expired()); // another created child still holds the timer
    REQUIRE(list->streams.size() == 1);
    other.reset(); // final child releases its events, then the parent unschedules outside the list lock
    REQUIRE(owner.expired());
    REQUIRE(system.CoreTiming().events.empty());
    REQUIRE(list->streams.empty());
    REQUIRE(FakeAudio::outputs == 0);
    manager.reset();
    REQUIRE(FakeAudio::events == 0);
    system.CoreTiming().Shutdown();
}

TEST_CASE("nx2 lifecycle emulation shutdown releases retained parent and starts empty", "[nx2-audio-lifecycle]") {
    for (u32 emulation = 0; emulation < 2; ++emulation) {
        Core::System system;
        auto list = std::make_shared<Nx2SysmixStreams>();
        auto parent = std::make_shared<INx2SysmixUserSession>(system, list);
        auto created = Call(parent, 1, {0, 0, 1, 0x2000, 0x2000});
        auto stream = std::move(created.object);
        REQUIRE(created.reply.at(1) == 1);
        Open(stream);
        const u32 id=1;
        Nx2SetStreamsEngaged(system, *list, std::span{&id, 1}, true);
        parent.reset();
        REQUIRE(system.CoreTiming().events.size() == 1);
        system.CoreTiming().Tick();
        // Service teardown precedes timing cleanup and AudioCore destruction, as in ShutdownMainProcess.
        stream.reset();
        REQUIRE(list->streams.empty());
        REQUIRE(system.CoreTiming().events.empty());
        REQUIRE(FakeAudio::outputs == 0);
        REQUIRE(FakeAudio::events == 0);
        system.CoreTiming().Shutdown();
    }
}
