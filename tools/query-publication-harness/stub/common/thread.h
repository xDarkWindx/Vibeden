// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace Common {
enum class ThreadPriority { High };
inline void SetCurrentThreadName(const char*) {}
inline void SetCurrentThreadPriority(ThreadPriority) {}
inline void SetCurrentThreadToPerformanceCores() {}
} // namespace Common
