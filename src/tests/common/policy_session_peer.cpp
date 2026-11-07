// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/policy_registry.h"
#include "tests/common/policy_session_peer.h"

// A second translation unit must observe the same object, not just equal defaults.
const Core::Policy::Snapshot* PolicySessionPeer() {
    return &Core::Policy::Session();
}
