// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.160 (BAL-0): the route table (video_core/render_route.h), the route_* policies that move its
// rows (core/policy_registry.h) and the "Routes (BAL)" line. Built by tools/policy-harness.

#include <array>
#include <bit>
#include <map>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/policy_registry.h"
#include "video_core/render_route.h"

namespace {
namespace P = Core::Policy;
namespace M = Common::Policy;
namespace RR = VideoCommon::RenderRoute;

using Env = std::map<std::string, std::string>;
P::Snapshot ResolveWith(const Env& env) {
    return P::Resolve([&env](std::string_view key) -> std::optional<std::string> {
        const auto it = env.find(std::string{key});
        return it == env.end() ? std::nullopt : std::optional{it->second};
    });
}
} // namespace

TEST_CASE("route table: one row per entry in entry order; today's route is listed and implemented", "[policy-pure][route]") {
    for (std::size_t i = 0; i < RR::EntryCount; ++i) {
        const RR::Row& row = RR::kTable[i];
        INFO(row.name);
        CHECK(static_cast<std::size_t>(row.entry) == i);
        CHECK(RR::Has(row.listed, row.today));
        CHECK(RR::Has(row.implemented, row.today));
        // An implemented route is a listed one; touches and why are said.
        CHECK((row.implemented & ~row.listed) == 0);
        CHECK_FALSE(row.touches.empty());
        CHECK_FALSE(row.why.empty());
        const bool drain = i < RR::DrainSiteCount;
        CHECK((row.kind == RR::Kind::Drain) == drain);
        if (drain) {
            CHECK(row.today == RR::Route::EThenR);
            CHECK((row.listed & ~RR::DrainBoth) == 0);
        } else if (row.kind == RR::Kind::Operation) {
            CHECK(row.today == RR::Route::E);
            CHECK(row.listed == RR::OpListed);
        }
    }
    CHECK(RR::DrainSiteCount == 16);
    CHECK(RR::OperationCount == 15);
    CHECK(RR::RowOf(RR::Entry::CarriedDraw).today == RR::Route::Lend);
}

TEST_CASE("route table: the movable rows are exactly the rows that list two routes, each with its route_ policy, its "
          "modes the listed routes with today's first and the default today's", "[policy-pure][route]") {
    std::vector<RR::Entry> listing_two;
    for (const RR::Row& row : RR::kTable) {
        if (std::popcount(static_cast<unsigned>(row.listed)) > 1 && row.kind != RR::Kind::Operation) {
            listing_two.push_back(row.entry);
        }
    }
    REQUIRE(listing_two.size() == RR::kMovable.size());
    for (std::size_t k = 0; k < RR::kMovable.size(); ++k) {
        const RR::Entry entry = RR::kMovable[k];
        CHECK(entry == listing_two[k]);
        const auto& policy = P::kEntries[P::kFirstRoutePolicy + k];
        INFO(policy.name);
        CHECK(policy.name == "route_" + std::string{RR::RowOf(entry).name});
        REQUIRE(policy.modes.size() == 2);
        CHECK(policy.default_mode == 0);
        CHECK(policy.alias.empty());
        const auto routes = RR::PolicyRoutes(entry);
        CHECK(routes[0] == RR::RowOf(entry).today);
        CHECK(routes[1] != routes[0]);
        CHECK(RR::Has(RR::RowOf(entry).listed, routes[1]));
        CHECK(policy.modes[0].name == RR::RouteName(routes[0]));
        CHECK(policy.modes[1].name == RR::RouteName(routes[1]));
    }
}

TEST_CASE("route policies: by default every row runs today's route, with no line", "[policy-pure][route]") {
    const P::Snapshot s = ResolveWith({});
    CHECK(s.routes == RR::Selection{});
    CHECK(s.resolution.problems.empty());
    for (std::size_t i = 0; i < RR::EntryCount; ++i) {
        const auto entry = static_cast<RR::Entry>(i);
        CHECK(s.routes.Of(entry) == RR::RowOf(entry).today);
    }
    CHECK(RR::Describe(s.routes) == "all at today's");
}

