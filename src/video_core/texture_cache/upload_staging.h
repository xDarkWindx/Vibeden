// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Inventory 7.11-B4 (docs/gpu-contract-inventory.md 7.11.14, 7.11.15): the input staging buffer of
// a texture upload is held from before the guest read until its last use has been recorded.
//
// A staging buffer taken without deferral is stamped with the current tick when it is handed out.
// The guest read that follows can flush a GPU-modified buffer and wait for the GPU (buffer cache
// download, runtime Finish), so that tick may complete before the upload records the commands
// that read the staging buffer, in a later tick. A request in between would then find the buffer
// free and overwrite it while those commands are pending. Requested deferred, the buffer is not
// handed out again until it is given back, and the give-back stamps the tick current after its
// last use, on every exit path.

#pragma once

#include <cstddef>
#include <utility>

namespace VideoCommon {

template <class Runtime>
class DeferredUploadStaging {
public:
    using Ref = decltype(std::declval<Runtime&>().UploadStagingBuffer(std::size_t{}, true));

    DeferredUploadStaging(Runtime& runtime_, std::size_t size)
        : runtime{runtime_}, ref{runtime_.UploadStagingBuffer(size, true)} {}

    ~DeferredUploadStaging() {
        runtime.FreeDeferredStagingBuffer(ref);
    }

    DeferredUploadStaging(const DeferredUploadStaging&) = delete;
    DeferredUploadStaging& operator=(const DeferredUploadStaging&) = delete;

    [[nodiscard]] Ref& Get() noexcept {
        return ref;
    }

private:
    Runtime& runtime;
    Ref ref;
};

} // namespace VideoCommon
