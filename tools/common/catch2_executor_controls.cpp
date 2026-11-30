// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Controls for the mutation executor: each case ends in a different way, and the executor
// must classify every one of them correctly (see mutants.py, `controls`).
#include <chrono>
#include <csignal>
#include <stdexcept>
#include <thread>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("control normal pass", "[ctl]") {
    CHECK(1 == 1);
}
TEST_CASE("control false CHECK", "[ctl]") {
    CHECK(1 == 2);
}
TEST_CASE("control false REQUIRE", "[ctl]") {
    REQUIRE(1 == 2);
}
TEST_CASE("control two false CHECKs", "[ctl]") {
    CHECK(1 == 2);
    CHECK(2 == 3);
}
// No CHECK/REQUIRE at all: the executor must refuse it, never count it as a kill.
TEST_CASE("control signal without assertion", "[ctl]") {
    std::raise(SIGSEGV);
}
TEST_CASE("control failed CHECK then signal", "[ctl]") {
    CHECK(1 == 2);
    std::raise(SIGSEGV);
}
TEST_CASE("control unexpected exception", "[ctl]") {
    throw std::runtime_error("control");
}
TEST_CASE("control no assertions", "[ctl]") {}

// The executor's case timeout: a case that never ends must be reported as hung, not wait forever.
TEST_CASE("control hang", "[ctl]") {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
