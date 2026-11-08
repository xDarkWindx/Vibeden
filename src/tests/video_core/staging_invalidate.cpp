// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Inventory 7.7.4/7.7.5: the immutable invalidation descriptor and InvalidateForRead are the production
// header (video_core/staging_invalidate.h); only the Vulkan call and the fatal path are fakes.
#include <atomic>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include "video_core/download_staging.h"
#include "video_core/staging_invalidate.h"

namespace {
using Mem = std::uintptr_t; // stands for VkDeviceMemory (a pointer-sized handle on 64-bit)
using Facts = VideoCommon::AllocationFacts<Mem>;
using Desc = VideoCommon::InvalidateDescriptor<Mem>;
using State = Desc::State;

constexpr Mem kMemory = 0x1000;

Facts Block(std::uint64_t offset, std::uint64_t size, std::uint64_t block_size, bool coherent = false) {
    return {.memory = kMemory, .offset = offset, .size = size, .block_size = block_size, .memory_type = 7,
            .dedicated = false, .host_visible = true, .coherent = coherent};
}

Facts Dedicated(std::uint64_t size, bool coherent = false) {
    return {.memory = kMemory, .offset = 0, .size = size, .block_size = size, .memory_type = 3,
            .dedicated = true, .host_visible = true, .coherent = coherent};
}

struct Call {
    Mem memory;
    std::uint64_t offset;
    std::uint64_t size;
};

/// In-process fake: a fatal path throws so the case can observe it.
struct FakeApi {
    std::vector<Call> calls;
    std::int64_t result = 0;
    std::atomic<int>* pool_probes = nullptr; // the real code must never reach for the pool

    std::int64_t InvalidateRange(Mem memory, std::uint64_t offset, std::uint64_t size) {
        calls.push_back({memory, offset, size});
        return result;
    }
    [[noreturn]] void Fatal(const char* what, std::int64_t code) {
        throw std::runtime_error(std::string{what} + " code=" + std::to_string(code));
    }
    // Only a mutant that searches the pool again calls this (tools/staging-invalidate mutants).
    void ProbePool(Mem) {
        if (pool_probes != nullptr) {
            pool_probes->fetch_add(1);
        }
    }
};

#if !defined(_WIN32)
constexpr int kFatalStatus = 86;

struct DeathApi {
    std::int64_t result = 0;
    std::int64_t InvalidateRange(Mem, std::uint64_t, std::uint64_t) {
        return result;
    }
    [[noreturn]] void Fatal(const char* what, std::int64_t code) {
        const std::string text = "FATAL: " + std::string{what} + " code=" + std::to_string(code) + "\n";
        (void)!write(2, text.data(), text.size());
        _exit(kFatalStatus);
    }
    void ProbePool(Mem) {}
};

struct Death {
    bool exited = false;
    int status = -1;
    std::string diagnostic;
};

/// Runs `body` in a child process and reports how it ended. A signal is never a "fatal declared" exit.
template <class Body>
Death RunDying(Body&& body) {
    int fds[2];
    REQUIRE(pipe(fds) == 0);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], 2);
        body();
        _exit(0);
    }
    close(fds[1]);
    Death death;
    char buf[256];
    for (ssize_t n; (n = read(fds[0], buf, sizeof buf)) > 0;) {
        death.diagnostic.append(buf, static_cast<size_t>(n));
    }
    close(fds[0]);
    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    death.exited = WIFEXITED(status);
    death.status = death.exited ? WEXITSTATUS(status) : WTERMSIG(status);
    return death;
}
#endif
} // namespace

TEST_CASE("staging invalidate: coherent memory calls nothing", "[invalidate]") {
    const auto d = VideoCommon::MakeInvalidateDescriptor(Block(256, 100, 4096, true), 64);
    REQUIRE(d.state == State::Coherent);
    REQUIRE(d.memory_type == 7);
    FakeApi api;
    VideoCommon::InvalidateForRead(d, api);
    REQUIRE(api.calls.empty());
}

TEST_CASE("staging invalidate: non-coherent suballocation uses the absolute offset", "[invalidate]") {
    // offset 256 inside the memory object, 100 bytes, atom 64: [256, 384) of the VkDeviceMemory.
    const auto d = VideoCommon::MakeInvalidateDescriptor(Block(256, 100, 4096), 64);
    REQUIRE(d.state == State::NonCoherent);
    REQUIRE(d.memory == kMemory);
    REQUIRE(d.offset == 256);
    REQUIRE(d.size == 128);
    FakeApi api;
    VideoCommon::InvalidateForRead(d, api);
    REQUIRE(api.calls.size() == 1);
    REQUIRE(api.calls[0].memory == kMemory);
    REQUIRE(api.calls[0].offset == 256);
    REQUIRE(api.calls[0].size == 128);
}

