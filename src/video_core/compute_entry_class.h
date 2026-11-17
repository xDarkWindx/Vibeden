// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

// docs/draw-path-plan.md 14.3 (MD): what an entry to the compute engine (KeplerCompute) can do to guest memory, by its
// method, so that a macro memory read need not treat every compute entry as a dispatch. Pure (no engine include): the
// split's front classifies what it sends, the tests run THE table (src/tests/video_core/compute_entry_class.cpp).
// Today it only feeds statistics (the MD what-if line); a later rule change can reuse it. Each class cites the code of
// engines/kepler_compute.cpp it mirrors; when that code changes, this table must follow.
namespace VideoCommon::ComputeEntryClass {

/// Ordered from the strongest effect to the weakest: an entry of several words takes the strongest of its words.
enum class Class : std::uint8_t {
    Launch,     ///< makes the back launch or schedule a dispatch (writes that only the back knows)
    UploadData, ///< the inline upload's exec or data method: writes guest memory at the upload's destination
    Report,     ///< the report semaphore (a small write at a known address)
    Other,      ///< registers, macro code and bindings, methods that write no guest memory
    Count,
};
inline constexpr std::size_t ClassCount = static_cast<std::size_t>(Class::Count);

/// Which of KeplerCompute's two method paths runs the entry on the back: native (ProcessNativeMethod, a channel with the
/// native macro context) or the older class (CallMethod).
enum class Mode : std::uint8_t { Native, Legacy };

inline constexpr std::uint32_t ExecUpload = 0x6c;   ///< KEPLER_COMPUTE_REG_INDEX(exec_upload)
inline constexpr std::uint32_t DataUpload = 0x6d;   ///< KEPLER_COMPUTE_REG_INDEX(data_upload)
inline constexpr std::uint32_t QmdAction0 = 0xae;   ///< native QMD control: never schedules
inline constexpr std::uint32_t LaunchMethod = 0xaf; ///< legacy `launch`; native QMD control (bit 1 schedules)
inline constexpr std::uint32_t QmdAction2 = 0xb0;   ///< native QMD control (action > 1 schedules)
inline constexpr std::uint32_t InlineQmd = 0x107;   ///< native inline QMD: writes 256 bytes, may schedule
inline constexpr std::uint32_t ReportSemaphoreD = 0x6c3; ///< the report semaphore's trigger (SET_REPORT_SEMAPHORE_D)
inline constexpr std::uint32_t MacroStart = 0xe00;  ///< the macro methods start here
inline constexpr std::uint32_t NativeMethods = 0x1000; ///< ProcessNativeMethod refuses methods from here on

[[nodiscard]] constexpr Class Stronger(Class a, Class b) {
    return static_cast<std::uint8_t>(a) < static_cast<std::uint8_t>(b) ? a : b;
}

/// The native path, ProcessNativeMethod (kepler_compute.cpp).
[[nodiscard]] constexpr Class OfNative(std::uint32_t method, std::uint32_t argument) {
    if (method >= NativeMethods) {
        return Class::Other; // refused with an error, nothing runs
    }
    if (method >= MacroStart) {
        // A macro run on the back (only when the front does not run the compute macros): its emits may launch.
        return Class::Launch;
    }
    switch (method) {
    case InlineQmd:
        return Class::Launch; // writes the QMD (256 bytes) and schedules it unless its control says not to
    case QmdAction0:
        return Class::Other;
    case LaunchMethod:
        return (argument & 2) != 0 ? Class::Launch : Class::Other;
    case QmdAction2:
        return (argument & 15) > 1 ? Class::Launch : Class::Other;
    case ExecUpload:
    case DataUpload:
        return Class::UploadData; // ProcessNativeMethod returns false: CallMethod runs ProcessExec / ProcessData
    case ReportSemaphoreD:
        return Class::Report;
    default:
        return Class::Other; // a register (incl. macro code and bindings, 0x45..0x48)
    }
}

/// The older class's path, CallMethod (kepler_compute.cpp). Methods past its register file are refused there with an
/// error; none of them is in the switch, so they fall to Other.
[[nodiscard]] constexpr Class OfLegacy(std::uint32_t method) {
    switch (method) {
    case LaunchMethod:
        return Class::Launch; // ProcessLaunch
    case ExecUpload:
    case DataUpload:
        return Class::UploadData;
    case ReportSemaphoreD:
        return Class::Report;
    default:
        return Class::Other;
    }
}

/// One word of an entry.
[[nodiscard]] constexpr Class Of(Mode mode, std::uint32_t method, std::uint32_t argument) {
    return mode == Mode::Native ? OfNative(method, argument) : OfLegacy(method);
}

/// An entry of `count` words to one method (a single write, or a non-incrementing run): the strongest of its words.
/// No word (count 0): Other.
[[nodiscard]] constexpr Class OfEntry(Mode mode, std::uint32_t method, const std::uint32_t* words, std::size_t count) {
    Class result = Class::Other;
    for (std::size_t index = 0; index < count; ++index) {
        result = Stronger(result, Of(mode, method, words[index]));
    }
    return result;
}

} // namespace VideoCommon::ComputeEntryClass