TEST_CASE("route policies: a refused route is an error on the [Policy] line and the row keeps today's, its selection back "
          "at the default; the other items of EDEN_POLICY apply", "[policy-pure][route]") {
    std::string items;
    for (const RR::Entry entry : RR::kMovable) {
        items += "route_" + std::string{RR::RowOf(entry).name} + "=" +
                 std::string{RR::RouteName(RR::PolicyRoutes(entry)[1])} + ",";
    }
    const Env env{{"EDEN_POLICY", items + "front_wake=event"}};
    M::Resolution resolution = M::Resolve(P::kEntries, [&env](std::string_view key) -> std::optional<std::string> {
        const auto it = env.find(std::string{key});
        return it == env.end() ? std::nullopt : std::optional{it->second};
    });
    REQUIRE(resolution.problems.empty());
    // A chooser that refuses every asked route, as Choose does for a route the table lists and does not implement.
    const auto refuse = [](RR::Entry entry, RR::Route asked) -> RR::Choice {
        return {RR::RowOf(entry).today, std::string{RR::RowOf(entry).name} + " refused " + std::string{RR::RouteName(asked)}};
    };
    const RR::Selection selection = P::ResolveRoutes(resolution, refuse);
    CHECK(selection == RR::Selection{});
    REQUIRE(resolution.problems.size() == RR::kMovable.size());
    for (std::size_t k = 0; k < RR::kMovable.size(); ++k) {
        INFO(k);
        CHECK(resolution.problems[k].level == M::Level::Error);
        CHECK(resolution.problems[k].text == "[Policy] " + std::string{RR::RowOf(RR::kMovable[k]).name} + " refused " +
                                                 std::string{RR::RouteName(RR::PolicyRoutes(RR::kMovable[k])[1])});
        // The effective line says what runs: the default, from the default.
        CHECK(resolution.selected[P::kFirstRoutePolicy + k].mode == 0);
        CHECK(resolution.selected[P::kFirstRoutePolicy + k].origin == M::Origin::Default);
    }
    CHECK(resolution.selected[38].mode == 1); // front_wake=event applies
    CHECK(resolution.selected[38].origin == M::Origin::Policy);
    CHECK(M::Effective(P::kEntries, resolution).text.find("route_carried_draw=lend (origin: default; compat;") !=
          std::string::npos);
}

TEST_CASE("route table: Choose refuses a listed route the row does not implement, with the row's reason",
          "[policy-pure][route]") {
    const RR::Choice post = RR::Choose(RR::Entry::OpQuery, RR::Route::Post);
    CHECK(post.route == RR::Route::E);
    REQUIRE(post.error);
    CHECK(*post.error == "route_op_query=post: route not implemented (" + std::string{RR::OpWhy} + "); keeps e");
    const RR::Choice lend = RR::Choose(RR::Entry::OpDispatchCompute, RR::Route::Lend);
    CHECK(lend.route == RR::Route::E);
    CHECK(lend.error);
}

TEST_CASE("route policies: an implemented route is taken from EDEN_POLICY, said in the effective line, with no error",
          "[policy-pure][route]") {
    for (std::size_t k = 0; k < RR::kMovable.size(); ++k) {
        const RR::Entry entry = RR::kMovable[k];
        const auto routes = RR::PolicyRoutes(entry);
        if (!RR::Has(RR::RowOf(entry).implemented, routes[1])) {
            continue;
        }
        const std::string item = "route_" + std::string{RR::RowOf(entry).name} + "=" + std::string{RR::RouteName(routes[1])};
        INFO(item);
        const P::Snapshot s = ResolveWith({{"EDEN_POLICY", item}});
        CHECK(s.resolution.problems.empty());
        CHECK(s.routes.Of(entry) == routes[1]);
        CHECK(s.resolution.selected[P::kFirstRoutePolicy + k].mode == 1);
        CHECK(s.resolution.selected[P::kFirstRoutePolicy + k].origin == M::Origin::Policy);
        CHECK(M::Effective(P::kEntries, s.resolution).text.find(", " + item + " (origin: EDEN_POLICY; experimental: ") !=
              std::string::npos);
        for (const RR::Entry other : RR::kMovable) {
            if (other != entry) {
                CHECK(s.routes.Of(other) == RR::RowOf(other).today);
            }
        }
    }
}