TEST_CASE("staging invalidate: size that is a multiple of the atom is kept", "[invalidate]") {
    const auto d = VideoCommon::MakeInvalidateDescriptor(Block(512, 256, 4096), 128);
    REQUIRE(d.state == State::NonCoherent);
    REQUIRE((d.offset == 512 && d.size == 256));
}

TEST_CASE("staging invalidate: last allocation of the block is clamped to the end of the object", "[invalidate]") {
    // 3840 + 256 would pass the 4000-byte object: the range ends at the object, which Vulkan allows.
    const auto d = VideoCommon::MakeInvalidateDescriptor(Block(3840, 120, 4000), 256);
    REQUIRE(d.state == State::NonCoherent);
    REQUIRE(d.offset == 3840);
    REQUIRE(d.size == 160);
    // Exactly at the end with an atom multiple: not clamped further.
    const auto e = VideoCommon::MakeInvalidateDescriptor(Block(3968, 100, 4096), 64);
    REQUIRE((e.offset == 3968 && e.size == 128));
}

TEST_CASE("staging invalidate: dedicated allocation", "[invalidate]") {
    const auto odd = VideoCommon::MakeInvalidateDescriptor(Dedicated(1000), 64);
    REQUIRE(odd.state == State::NonCoherent);
    REQUIRE((odd.offset == 0 && odd.size == 1000)); // rounds to 1024, clamped to the 1000-byte object
    const auto even = VideoCommon::MakeInvalidateDescriptor(Dedicated(1024), 64);
    REQUIRE((even.offset == 0 && even.size == 1024));
    REQUIRE(VideoCommon::MakeInvalidateDescriptor(Dedicated(1000, true), 64).state == State::Coherent);
}

TEST_CASE("staging invalidate: facts that break the allocator rules give no descriptor", "[invalidate]") {
    auto absent = [](Facts f, std::uint64_t atom = 64) {
        return VideoCommon::MakeInvalidateDescriptor(f, atom).state == State::Absent;
    };
    auto not_mapped = Block(0, 64, 4096);
    not_mapped.host_visible = false;
    REQUIRE(absent(not_mapped));
    auto null_memory = Block(0, 64, 4096);
    null_memory.memory = 0;
    REQUIRE(absent(null_memory));
    REQUIRE(absent(Block(0, 0, 4096)));
    REQUIRE(absent(Block(0, 64, 0)));
    REQUIRE(absent(Block(4096, 64, 4096)));       // allocation past the object
    REQUIRE(absent(Block(4090, 64, 4096)));       // allocation spills over the end
    REQUIRE(absent(Block(32, 64, 4096), 64));      // not atom aligned: another owner could share the line
    REQUIRE(absent(Block(0, 64, 4096), 0));        // atom 0
    REQUIRE(absent(Block(0, 64, 4096), 48));       // atom not a power of two
    REQUIRE(absent(Block(0, UINT64_MAX - 10, UINT64_MAX), 64)); // rounding overflows
    auto dedicated_offset = Dedicated(128);
    dedicated_offset.offset = 64;
    REQUIRE(absent(dedicated_offset));
    auto dedicated_block = Dedicated(128);
    dedicated_block.block_size = 4096;
    REQUIRE(absent(dedicated_block));
}

TEST_CASE("staging invalidate: a copied or sliced ref keeps the allocation's descriptor", "[invalidate]") {
    // The ref's own offset/span are positions inside the buffer, never the memory offset.
    struct Ref {
        std::uint64_t offset = 0;
        std::span<std::uint8_t> mapped_span;
        Desc invalidate;
    };
    struct Runtime {
        FakeApi api;
        std::string trace;
        void InvalidateStaging(const Ref& ref) {
            trace += "invalidate ";
            VideoCommon::InvalidateForRead(ref.invalidate, api);
        }
    } runtime;
    std::vector<std::uint8_t> data(512);
    Ref ref{0, data, VideoCommon::MakeInvalidateDescriptor(Block(1024, 512, 8192), 64)};
    Ref sliced = ref;
    sliced.offset = 192;
    sliced.mapped_span = sliced.mapped_span.subspan(192);
    const auto span = VideoCommon::ReadDownload(runtime, sliced, [&] { runtime.trace += "wait "; });
    REQUIRE(runtime.trace == "wait invalidate ");
    REQUIRE(span.size() == 320);
    REQUIRE(runtime.api.calls.size() == 1);
    REQUIRE(runtime.api.calls[0].offset == 1024); // not 1024 + 192, not 192
    REQUIRE(runtime.api.calls[0].size == 512);
}

