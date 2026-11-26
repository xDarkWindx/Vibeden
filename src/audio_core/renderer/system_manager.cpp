// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <chrono>

#include "audio_core/adsp/adsp.h"
#include "audio_core/audio_core.h"
#include "audio_core/renderer/system_manager.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/core_timing.h"

namespace AudioCore::Renderer {

SystemManager::SystemManager(Core::System& core_)
    : core{core_}, audio_renderer{core.AudioCore().ADSP().AudioRenderer()} {}

SystemManager::~SystemManager() {
    Stop();
}

void SystemManager::InitializeUnsafe() {
    if (!active) {
        active = true;
        audio_renderer.Start();
        thread = std::jthread([this](std::stop_token stop_token) {
            Common::SetCurrentThreadName("AudioRenderSystemManager");
            Common::SetCurrentThreadPriority(Common::ThreadPriority::High);
            while (active && !stop_token.stop_requested()) {
                {
                    std::scoped_lock l{mutex1};
                    for (auto system : systems)
                        system->SendCommandToDsp();
                }
                audio_renderer.Signal();
                audio_renderer.Wait();
            }
        });
    }
}

void SystemManager::Stop() {
    // The thread takes mutex1 only, never mutex2: joining it under mutex2 cannot deadlock. An Add or Remove from a
    // service thread waits for the stop, then finds the admission closed or the thread already gone.
    std::scoped_lock l2{mutex2};
    const bool stopped = Core::StopRegistry(
        admission, [this] { StopThreadsUnsafe(); },
        [this] {
            // A System::Stop parked on a service thread (Remove path), or one run by a session destroyed after
            // shutdown phase 4, would wait for a SendCommandToDsp that no thread will run again.
            std::scoped_lock l{mutex1};
            for (auto system : systems) {
                system->NotifyTerminated();
            }
        });
    if (stopped) {
        LOG_INFO(Service_Audio, "[SessionLifecycle] audio renderer manager stopped, {} render system(s) still registered",
                 systems.size());
    }
}

void SystemManager::StopThreadsUnsafe() {
    if (active) {
        active = false;
        thread.request_stop();
        thread.join();
        audio_renderer.Stop();
    }
}

bool SystemManager::Add(System& system_) {
    std::scoped_lock l2{mutex2};
    if (!admission.Admit()) {
        // Never silent (AGENTS.md 5.1): the renderer stopped for good in shutdown phase 1; the session gets
        // ResultOutOfSessions from Renderer::Initialize.
        LOG_WARNING(Service_Audio,
                    "[SessionLifecycle] audio render system refused: the manager stopped for shutdown ({} refused)",
                    admission.Rejected());
        return false;
    }
    if (systems.size() + 1 > MaxRendererSessions) {
        LOG_ERROR(Service_Audio, "Maximum AudioRenderer Systems active, cannot add more!");
        return false;
    }
    {
        std::scoped_lock l{mutex1};
        if (systems.empty())
            InitializeUnsafe();
    }
    systems.push_back(&system_);
    return true;
}

bool SystemManager::Remove(System& system_) {
    std::scoped_lock l2{mutex2};
    {
        std::scoped_lock l{mutex1};
        if (systems.remove(&system_) == 0) {
            LOG_ERROR(Service_Audio, "Failed to remove a render system, it was not found in the list!");
            return false;
        }
    }

    if (systems.empty())
        StopThreadsUnsafe();
    return true;
}

} // namespace AudioCore::Renderer
