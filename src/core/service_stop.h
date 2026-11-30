// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace Core {

/// Runs a stop exactly once (docs/critical-path-study.md 10.14): Service::ServerManager::Stop and
/// Service::VI::Conductor::Stop are called by the shutdown's phase 1 and again by their destructors. The first call runs
/// `stop`; every later call returns false without running it. A call that arrives while another thread is still inside
/// `stop` waits for it to finish, so "Run returned" always means "the threads are stopped": a second stop that returned
/// early would let its caller free what the first one is still joining. `stop` must not call Run on the same object.
class StopOnce {
public:
    template <typename Stop>
    bool Run(Stop&& stop) {
        std::scoped_lock lock{mutex};
        if (done) {
            return false;
        }
        stop();
        done = true;
        return true;
    }

    [[nodiscard]] bool Done() {
        std::scoped_lock lock{mutex};
        return done;
    }

private:
    std::mutex mutex;
    bool done{};
};

/// Whether a new service server may still run (docs/critical-path-study.md 10.14). Kernel::KernelCore closes it when
/// phase 1 stops the service threads (StopServiceThreads) and opens it again when the next session's kernel starts. A
/// server that asks while closed is refused and counted, never run with nobody left to stop it (AGENTS.md 5.1).
/// Not synchronized: the caller holds the lock that guards the server list.
class ServiceAdmission {
public:
    /// True: the server may run. False: refused, and the refusal is counted.
    bool Admit() {
        if (closed) {
            ++rejected;
            return false;
        }
        return true;
    }

    void Close() {
        closed = true;
    }

    /// A new session: servers run again, and the count starts from zero.
    void Open() {
        closed = false;
        rejected = 0;
    }

    [[nodiscard]] bool Closed() const {
        return closed;
    }

    [[nodiscard]] std::uint64_t Rejected() const {
        return rejected;
    }

private:
    bool closed{};
    std::uint64_t rejected{};
};

/// A wake whose waker may already be gone (docs/critical-path-study.md 10.16). AudioCore::Renderer::System::Stop (Auto
/// mode) waits on it for the AudioRenderSystemManager thread, which sets it on its next cycle once the system is
/// inactive. Set, Reset and Wait are Common::Event's (auto-reset: a Wait consumes the Set). Terminate is sticky: after
/// the manager thread is joined for good (SystemManager::Stop, shutdown phase 1), every Wait returns at once, a second
/// one after a Start included, and Reset does not undo it; a session destroyed after phase 4 never waits for a thread
/// that is gone.
class TerminateLatch {
public:
    void Set() {
        std::scoped_lock lock{mutex};
        set = true;
        cv.notify_all();
    }

    void Reset() {
        std::scoped_lock lock{mutex};
        set = false;
    }

    void Terminate() {
        std::scoped_lock lock{mutex};
        terminated = true;
        cv.notify_all();
    }

    void Wait() {
        std::unique_lock lock{mutex};
        cv.wait(lock, [this] { return set || terminated; });
        set = false;
    }

    [[nodiscard]] bool Terminated() {
        std::scoped_lock lock{mutex};
        return terminated;
    }

private:
    std::mutex mutex;
    std::condition_variable cv;
    bool set{};
    bool terminated{};
};

/// The once-only shutdown stop of a registry whose thread serves registered waiters (docs/critical-path-study.md 10.16:
/// AudioCore::Renderer::SystemManager::Stop). The caller holds the lock that guards `admission` and the registrations.
/// The first call closes the admission (a later registration is refused and counted), stops the threads, then
/// terminates the waiters still registered; it returns true. Every later call returns false and does nothing. The
/// admission is not opened again: the registry lives for one emulation session.
template <typename StopThreads, typename TerminateWaiters>
bool StopRegistry(ServiceAdmission& admission, StopThreads&& stop_threads, TerminateWaiters&& terminate_waiters) {
    if (admission.Closed()) {
        return false;
    }
    admission.Close();
    stop_threads();
    terminate_waiters();
    return true;
}

} // namespace Core