TEST_CASE("staging invalidate: absent descriptor and API failure are fatal in-process", "[invalidate]") {
    FakeApi api;
    REQUIRE_THROWS_WITH(VideoCommon::InvalidateForRead(Desc{}, api), Catch::Matchers::ContainsSubstring("absent"));
    REQUIRE(api.calls.empty());
    api.result = -4;
    const auto d = VideoCommon::MakeInvalidateDescriptor(Block(0, 64, 4096), 64);
    REQUIRE_THROWS_WITH(VideoCommon::InvalidateForRead(d, api), Catch::Matchers::ContainsSubstring("code=-4"));
    Desc inconsistent = d;
    inconsistent.size = 0;
    api.result = 0;
    REQUIRE_THROWS_WITH(VideoCommon::InvalidateForRead(inconsistent, api),
                        Catch::Matchers::ContainsSubstring("inconsistent"));
}

#if !defined(_WIN32)
TEST_CASE("staging invalidate: absent descriptor kills the process with the declared status", "[invalidate][death]") {
    const auto death = RunDying([] {
        DeathApi api;
        VideoCommon::InvalidateForRead(Desc{}, api);
    });
    REQUIRE(death.exited);
    REQUIRE(death.status == kFatalStatus);
    REQUIRE(death.diagnostic.find("descriptor is absent") != std::string::npos);
}

TEST_CASE("staging invalidate: a failing VkResult kills the process with the declared status", "[invalidate][death]") {
    const auto death = RunDying([] {
        DeathApi api;
        api.result = -4; // VK_ERROR_DEVICE_LOST
        VideoCommon::InvalidateForRead(VideoCommon::MakeInvalidateDescriptor(Block(0, 64, 4096), 64), api);
    });
    REQUIRE(death.exited);
    REQUIRE(death.status == kFatalStatus);
    REQUIRE(death.diagnostic.find("vkInvalidateMappedMemoryRanges failed") != std::string::npos);
    REQUIRE(death.diagnostic.find("code=-4") != std::string::npos);
}

TEST_CASE("staging invalidate: a successful call does not die", "[invalidate][death]") {
    const auto death = RunDying([] {
        DeathApi api;
        VideoCommon::InvalidateForRead(VideoCommon::MakeInvalidateDescriptor(Block(0, 64, 4096), 64), api);
    });
    REQUIRE(death.exited);
    REQUIRE(death.status == 0);
    REQUIRE(death.diagnostic.empty());
}
#endif

TEST_CASE("staging invalidate: a deferred ref stays usable while the pool vector churns", "[invalidate][threads]") {
    // Stand-in for the pool: a plain vector, mutated without any lock by the "preparation" thread. The
    // "fence" thread owns only a copy of the ref and must never touch the vector (TSan would report it,
    // and ProbePool counts it deterministically).
    struct Entry {
        Desc descriptor;
        bool deferred = false;
    };
    std::vector<Entry> entries;
    entries.push_back({VideoCommon::MakeInvalidateDescriptor(Block(256, 100, 4096), 64), true});
    const Desc ref = entries[0].descriptor; // the ref returned by Request(deferred = true)

    std::atomic<bool> stop{false};
    std::atomic<int> probes{0};
    std::thread preparation([&] {
        for (int i = 0; i < 4000 && !stop.load(); ++i) {
            entries.push_back({VideoCommon::MakeInvalidateDescriptor(Block(64 * (i % 32), 64, 4096), 64), false});
            if (entries.size() > 64) {
                entries.erase(entries.begin() + 1, entries.begin() + 33); // keeps the deferred entry, as ReleaseLevel does
            }
        }
    });
    FakeApi api;
    api.pool_probes = &probes;
    for (int i = 0; i < 4000; ++i) {
        VideoCommon::InvalidateForRead(ref, api);
    }
    stop = true;
    preparation.join();
    REQUIRE(probes.load() == 0);
    REQUIRE(api.calls.size() == 4000);
    for (const Call& call : api.calls) {
        REQUIRE((call.memory == kMemory && call.offset == 256 && call.size == 128));
    }
}
