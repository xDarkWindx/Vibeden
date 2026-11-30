// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <type_traits>

#include "video_core/macro_turing.h"

namespace {
std::size_t allocations{};
using Tegra::MemoryReadView;
using Word = Tegra::TuringMacroInterpreter::Word;
}

void* operator new(std::size_t size) {
    ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) {
        return memory;
    }
    throw std::bad_alloc{};
}

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}

int main() {
    std::array<Word, 32> source{};
    source[0] = 41;
    auto reader = [source](std::uint64_t address, std::span<Word> words) {
        words.front() = source[address];
        return true;
    };
    static_assert(sizeof(MemoryReadView) <= 16 && std::is_trivially_copyable_v<MemoryReadView>);
    static_assert(sizeof(reader) > 32);
    static_assert(!std::is_constructible_v<MemoryReadView, decltype(reader)&&>);
    const auto before = allocations;
    const MemoryReadView empty;
    assert(!empty);
    MemoryReadView borrowed{reader};
    assert(borrowed);
    MemoryReadView copy{borrowed};
    Word result{};
    assert(copy(0, std::span<Word>{&result, 1}));
    assert(result == 41);
    assert(allocations == before);
    std::puts("MemoryReadView: zero allocations with a large callable");
}
