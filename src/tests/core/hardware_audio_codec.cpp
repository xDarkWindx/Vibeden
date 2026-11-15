// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from zortos293/lichii e30c43d (src/tests/audio_core/hardware_audio_codec.cpp): the cases that need
// Core::System or the service classes; the wire and batch-state cases are in hardware_audio_codec_protocol.cpp.

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <tuple>
#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/hle/kernel/k_readable_event.h"
#include "core/hle/service/audio/errors.h"
#include "core/hle/service/audio/hardware_audio_codec.h"
#include "core/hle/service/audio/hardware_opus_decoder_manager.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/memory.h"
#include "tests/core/system_test_context.h"

namespace {
using namespace Service;
using namespace Service::Audio;
using namespace Service::Audio::Hwacod;

template <typename R, typename C, typename... A>
auto ArgumentsOf(R (C::*)(A...)) -> std::tuple<A...>;

// The same layout as hardware_audio_codec_protocol.cpp (one helper of the Lichii file, which the split put in two).
SharedMemoryWire Layout() {
    SharedMemoryWire l{};
    l.version = 1;
    l.manager_size = 128;
    l.instances_offset = 128;
    l.instance_stride = 1024;
    l.instance_count = 2;
    l.instances_size = 2048;
    l.transfer_queue_offset = 4096;
    l.transfer_queue_size = 4096;
    l.transfer_size = 8192;
    l.io_count = 2;
    l.input_stride = 0x600;
    l.output_stride = 3840;
    l.io_size = 2 * (l.input_stride + l.output_stride);
    l.completion_offset = 12288;
    l.completion_size = 4096;
    l.process_size = 16384;
    return l;
}
}

TEST_CASE("hwacod production CMIF signature separates copied handles raw scalars and objects", "[hwacod]") {
    using RootArgs = decltype(ArgumentsOf(&IHardwareOpusDecoderManager::GetClientSession));
    const auto root_in = GetReplyInLayout<RootArgs>(true);
    REQUIRE(root_in.copy_handle_count == 0);
    REQUIRE(root_in.move_handle_count == 0);
    REQUIRE(root_in.cmif_raw_data_size == 0);
    const auto root_domain = GetReplyOutLayout<RootArgs>(true);
    REQUIRE(root_domain.cmif_raw_data_size == 0);
    REQUIRE(root_domain.copy_handle_count == 0);
    REQUIRE(root_domain.move_handle_count == 0);
    REQUIRE(root_domain.domain_interface_count == 1);
    const auto root_session = GetReplyOutLayout<RootArgs>(false);
    REQUIRE(root_session.cmif_raw_data_size == 0);
    REQUIRE(root_session.copy_handle_count == 0);
    REQUIRE(root_session.move_handle_count == 1);
    REQUIRE(root_session.domain_interface_count == 0);
    using Args = decltype(ArgumentsOf(&IClientSession::OpenManager));
    const auto in = GetReplyInLayout<Args>(true);
    REQUIRE(in.cmif_raw_data_size == 0x80);
    REQUIRE(in.copy_handle_count == 2);
    REQUIRE(in.move_handle_count == 0);
    const auto domain = GetReplyOutLayout<Args>(true);
    REQUIRE(domain.cmif_raw_data_size == 4);
    REQUIRE(domain.copy_handle_count == 1);
    REQUIRE(domain.domain_interface_count == 1);
    REQUIRE(domain.move_handle_count == 0);
    const auto session = GetReplyOutLayout<Args>(false);
    REQUIRE(session.move_handle_count == 1);
    REQUIRE(session.domain_interface_count == 0);
    using InstanceArgs = decltype(ArgumentsOf(&IClientSession::GetInstanceSize));
    STATIC_REQUIRE(ArgumentTraits<std::tuple_element_t<1, InstanceArgs>>::Type == ArgumentType::InBuffer);
    STATIC_REQUIRE(std::tuple_element_t<1, InstanceArgs>::Attr == (BufferAttr_In | BufferAttr_HipcPointer));
    using TaskArgs = decltype(ArgumentsOf(&IHardwareAudioCodecManagerSession::Execute));
    STATIC_REQUIRE(std::tuple_element_t<0, TaskArgs>::Attr == (BufferAttr_In | BufferAttr_HipcAutoSelect));
}

