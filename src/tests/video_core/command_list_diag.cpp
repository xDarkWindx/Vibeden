// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <thread>
#include "video_core/list_diag/cmd.h"
#include "video_core/list_diag/config.h"
using namespace VideoCommon::CmdDiag;
namespace {
struct Fake {
    std::vector<std::string> events;
    bool prepare{true}, complete{true}, valid{true}, fail_submit{}, cancel_before_ready{}, stall{}, expire_during_read{};
    Request* request{};
    bool pinned{}, quarantine{}, freed{};
    u64 tick{17};
    bool valid_tick{true};
    std::string Reason() { return "layout"; }
    bool Prepare(Request& r) { request = &r; events.push_back("prepare"); pinned = prepare; r.generation = r.id.generation; return prepare; }
    void Copy(Request&) { events.push_back("copy"); }
    void Unlock() { events.push_back("unlock"); }
    u64 Submit() { events.push_back("submit"); if (fail_submit) throw 1; return tick; }
    bool Complete(u64 observed) { valid_tick &= observed == tick; events.push_back("complete"); return complete; }
    void Poll() { if (stall) std::this_thread::sleep_for(std::chrono::milliseconds(1)); else request->Terminal(State::Cancelled); }
    bool Validate(Request&) { events.push_back("validate"); return valid; }
    void Invalidate() { events.push_back("invalidate"); }
    std::vector<u8> Read() { events.push_back("read"); if (expire_during_read) std::this_thread::sleep_until(request->deadline + std::chrono::milliseconds(1)); if (cancel_before_ready) request->Terminal(State::Cancelled); return {1,2,3,4}; }
    void ReleaseCompleted() { pinned = false; freed = true; events.push_back("free"); }
    void ReleaseUnrecorded() { ReleaseCompleted(); }
    void Quarantine(u64) { quarantine = true; }
};
Identity Id() { Identity id{}; id.bytes=4; id.address=4092; id.generation=3; return id; }
}
TEST_CASE("cmd explicit token is independent of aliases", "[cmd-diag]") {
    for (auto text : {"1", "list", "0"}) {
        const auto c = VideoCommon::ListDiag::ResolveConfig([&](const char* n) { return std::strcmp(n,"EDEN_LIST_DIAG")==0 ? text : nullptr; });
        REQUIRE((c.parts & VideoCommon::ListDiag::PartCmd) == 0);
    }
    const auto c = VideoCommon::ListDiag::ResolveConfig([](const char* n) { return std::strcmp(n,"EDEN_LIST_DIAG")==0 ? "cmd" : nullptr; });
    REQUIRE(c.parts == VideoCommon::ListDiag::PartCmd);
}
TEST_CASE("cmd real recipe waits invalidates and owns bytes", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env;
    Capture(s,r,env);
    REQUIRE(r->state==State::Ready);
    REQUIRE(r->bytes==std::vector<u8>{1,2,3,4});
    REQUIRE(env.events==std::vector<std::string>{"prepare","copy","unlock","submit","complete","validate","invalidate","read","free"});
    REQUIRE_FALSE(env.pinned); REQUIRE(env.valid_tick);
}
TEST_CASE("cmd timeout terminal does not release incomplete GPU resources", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env; env.complete=false;
    Capture(s,r,env);
    REQUIRE(r->state==State::Cancelled);
    REQUIRE(env.quarantine);
    REQUIRE(env.pinned);
    REQUIRE_FALSE(env.freed);
    REQUIRE(r->bytes.empty());
    REQUIRE_FALSE(r->Terminal(State::Ready,"late",{9}));
    REQUIRE_FALSE(s.Admit(Id()));
}
TEST_CASE("cmd failed submit conserves allocation after recorded copy", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env; env.fail_submit=true;
    Capture(s,r,env);
    REQUIRE(r->state==State::Failed);
    REQUIRE(s.disabled.load()); REQUIRE(env.quarantine); REQUIRE(env.pinned);
    REQUIRE_FALSE(env.freed);
}
TEST_CASE("cmd remap rejects reference after tick", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env; env.valid=false;
    Capture(s,r,env);
    REQUIRE(r->state==State::Unavailable);
    REQUIRE(r->bytes.empty()); REQUIRE(env.freed);
    REQUIRE(std::find(env.events.begin(),env.events.end(),"read")==env.events.end());
}
TEST_CASE("cmd cancellation between bytes and publication wins", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env; env.cancel_before_ready=true;
    Capture(s,r,env);
    REQUIRE(r->state==State::Cancelled); REQUIRE(r->bytes.empty()); REQUIRE(env.freed);
}
TEST_CASE("cmd cancellation before call avoids backend", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); s.Cancel(false); Fake env;
    Capture(s,r,env);
    REQUIRE(r->state==State::Cancelled);
    REQUIRE(env.events==std::vector<std::string>{"free"});
    REQUIRE_FALSE(r->Terminal(State::Ready));
}
TEST_CASE("cmd resume compares only consumed suffix and validates map per word", "[cmd-diag]") {
    auto s=std::make_shared<Session>(7); auto id=Id(); id.resume=5; id.bytes=8;
    auto r=s->Admit(id); r->generation=3;
    std::vector<u8> bytes(8); const u32 input[2]{17,23}; std::memcpy(bytes.data(),input,8);
    r->Terminal(State::Ready,"limited",bytes);
    u64 generation=3; Observation o{s,r,[&] { return generation; }};
    o.Scalar(17,5,Word::Header); REQUIRE(o.comparable==1); REQUIRE(o.differences==0);
    o.Scalar(99,6,Word::Argument); REQUIRE(o.differences==1);
    generation=4; o.Scalar(23,6,Word::Argument); REQUIRE(o.comparable==2); REQUIRE(o.unavailable==1);
    REQUIRE(s->stale==1);
}
TEST_CASE("cmd NI missing evidence is never equality", "[cmd-diag]") {
    auto s=std::make_shared<Session>(7); auto r=s->Admit(Id());
    Observation o{s,r,[] { return 3; }};
    o.Missing(Route::FrontConsumed,2); o.Missing(Route::NoSplit,3); o.Missing(Route::Unclassified,4);
    REQUIRE(o.comparable==0); REQUIRE(o.unavailable==9);
    REQUIRE(s->front_consumed==2); REQUIRE(s->no_split==3); REQUIRE(s->unclassified==4);
    o.Finalize(); REQUIRE(s->unknown_words==9); REQUIRE(s->stale==0);
}
TEST_CASE("cmd bounded budgets and ledger include pending quarantine", "[cmd-diag]") {
    Session s(7); auto id=Id(); id.bytes=MaxBytes+1; REQUIRE_FALSE(s.Admit(id)); REQUIRE(s.oversized==1);
    auto a=s.Admit(Id()); REQUIRE(a); a->Terminal(State::Cancelled);
    REQUIRE_FALSE(s.Admit(Id())); REQUIRE(s.busy==1); s.Retire(a);
    auto b=s.Admit(Id()); REQUIRE(b); s.Retire(b);
    REQUIRE_FALSE(s.Admit(Id())); REQUIRE(s.budget==1);
    for (size_t i=0;i<MaxEvidence+1;++i) s.Producer({0,i,0,4,"copy",true});
    REQUIRE(s.ledger.size()==MaxEvidence); REQUIRE(s.overflow==1);
}
TEST_CASE("cmd session revokes historical observations", "[cmd-diag]") {
    Begin(7,true); auto s=active.load(); auto r=s->Admit(Id()); r->generation=3; r->Terminal(State::Ready,"",{1,0,0,0});
    Observation o{s,r,[] { return 3; }}; o.Scalar(1,0,Word::NI); REQUIRE(o.comparable==1);
    Contaminate(); o.Scalar(1,0,Word::NI); REQUIRE(o.comparable==1); REQUIRE(o.unavailable==1);
    REQUIRE(s->contaminated.load()); REQUIRE(s->disabled.load());
    Begin(8,true); REQUIRE(active.load()->serial==8); REQUIRE_FALSE(active.load()->contaminated.load());
    Cancel(true);
}
TEST_CASE("cmd terminal publication and cancellation use a single winner on real threads", "[cmd-diag]") {
    for (int i=0;i<64;++i) {
        auto r=std::make_shared<Request>(Id());
        std::thread owner([&] { r->Terminal(State::Ready,"",std::vector<u8>(4096,0x5a)); });
        std::thread cancel([&] { r->Terminal(State::Cancelled); });
        r->Wait(); owner.join(); cancel.join();
        REQUIRE((r->state==State::Ready || r->state==State::Cancelled));
        REQUIRE(r->bytes == (r->state==State::Ready ? std::vector<u8>(4096,0x5a) : std::vector<u8>{}));
    }
}