TEST_CASE("route table BAL-1: route e is implemented for the drain rows the audit proves, and only those",
          "[policy-pure][route]") {
    std::vector<RR::Entry> with_e;
    for (std::size_t i = 0; i < RR::DrainSiteCount; ++i) {
        const RR::Row& row = RR::kTable[i];
        if (RR::Has(row.implemented, RR::Route::E)) {
            with_e.push_back(row.entry);
            CHECK(row.why == RR::ERead);
        }
    }
    CHECK(with_e == std::vector<RR::Entry>{RR::Entry::DrainNativeAcquire, RR::Entry::DrainSemaphoreAcquire,
                                           RR::Entry::DrainAcquire, RR::Entry::DrainMacroMemory,
                                           RR::Entry::DrainSignalSync, RR::Entry::DrainListCut,
                                           RR::Entry::DrainGpuWrittenList, RR::Entry::DrainBackMacroRead,
                                           RR::Entry::DrainBackMacroReplay, RR::Entry::DrainBackMacroCode,
                                           RR::Entry::DrainBackMacroEscape});
    const P::Snapshot all = ResolveWith(
        {{"EDEN_POLICY", "route_drain_native_acquire=e,route_drain_acquire=e,route_drain_back_macro_escape=e"}});
    CHECK(all.resolution.problems.empty());
    CHECK(all.routes.drain_e == ((1U << static_cast<unsigned>(RR::Entry::DrainNativeAcquire)) |
                                 (1U << static_cast<unsigned>(RR::Entry::DrainAcquire)) |
                                 (1U << static_cast<unsigned>(RR::Entry::DrainBackMacroEscape))));
    CHECK(RR::Describe(all.routes) == "drain_native_acquire=e, drain_acquire=e, drain_back_macro_escape=e");
}

TEST_CASE("route policies: an unknown route name is the registry's error and EDEN_POLICY is not applied",
          "[policy-pure][route]") {
    const P::Snapshot s = ResolveWith({{"EDEN_POLICY", "route_drain_acquire=post,front_wake=event"}});
    CHECK(s.routes == RR::Selection{});
    CHECK_FALSE(s.front_wake_event);
    REQUIRE(s.resolution.problems.size() == 1);
    CHECK(s.resolution.problems[0].level == M::Level::Error);
    CHECK(s.resolution.problems[0].text.find("unknown mode 'post' for route_drain_acquire (accepted: e-r, e)") !=
          std::string::npos);
    const P::Snapshot unknown = ResolveWith({{"EDEN_POLICY", "route_drain_bind=e"}});
    CHECK(unknown.routes == RR::Selection{});
    REQUIRE(unknown.resolution.problems.size() == 1);
    CHECK(unknown.resolution.problems[0].text.find("unknown policy 'route_drain_bind'") != std::string::npos);
}

