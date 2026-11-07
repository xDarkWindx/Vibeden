// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>

namespace Core::Policy {
struct Snapshot;
}
const Core::Policy::Snapshot* PolicySessionPeer();

std::size_t PolicyPeerGrainBytes();

bool PolicyPeerMerge();
