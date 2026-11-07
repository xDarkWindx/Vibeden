// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/gpu_dirty_memory_manager.h"
#include "core/policy_registry.h"
#include "tests/common/policy_session_peer.h"
#include "video_core/held_write_merge.h"

// A second translation unit must observe the same object, not just equal defaults.
const Core::Policy::Snapshot* PolicySessionPeer() {
    return &Core::Policy::Session();
}

std::size_t PolicyPeerGrainBytes() {
    return Core::DirtyGrainBytes(Core::SessionDirtyGrain());
}

bool PolicyPeerMerge() {
    return VideoCommon::SessionHeldWriteMerge();
}