TEST_CASE("route selection: Choose refuses a route the row does not list, Apply and Of agree", "[policy-pure][route]") {
    const RR::Choice not_listed = RR::Choose(RR::Entry::DrainBind, RR::Route::E);
    CHECK(not_listed.route == RR::Route::EThenR);
    REQUIRE(not_listed.error);
    CHECK(*not_listed.error == "route_drain_bind=e: route not listed for this entry; keeps e-r");
    const RR::Choice same = RR::Choose(RR::Entry::DrainAcquire, RR::Route::EThenR);
    CHECK(same.route == RR::Route::EThenR);
    CHECK_FALSE(same.error);
    RR::Selection selection;
    RR::Apply(selection, RR::Entry::DrainListCut, RR::Route::E);
    RR::Apply(selection, RR::Entry::CarriedDraw, RR::Route::Post);
    CHECK(selection.drain_e == (1U << static_cast<unsigned>(RR::Entry::DrainListCut)));
    CHECK(selection.Of(RR::Entry::DrainListCut) == RR::Route::E);
    CHECK(selection.Of(RR::Entry::DrainAcquire) == RR::Route::EThenR);
    CHECK(selection.Of(RR::Entry::CarriedDraw) == RR::Route::Post);
    CHECK(selection.Of(RR::Entry::OpQuery) == RR::Route::E);
    CHECK(RR::Describe(selection) == "drain_list_cut=e, carried_draw=post");
    RR::Apply(selection, RR::Entry::DrainListCut, RR::Route::EThenR);
    CHECK(selection.drain_e == 0);
    RR::Active active;
    active.Install(selection);
    CHECK(active.CarriedPosted());
    CHECK_FALSE(active.DrainWaitsForEOnly(static_cast<std::uint32_t>(RR::Entry::DrainListCut)));
    RR::Apply(selection, RR::Entry::DrainListCut, RR::Route::E);
    active.Install(selection);
    CHECK(active.DrainWaitsForEOnly(static_cast<std::uint32_t>(RR::Entry::DrainListCut)));
    CHECK_FALSE(active.DrainWaitsForEOnly(99));
    active.Clear();
    CHECK_FALSE(active.DrainWaitsForEOnly(static_cast<std::uint32_t>(RR::Entry::DrainListCut)));
    CHECK_FALSE(active.CarriedPosted());
}

TEST_CASE("route table BAL-2: the carried draw is posted under route_carried_draw=post", "[policy-pure][route]") {
    CHECK(RR::Has(RR::RowOf(RR::Entry::CarriedDraw).implemented, RR::Route::Post));
    const P::Snapshot s = ResolveWith({{"EDEN_POLICY", "route_carried_draw=post"}});
    CHECK(s.resolution.problems.empty());
    CHECK(s.routes.carried_post);
    CHECK(s.routes.drain_e == 0);
    CHECK(RR::Describe(s.routes) == "carried_draw=post");
}

TEST_CASE("route line: the drains, E's catch-ups and the carried draw per second, with the R waits; taken by window",
          "[policy-pure][route]") {
    RR::Counters counters;
    const auto acquire = static_cast<std::size_t>(RR::Entry::DrainAcquire);
    const auto list_cut = static_cast<std::size_t>(RR::Entry::DrainListCut);
    RR::Counters::Add(counters.drains[acquire], 200);
    RR::Counters::Add(counters.drain_r_ticks[acquire], 30'000); // 30 ms at 1 tick/us
    RR::Counters::Add(counters.drains[list_cut], 100);
    RR::Counters::Add(counters.later_waits[list_cut], 50);
    RR::Counters::Add(counters.later_r_ticks[list_cut], 10'000);
    RR::Counters::Add(counters.carried_lent, 40);
    RR::Counters::Add(counters.carried_lent_ticks, 4'000);
    RR::Selection selection;
    RR::Apply(selection, RR::Entry::DrainListCut, RR::Route::E);
    std::array<std::uint64_t, RR::OperationCount> catch_ups{}, ticks{};
    catch_ups[static_cast<std::size_t>(RR::Entry::OpQuery) - RR::FirstOperation] = 60;
    ticks[static_cast<std::size_t>(RR::Entry::OpQuery) - RR::FirstOperation] = 20'000;
    const std::string line = RR::FormatLine(counters.Take(), selection, catch_ups, ticks, 10.0, 1.0);
    INFO(line);
    CHECK(line ==
          "Routes (BAL, draw-path-plan 32.160): front drains (R wait spin + sleep, ms/s): drain_acquire e-r 20/s R 3.0, "
          "drain_list_cut e 10/s R 0.0 (later 5/s 1.0); E caught R up, route e (waits/s, ms/s): op_query 6/s 2.0; "
          "carried_draw lend: posted 0/s, lent 4/s (E parked 0.4 ms/s)");
    const std::string empty = RR::FormatLine(counters.Take(), {}, {}, {}, 10.0, 1.0);
    CHECK(empty == "Routes (BAL, draw-path-plan 32.160): front drains (R wait spin + sleep, ms/s): none; E caught R up, "
                   "route e (waits/s, ms/s): none; carried_draw lend: posted 0/s, lent 0/s (E parked 0.0 ms/s)");
}
