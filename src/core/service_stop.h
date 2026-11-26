// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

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

} // namespace Core
