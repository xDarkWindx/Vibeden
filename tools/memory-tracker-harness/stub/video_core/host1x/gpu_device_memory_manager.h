// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Stand-in for video_core/host1x/gpu_device_memory_manager.h: the real WordManager/MemoryTracker headers only need
// the device page size from it, so the tracker cases compile and run outside the emulator.
#pragma once
#include <cstddef>
#include "common/common_types.h"
namespace Core { constexpr std::size_t DEVICE_PAGEBITS = 12ULL; constexpr std::size_t DEVICE_PAGESIZE = 1ULL << DEVICE_PAGEBITS; }