TEST_CASE("hwacod real CMIF scalar serializer and domain staging need no fake handles", "[hwacod]") {
    ScopedSystemTestContext context;
    Core::System system;
    Core::Memory::Memory memory{system};
    auto tags = std::make_shared<HardwareAudioCodecTags>();
    std::weak_ptr<IClientSession> weak;
    std::weak_ptr<IClientSession> root_weak;
    {
        HLERequestContext ctx{system.Kernel(), memory, nullptr, nullptr};
        OutTemporaryBuffers temporary{};
        using OpenArgs = decltype(ArgumentsOf(&IClientSession::OpenManager));
        using Raw = std::tuple<std::tuple_element_t<3, OpenArgs>, std::tuple_element_t<4, OpenArgs>,
                               std::tuple_element_t<5, OpenArgs>, std::tuple_element_t<6, OpenArgs>,
                               std::tuple_element_t<7, OpenArgs>>;
        std::array<u8, 0x80> raw{};
        const auto layout = Layout();
        const std::array<u64, 4> values{8192, 0x12345000, 16384, 7};
        std::memcpy(raw.data(), &layout, sizeof(layout));
        std::memcpy(raw.data() + 0x60, values.data(), sizeof(values));
        Raw parsed{};
        ReadInArgument<Raw>(true, parsed, raw.data(), ctx, temporary);
        REQUIRE(std::get<0>(parsed).io_count == layout.io_count);
        REQUIRE(std::get<1>(parsed) == values[0]);
        REQUIRE(std::get<2>(parsed) == values[1]);
        REQUIRE(std::get<3>(parsed) == values[2]);
        REQUIRE(std::get<4>(parsed) == values[3]);
        using Outputs = std::tuple<Out<u32>, OutCopyHandle<Kernel::KReadableEvent>,
                                   Out<SharedPointer<IClientSession>>>;
        std::tuple<AutoOut<u32>, AutoOut<Kernel::KReadableEvent*>,
                   AutoOut<SharedPointer<IClientSession>>> output{};
        std::get<0>(output).raw = 0x1234;
        std::get<2>(output).raw = std::make_shared<IClientSession>(system, tags);
        weak = std::get<2>(output).raw;
        std::array<u8, 16> serialized{};
        serialized.fill(0xcd);
        WriteOutArgument<Outputs>(true, output, serialized.data(), ctx, temporary);
        u32 tag{};
        std::memcpy(&tag, serialized.data(), sizeof(tag));
        REQUIRE(tag == 0x1234);
        REQUIRE(std::ranges::all_of(std::span{serialized}.subspan(4), [](u8 value) { return value == 0xcd; }));
        std::get<2>(output).raw.reset();
        REQUIRE_FALSE(weak.expired());
        using RootArgs = decltype(ArgumentsOf(&IHardwareOpusDecoderManager::GetClientSession));
        std::tuple<UnwrapArg<std::tuple_element_t<0, RootArgs>>::Type> root_output{};
        std::get<0>(root_output).raw = std::make_shared<IClientSession>(system, tags);
        root_weak = std::get<0>(root_output).raw;
        serialized.fill(0xcd);
        WriteOutArgument<RootArgs>(true, root_output, serialized.data(), ctx, temporary);
        REQUIRE(std::ranges::all_of(serialized, [](u8 value) { return value == 0xcd; }));
        std::get<0>(root_output).raw.reset();
        REQUIRE_FALSE(root_weak.expired());
    }
    REQUIRE(weak.expired());
    REQUIRE(root_weak.expired());
}

TEST_CASE("hwacod tags remain unique while the shared owner outlives clients", "[hwacod]") {
    auto root = std::make_shared<HardwareAudioCodecTags>();
    auto child = root;
    u16 first{}, second{};
    REQUIRE(root->Acquire(first).IsSuccess());
    REQUIRE(child->Acquire(second).IsSuccess());
    REQUIRE(first != 0);
    REQUIRE(second != 0);
    REQUIRE(first != second);
    root.reset();
    child->Release(first);
    child->Release(second);
    u16 third{};
    REQUIRE(child->Acquire(third).IsSuccess());
    child->Release(third);
}
