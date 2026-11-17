// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 14.3 (MD): video_core/compute_entry_class.h, the table of what a compute engine entry can do to
// guest memory, against the method paths of engines/kepler_compute.cpp. Run by tools/frame-stats-harness.

#include <array>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "video_core/compute_entry_class.h"

namespace {
namespace C = VideoCommon::ComputeEntryClass;
using C::Class;
using C::Mode;
} // namespace

TEST_CASE("Compute entry class: native QMD actions launch only when they schedule", "[compute-entry-class]") {
    CHECK(C::Of(Mode::Native, 0xae, 0xffffffff) == Class::Other);
    CHECK(C::Of(Mode::Native, 0xaf, 0) == Class::Other);
    CHECK(C::Of(Mode::Native, 0xaf, 1) == Class::Other);
    CHECK(C::Of(Mode::Native, 0xaf, 2) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0xaf, 3) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0xb0, 0) == Class::Other);
    CHECK(C::Of(Mode::Native, 0xb0, 1) == Class::Other);
    CHECK(C::Of(Mode::Native, 0xb0, 0x11) == Class::Other); // only the low four bits are the action
    CHECK(C::Of(Mode::Native, 0xb0, 2) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0xb0, 3) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0xb0, 15) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0x107, 0) == Class::Launch); // the inline QMD writes 256 bytes and may schedule
    CHECK(C::Of(Mode::Native, 0xe00, 0) == Class::Launch); // a macro on the back may emit a launch
    CHECK(C::Of(Mode::Native, 0xfff, 0) == Class::Launch);
    CHECK(C::Of(Mode::Native, 0x1000, 0) == Class::Other); // refused
}

TEST_CASE("Compute entry class: the inline upload, the report and the registers", "[compute-entry-class]") {
    for (const Mode mode : {Mode::Native, Mode::Legacy}) {
        CHECK(C::Of(mode, 0x6c, 0) == Class::UploadData);
        CHECK(C::Of(mode, 0x6d, 0x1234) == Class::UploadData);
        CHECK(C::Of(mode, 0x6c3, 0) == Class::Report);
        CHECK(C::Of(mode, 0x6c2, 0) == Class::Other); // the report's address and payload are registers
        CHECK(C::Of(mode, 0x6b, 0) == Class::Other);
        CHECK(C::Of(mode, 0x6e, 0) == Class::Other);
        CHECK(C::Of(mode, 0x45, 0) == Class::Other); // macro code and bindings
        CHECK(C::Of(mode, 0x48, 0) == Class::Other);
        CHECK(C::Of(mode, 0xad, 0) == Class::Other); // the QMD address
        CHECK(C::Of(mode, 0x582, 0) == Class::Other);
    }
}

TEST_CASE("Compute entry class: the older class launches on every write of launch", "[compute-entry-class]") {
    CHECK(C::Of(Mode::Legacy, 0xaf, 0) == Class::Launch);
    CHECK(C::Of(Mode::Legacy, 0xae, 0) == Class::Other);
    CHECK(C::Of(Mode::Legacy, 0xb0, 3) == Class::Other);
    CHECK(C::Of(Mode::Legacy, 0x107, 0) == Class::Other);
    CHECK(C::Of(Mode::Legacy, 0xcf7, 0) == Class::Other);
    CHECK(C::Of(Mode::Legacy, 0xcf8, 0) == Class::Other); // past the register file: refused
    CHECK(C::Of(Mode::Legacy, 0xe00, 0) == Class::Other);
}

TEST_CASE("Compute entry class: an entry of several words takes the strongest", "[compute-entry-class]") {
    const std::array<std::uint32_t, 3> no_launch{0, 1, 0};
    const std::array<std::uint32_t, 3> one_launch{0, 2, 1};
    CHECK(C::OfEntry(Mode::Native, 0xaf, no_launch.data(), no_launch.size()) == Class::Other);
    CHECK(C::OfEntry(Mode::Native, 0xaf, one_launch.data(), one_launch.size()) == Class::Launch);
    CHECK(C::OfEntry(Mode::Native, 0xaf, one_launch.data(), 1) == Class::Other); // only the words of the entry
    CHECK(C::OfEntry(Mode::Native, 0x6d, no_launch.data(), no_launch.size()) == Class::UploadData);
    CHECK(C::OfEntry(Mode::Native, 0x6d, no_launch.data(), 0) == Class::Other);
    CHECK(C::Stronger(Class::Report, Class::UploadData) == Class::UploadData);
    CHECK(C::Stronger(Class::Other, Class::Report) == Class::Report);
    CHECK(C::Stronger(Class::Launch, Class::Other) == Class::Launch);
}