TEST_CASE("cmd deadline releases reader while GPU stays pinned", "[cmd-diag]") {
    Session s(7); auto r=s.Admit(Id()); Fake env; env.complete=false; env.stall=true;
    Capture(s,r,env);
    REQUIRE(r->state==State::Timeout); REQUIRE(s.disabled.load()); REQUIRE(env.quarantine);
    REQUIRE(env.pinned); REQUIRE(r->bytes.empty()); REQUIRE_FALSE(env.freed);
    env.ReleaseCompleted(); s.Retire(r); REQUIRE_FALSE(env.pinned);
}
TEST_CASE("cmd stop discards unexecuted Call but not started quarantine", "[cmd-diag]") {
    Begin(7,true); auto s=active.load(); auto r=s->Admit(Id()); s->Cancel(false);
    AfterSplitJoin(); REQUIRE_FALSE(s->slot); REQUIRE(r->state==State::Cancelled);
    s->tokens=2; auto next=s->Admit(Id()); REQUIRE(next); next->started=true;
    s->Cancel(false); AfterSplitJoin(); REQUIRE(s->slot==next);
    s->Retire(next); REQUIRE_FALSE(s->slot); Cancel(true);
}
TEST_CASE("cmd release origin is scoped to address space and owner epoch", "[cmd-diag]") {
    Begin(7,true); auto s=active.load(); owner_epoch=s->epoch; owner_channel=9;
    NoteDependency({9,1,5,8192,7,7,false,true});
    NoteDependency({10,1,8,8192,7,7,true,false});
    REQUIRE(s->dependencies.back().known_origin); REQUIRE(s->dependencies.back().release_channel==9);
    NoteDependency({10,2,8,8192,7,7,true,false}); REQUIRE_FALSE(s->dependencies.back().known_origin);
    s->Cancel(false); NoteDependency({10,1,8,8192,7,7,true,false}); REQUIRE_FALSE(s->dependencies.back().known_origin);
    Cancel(true);
}
TEST_CASE("cmd pinned allocation survives cache deletion and slot reuse until GPU release", "[cmd-diag]") {
    struct Allocation {
        u64 identity;
        std::shared_ptr<int> storage;
        u64 Handle() const { return identity; }
    };
    auto storage=std::make_shared<int>(42); std::weak_ptr<int> observer=storage;
    Allocation old{17,std::move(storage)};
    AllocationPin<Allocation,u64> pin; pin.handle=17;
    REQUIRE(pin.Retain(old)); old={18,std::make_shared<int>(99)};
    REQUIRE_FALSE(observer.expired()); REQUIRE(*pin.retired->storage==42);
    REQUIRE_FALSE(pin.Retain(old)); // Same cache slot, different allocation identity.
    auto r=std::make_shared<Request>(Id()); r->Terminal(State::Cancelled);
    REQUIRE_FALSE(observer.expired());
    std::vector<Allocation> normal_retirement;
    pin.Release([&](Allocation&& allocation) { normal_retirement.push_back(std::move(allocation)); });
    REQUIRE_FALSE(observer.expired()); REQUIRE(pin.handle==0); REQUIRE_FALSE(pin.retired);
    normal_retirement.clear(); REQUIRE(observer.expired());
}
TEST_CASE("cmd report counts the composed source C4 of a GPU-written entry", "[cmd-diag]") {
    // docs/gpu-produced-data-plan.md 15.13 step 5: the DmaPusher marks an entry it composed as source 3 (C4).
    auto s=std::make_shared<Session>(7); auto id=Id(); id.source=3;
    REQUIRE(s->observed_sources.size()==4); REQUIRE(s->difference_sources.size()==4);
    auto r=s->Admit(id); Fake env; Capture(*s,r,env);
    Observation o{s,r,[] { return 3; }};
    o.Scalar(0,0,Word::Header); o.Finalize();
    REQUIRE(s->observed_sources[3]==1); REQUIRE(s->difference_sources[3]==1);
    REQUIRE(s->observed_sources[0]==0); REQUIRE(s->observed_sources[2]==0);
}
TEST_CASE("cmd report qualifies reference and aggregates classes and sources", "[cmd-diag]") {
    auto s=std::make_shared<Session>(7); auto id=Id(); id.source=2;
    auto r=s->Admit(id); Fake env; Capture(*s,r,env);
    REQUIRE(r->reason.find("AMG-not-proven")!=std::string::npos);
    REQUIRE(r->reason.find("limited-dependency")!=std::string::npos);
    Observation o{s,r,[] { return 3; }};
    o.Scalar(0,0,Word::Header); o.Finalize();
    REQUIRE(s->observed_classes[0]==1); REQUIRE(s->difference_classes[0]==1);
    REQUIRE(s->observed_sources[2]==1); REQUIRE(s->difference_sources[2]==1);
    for (int i=0;i<20;++i) o.Scalar(0,0,Word::Header);
    REQUIRE(o.first_differences.size()==16);
    Observation next{s,r,[] { return 3; }};
    next.Scalar(0,0,Word::Header); REQUIRE(next.first_differences.empty());
}
TEST_CASE("cmd declared buffers from rejected work never inherit a later recorded outcome", "[cmd-diag]") {
    Begin(7,true); auto s=active.load(); owner_channel=9; owner_position=5;
    auto rejected=BeginWork(); Producer(8192,16,"storage-binding",false); Outcome(false,rejected);
    auto accepted=BeginWork(); Producer(16384,16,"storage-binding",false); Outcome(true,accepted);
    REQUIRE(s->ledger.size()==2); REQUIRE_FALSE(s->ledger[0].recorded); REQUIRE(s->ledger[1].recorded);
    const auto outer=BeginWork();
    const auto inner=BeginWork(); Producer(32768,16,"storage-binding",false); Outcome(false,inner);
    Producer(65536,16,"storage-binding",false); Outcome(true,outer);
    REQUIRE(s->ledger.size()==4); REQUIRE_FALSE(s->ledger[2].recorded); REQUIRE(s->ledger[3].recorded);
    Cancel(true);
}

TEST_CASE("cmd inline capture rejects Ready expiring during final byte preparation", "[cmd-diag]") {
    Session session(7);
    auto request = session.Admit(Id());
    Fake env;
    env.expire_during_read = true;
    // The no-split route invokes Capture synchronously, before Wait: there is no waiter
    // that could publish Timeout on the owner's behalf while Read is running.
    Capture(session, request, env);
    REQUIRE(request->Expired());
    REQUIRE(request->state == State::Timeout);
    REQUIRE(request->bytes.empty());
    REQUIRE(request->reason == "completed after deadline");
    request->Wait();
    REQUIRE(request->state == State::Timeout);
    REQUIRE(env.freed);
    REQUIRE_FALSE(env.pinned);
    REQUIRE_FALSE(env.quarantine);
    REQUIRE_FALSE(request->Terminal(State::Ready, "late retry", {9}));
}
