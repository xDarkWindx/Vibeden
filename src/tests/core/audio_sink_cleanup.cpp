// SPDX-License-Identifier: GPL-3.0-or-later

// G1.1: SinkInfoBase::CleanUp per sink type. The circular buffer sink used to read its
// CircularBufferState as a DeviceState and call upsampler_info->manager->Free() on a buffer position.

#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "audio_core/renderer/sink/circular_buffer_sink_info.h"
#include "audio_core/renderer/sink/device_sink_info.h"
#include "audio_core/renderer/upsampler/upsampler_info.h"
#include "audio_core/renderer/upsampler/upsampler_manager.h"

using namespace AudioCore::Renderer;

namespace {
// A live upsampler the sinks could (wrongly or rightly) release.
struct Upsampler {
    std::array<UpsamplerInfo, 1> infos{};
    std::vector<s32> work = std::vector<s32>(0x10000);
    UpsamplerManager manager{1, infos, work};
    UpsamplerInfo* Allocate() {
        auto* info = manager.Allocate();
        REQUIRE(info != nullptr);
        REQUIRE(info->enabled);
        return info;
    }
};

// Same storage rule as SinkContext: every sink lives in sizeof(SinkInfoBase) bytes.
struct alignas(SinkInfoBase) Slot {
    std::array<std::byte, sizeof(SinkInfoBase)> bytes{};
    Slot() {
        std::construct_at<SinkInfoBase>(reinterpret_cast<SinkInfoBase*>(bytes.data()));
    }
    SinkInfoBase* Info() { return reinterpret_cast<SinkInfoBase*>(bytes.data()); }
};

// What InfoUpdater::UpdateSinks does when the guest changes a sink's type.
void SwitchType(SinkInfoBase* sink, SinkInfoBase::Type to) {
    if (sink->GetType() == to) {
        return;
    }
    sink->CleanUp();
    switch (to) {
    case SinkInfoBase::Type::DeviceSink:
        std::construct_at<DeviceSinkInfo>(reinterpret_cast<DeviceSinkInfo*>(sink));
        break;
    case SinkInfoBase::Type::CircularBufferSink:
        std::construct_at<CircularBufferSinkInfo>(reinterpret_cast<CircularBufferSinkInfo*>(sink));
        break;
    default:
        std::construct_at<SinkInfoBase>(sink);
        break;
    }
}

// Positions as the circular state holds them, then the first word forced to a live-looking
// upsampler pointer, as the garbage the crash read.
void DirtyCircularState(SinkInfoBase* sink, UpsamplerInfo* decoy) {
    auto* st = reinterpret_cast<SinkInfoBase::CircularBufferState*>(sink->GetState());
    st->last_pos2 = 0x40;
    st->current_pos = 0x80;
    st->last_pos = 0x60;
    std::memcpy(sink->GetState(), &decoy, sizeof(decoy)); // overlaps last_pos2/current_pos
}
} // namespace

TEST_CASE("Circular sink CleanUp does not treat its state as a DeviceState", "[audio-sink]") {
    Upsampler up;
    UpsamplerInfo* decoy = up.Allocate();

    Slot slot;
    SwitchType(slot.Info(), SinkInfoBase::Type::CircularBufferSink);
    REQUIRE(slot.Info()->GetType() == SinkInfoBase::Type::CircularBufferSink);
    DirtyCircularState(slot.Info(), decoy);
    std::memset(slot.Info()->GetParameter(), 0xAB, 8);

    slot.Info()->CleanUp();

    REQUIRE(slot.Info()->GetType() == SinkInfoBase::Type::Invalid);
    for (size_t i = 0; i < 0x28; i++) {
        REQUIRE(slot.Info()->GetParameter()[i] == 0);
    }
    // Nothing was released through the "upsampler" the first words look like.
    REQUIRE(decoy->enabled);
    UpsamplerInfo* seen;
    std::memcpy(&seen, slot.Info()->GetState(), sizeof(seen));
    REQUIRE(seen == decoy);
}

TEST_CASE("Circular sink CleanUp survives a state that is not a valid pointer", "[audio-sink]") {
    // The shape from the crash dump: the first 8 bytes are two small positions, nothing a pointer.
    Slot slot;
    SwitchType(slot.Info(), SinkInfoBase::Type::CircularBufferSink);
    const u64 garbage = 0x0000'0b40'0000'5c40ULL;
    std::memcpy(slot.Info()->GetState(), &garbage, sizeof(garbage));
    slot.Info()->CleanUp(); // dereferenced `garbage` before the fix
    REQUIRE(slot.Info()->GetType() == SinkInfoBase::Type::Invalid);
}

TEST_CASE("Device sink CleanUp still releases its upsampler", "[audio-sink]") {
    // Control: the test above would pass for a CleanUp that never frees anything.
    Upsampler up;
    UpsamplerInfo* info = up.Allocate();
    Slot slot;
    SwitchType(slot.Info(), SinkInfoBase::Type::DeviceSink);
    auto* st = slot.Info()->GetDeviceState();
    st->upsampler_info = info;

    slot.Info()->CleanUp();

    REQUIRE(slot.Info()->GetType() == SinkInfoBase::Type::Invalid);
    REQUIRE_FALSE(info->enabled);
    REQUIRE(st->upsampler_info == nullptr);
}

TEST_CASE("Sink type switches through the UpdateSinks sequence", "[audio-sink]") {
    Upsampler up;
    UpsamplerInfo* decoy = up.Allocate();
    Slot slot;
    using T = SinkInfoBase::Type;

    SwitchType(slot.Info(), T::CircularBufferSink);
    DirtyCircularState(slot.Info(), decoy);
    SwitchType(slot.Info(), T::DeviceSink); // circular -> device: the Mario Tennis Fever case
    REQUIRE(slot.Info()->GetType() == T::DeviceSink);
    REQUIRE(slot.Info()->GetDeviceState()->upsampler_info == nullptr); // fresh state, not stale words
    REQUIRE(decoy->enabled);

    slot.Info()->GetDeviceState()->upsampler_info = decoy;
    SwitchType(slot.Info(), T::CircularBufferSink); // device -> circular frees the real upsampler
    REQUIRE_FALSE(decoy->enabled);
    REQUIRE(slot.Info()->GetType() == T::CircularBufferSink);

    SwitchType(slot.Info(), T::Invalid); // circular -> invalid
    REQUIRE(slot.Info()->GetType() == T::Invalid);
    SwitchType(slot.Info(), T::CircularBufferSink);
    SwitchType(slot.Info(), T::Invalid);
    SwitchType(slot.Info(), T::DeviceSink);
    SwitchType(slot.Info(), T::Invalid);
    REQUIRE(slot.Info()->GetType() == T::Invalid);
}

TEST_CASE("Invalid and base sink CleanUp are inert", "[audio-sink]") {
    Slot slot;
    std::construct_at<SinkInfoBase>(slot.Info());
    slot.Info()->CleanUp();
    REQUIRE(slot.Info()->GetType() == SinkInfoBase::Type::Invalid);
}
