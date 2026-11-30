// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace Settings {
inline bool safe_dma{};
inline bool IsDMALevelDefault() { return false; }
inline bool IsDMALevelSafe() { return safe_dma; }
inline bool IsGPULevelHigh() { return false; }
// ReleasesLandAtOnce (puller.cpp): the fence behaviour of the accuracy level. The harness runs the Default one at Low.
inline bool IsGPUFenceBehaviorDefault() { return true; }
inline bool IsGPUFenceBehaviorBalanced() { return false; }
inline bool IsGPUFenceBehaviorAccurate() { return false; }
enum class RendererBackend { Vulkan };
template<class T> struct Value { T value{}; T GetValue() const { return value; } };
inline struct { Value<bool> sync_memory_operations; Value<RendererBackend> renderer_backend; } values;
}
