// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace VideoCommon {
// The wait may be empty only when the caller already owns a completed fence (async pop).
// Keep the CPU visibility operation next to the first access, shared by all cache runtimes.
template <class Runtime, class Ref, class Wait>
auto ReadDownload(Runtime& runtime, const Ref& ref, Wait&& wait) {
    wait();
    runtime.InvalidateStaging(ref);
    return ref.mapped_span;
}
} // namespace VideoCommon
