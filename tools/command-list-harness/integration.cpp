// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Real DmaPusher translation unit and real ring. Engine/backend/memory collaborators are fakes.
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "common/settings.h"
#include "video_core/rasterizer_interface.h"
#include "common/logging.h"
#include "common/thread.h"
#include "video_core/back_thread_stats.h"
#include "video_core/control/channel_state.h"
#include "video_core/dma_pusher.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/gpu.h"
#include "video_core/gpu_split.h"
using namespace VideoCommon::CmdDiag;
namespace Common { void SetCurrentThreadName(const char*) {} void SetCurrentThreadPriority(ThreadPriority) {} void SetCurrentThreadToPerformanceCores() {} }
namespace Core { Tegra::GPU& System::GPU() { static Tegra::GPU gpu; return gpu; } }
namespace Common::Log { void FmtLogMessageImpl(Class,Level,const char*,unsigned,const char*,fmt::string_view,const fmt::format_args&) {} }
void AssertFailSoftImpl() { throw std::runtime_error("unexpected production assertion"); }
[[noreturn]] void AssertFatalImpl() { throw std::runtime_error("unexpected production fatal"); }
namespace VideoCommon::BackStats { const int mode=0; std::uint64_t probe_lines=0; Shared shared; DrawThread draw_thread; double TicksPerMicrosecond() { return 0.0; } }
namespace Tegra::Engines {
// Hardware branches not exercised by this fixture must fail loudly, never fake success.
void Puller::ProcessBindMethod(DmaPusher&,const MethodCall&) { throw std::runtime_error("hardware bind"); }
void Puller::ProcessFenceActionMethod(DmaPusher&) { throw std::runtime_error("hardware fence"); }
void Puller::ProcessSemaphoreAcquire(DmaPusher&) { throw std::runtime_error("hardware acquire"); }
void Puller::ProcessSemaphoreRelease(DmaPusher&) { throw std::runtime_error("hardware release"); }
void Puller::ProcessSemaphoreTriggerMethod(DmaPusher&) { throw std::runtime_error("hardware trigger"); }
void Puller::CallEngineMultiMethod(DmaPusher&,u32,u32,const u32*,u32,u32) { throw std::runtime_error("hardware engine route"); }
}
namespace Tegra {
struct CommandListDiagnosticHarness {
    static bool Step(DmaPusher& p) { return p.Step(); }
    static void EnableListCuts(DmaPusher& p) { p.lists_cut = true; }
    static void Acquire(DmaPusher& p,u64 address,u32 value) {
        p.puller.native_acquire = NativeSemaphoreWait{address,value,1};
    }
    static size_t ResumeOffset(DmaPusher& p) { return p.command_resume_offset; }
    // docs/speed-round.md V1.2: a suspension as ProcessSemaphoreTriggerMethod starts one (the forced wait owed again).
    static void Suspend(DmaPusher& p,u64 address,u32 value) {
        p.puller.native_acquire = NativeSemaphoreWait{address,value,1};
        p.puller.acquire_fences.Begin();
        // As Puller::BeginSuspension: a new suspension drops the met answer of the last one (ResumeMemo). It is held only
        // with acquire_equal=latched or release_landing=fenced; latched is the default since draw-path-plan.md 32.215.
        p.puller.resume_memo.Clear();
    }
    static u32 Payload(DmaPusher& p) { return p.puller.regs.semaphore_sequence; }
    static size_t Parse(DmaPusher& p,std::span<const CommandHeader> w,size_t offset=0) { return p.ProcessCommands(w,offset); }
    static void Observe(DmaPusher& p,std::span<const u32> words,size_t resume=0) {
        auto s=std::make_shared<Session>(123); Identity id{}; id.bytes=words.size_bytes(); id.resume=resume;
        auto r=s->Admit(id); r->generation=1;
        std::vector<u8> bytes(words.size_bytes()); std::memcpy(bytes.data(),words.data(),words.size_bytes());
        r->Terminal(State::Ready,"AMG-not-proven",std::move(bytes));
        p.command_observation=std::make_unique<Observation>();
        p.command_observation->session=s; p.command_observation->request=r; p.command_observation->generation=[] { return 1; };
    }
    static Observation& O(DmaPusher& p) { return *p.command_observation; }
};
}
namespace VideoCommon {
struct CommandListDiagnosticHarness {
    static void Init(GpuSplit& s,Core::System& sys,bool front=false) {
        s.active=true; s.front_macros=front; s.system=&sys; s.ring=std::make_unique<u64[]>(s.RingWords);
        s.batch_open=false; s.batch_count=0; s.run_open=false; s.run_count=0;
        s.write_position=s.published_local=s.consumed_cache=s.cut_target=0;
        s.consumed=0; s.published=0; s.front_engine=s.back_engine=nullptr;
        CutTargetMode(s,RenderThread::CutTarget::Sync);
    }
    static void Start(GpuSplit& s) { s.back_thread=std::jthread([&s](std::stop_token token) { s.BackLoop(token); }); }
    static void End(GpuSplit& s) { if (s.back_thread.joinable()) { s.Stop(false); return; } s.active=false; s.ring.reset(); s.front_engine=s.back_engine=nullptr; }
    static void ClosePending(GpuSplit& s) { s.ClosePending(); }
    static void CutPosition(GpuSplit& split, u64 target, u64 consumed) {
        split.write_position = split.cut_target = target;
        split.consumed.store(consumed, std::memory_order_relaxed);
    }
    static void StoreConsumed(GpuSplit& split, u64 position) { split.StoreConsumed(position); }
    static void WaitFlags(GpuSplit& split, bool space, bool drain) {
        split.front_waiting.store(space, std::memory_order_relaxed);
        split.front_waiting_drain.store(drain, std::memory_order_relaxed);
    }
    static void Full(GpuSplit& s) { s.write_position=s.RingWords; s.consumed=0; }
    static void NearWrap(GpuSplit& s) { s.write_position=s.RingWords-1; s.consumed=s.RingWords-1; }
    static u64 Published(GpuSplit& s) { return s.published.load(); }
    static u64 Consumed(GpuSplit& s) { return s.consumed.load(); }
    // docs/critical-path-study.md 10.129 N1: the mode MaybeStart reads from list_cut_render_wait.
    static void CutRenderWait(GpuSplit& s, RenderThread::CutRenderWait mode) { s.cut_render_wait = mode; }
    // docs/critical-path-study.md 10.129 N2: what MaybeStart sets from list_cut_target (positions begin again).
    static void CutTargetMode(GpuSplit& s, RenderThread::CutTarget mode) {
        s.cut_target_mode = mode;
        s.note_writers = mode != RenderThread::CutTarget::Sync;
        s.front_engine_other = true;
        s.last_writer_position = 0;
        s.cut_writer_target = 0;
    }
    static u64 LastWriter(GpuSplit& s) { return s.last_writer_position; }
    static bool FrontEngineOther(GpuSplit& s) { return s.front_engine_other; }
    static u64 CutTarget(GpuSplit& s) { return s.cut_target; }
    static u64 CutWriterTarget(GpuSplit& s) { return s.cut_writer_target; }
    // N2 verify: the two targets of a cut, as NoteListCut leaves them, and whether the front sleeps in a wait.
    static void CutTargets(GpuSplit& s, u64 writer_target, u64 sync_target, u64 consumed) {
        s.write_position = s.cut_target = sync_target;
        s.cut_writer_target = writer_target;
        s.consumed.store(consumed, std::memory_order_relaxed);
    }
    static bool FrontSleeps(GpuSplit& s) { return s.front_waiting_drain.load(std::memory_order_seq_cst); }
    /// Runs the entry at ring position `at` as the back does; returns its size in words.
    static size_t ExecuteAt(GpuSplit& s,u64 at) { return s.Execute(s.ring.get()+(at & s.RingMask)); }
    static u64 WritePosition(GpuSplit& s) { return s.write_position; }
    static void ConsumeCall(GpuSplit& s) {
        const auto pos=s.published.load()-4;
        s.Execute(s.ring.get()+(pos & s.RingMask));
    }
};
}
namespace {
struct Engine : Tegra::Engines::EngineInterface {
    // Another engine than the 3D one unless a case says its kind (the kind is what N2 reads, with no RTTI).
    explicit Engine(Tegra::Engines::EngineTypes type = Tegra::Engines::EngineTypes::Fermi2D) : EngineInterface{type} {}
    std::vector<u32> consumed;
    std::function<void()> on_word;
    void CallMethod(Core::System&,u32,u32 value,bool) override { consumed.push_back(value); if (on_word) on_word(); }
    void CallMultiMethod(Core::System&,u32,const u32* w,u32 n,u32) override { consumed.insert(consumed.end(),w,w+n); }
};
struct Fixture {
    Core::System system;
    std::shared_ptr<Tegra::Control::ChannelState> channel=std::make_shared<Tegra::Control::ChannelState>();
    Tegra::DmaPusher p{system,*channel->memory_manager_owner,*channel};
    VideoCommon::GpuSplit& split=VideoCommon::GpuSplit::Get();
    Fixture() { Begin(123,true); VideoCommon::CommandListDiagnosticHarness::Init(split,system); }
    ~Fixture() { VideoCommon::CommandListDiagnosticHarness::End(split); Cancel(true); Settings::safe_dma=false; }
};
std::vector<Tegra::CommandHeader> NI(u32 method,std::initializer_list<u32> values) {
    std::vector<Tegra::CommandHeader> w;
    w.push_back(Tegra::BuildCommandHeader(static_cast<Tegra::BufferMethods>(method),values.size(),Tegra::SubmissionMode::NonIncreasing));
    for (auto value:values) { Tegra::CommandHeader h{}; h.argument=value; w.push_back(h); }
    return w;
}
void Observe(Tegra::DmaPusher& p,const std::vector<Tegra::CommandHeader>& words) {
    Tegra::CommandListDiagnosticHarness::Observe(p,{reinterpret_cast<const u32*>(words.data()),words.size()});
}
}
TEST_CASE("cmd real puller NI is front consumed even with active split", "[cmd-integration]") {
    Fixture f; auto words=NI(6,{17,23}); Observe(f.p,words);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Parse(f.p,words)==3);
    auto& o=Tegra::CommandListDiagnosticHarness::O(f.p);
    REQUIRE(o.comparable==1); REQUIRE(o.unavailable==2); REQUIRE(o.session->front_consumed==2);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Payload(f.p)==23);
}
TEST_CASE("cmd real direct NI observes only the existing ring copy", "[cmd-integration]") {
    Fixture f; Engine engine; f.p.BindSubchannel(&engine,0,Tegra::Engines::EngineTypes::Fermi2D);
    auto words=NI(0x80,{17,23}); Observe(f.p,words);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Parse(f.p,words)==3);
    auto& o=Tegra::CommandListDiagnosticHarness::O(f.p);
    REQUIRE(o.comparable==3); REQUIRE(o.unavailable==0); REQUIRE(o.differences==0);
    words[1].argument=999; // Already copied; mutation cannot change historical ring observation.
    REQUIRE(o.differences==0);
}
TEST_CASE("cmd real parser excludes front macro dispatch and no split", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::Init(f.split,f.system,true);
    auto words=NI(0x80,{17,23});
    SECTION("Maxwell") { Tegra::Engines::Maxwell3D e; f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Maxwell3D); Observe(f.p,words); Tegra::CommandListDiagnosticHarness::Parse(f.p,words); }
    SECTION("Kepler") { Tegra::Engines::KeplerCompute e; f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::KeplerCompute); Observe(f.p,words); Tegra::CommandListDiagnosticHarness::Parse(f.p,words); }
    SECTION("single thread") { VideoCommon::CommandListDiagnosticHarness::End(f.split); Engine e; f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D); Observe(f.p,words); Tegra::CommandListDiagnosticHarness::Parse(f.p,words); REQUIRE(e.consumed==std::vector<u32>{17,23}); }
    auto& o=Tegra::CommandListDiagnosticHarness::O(f.p);
    REQUIRE(o.comparable==1); REQUIRE(o.unavailable==2);
}
TEST_CASE("cmd real ring publishes tiny Call immediately and checks wrap capacity", "[cmd-integration]") {
    Fixture f; int calls=0;
    auto callback=+[](void* pointer) { ++*static_cast<int*>(pointer); };
    REQUIRE(f.split.TryCommandCapture(callback,&calls));
    REQUIRE(VideoCommon::CommandListDiagnosticHarness::Published(f.split)==4);
    VideoCommon::CommandListDiagnosticHarness::ConsumeCall(f.split); REQUIRE(calls==1);
    VideoCommon::CommandListDiagnosticHarness::Full(f.split);
    REQUIRE_FALSE(f.split.TryCommandCapture(callback,&calls)); REQUIRE(calls==1);
    VideoCommon::CommandListDiagnosticHarness::NearWrap(f.split);
    REQUIRE(f.split.TryCommandCapture(callback,&calls));
    REQUIRE(VideoCommon::CommandListDiagnosticHarness::Published(f.split)==(u64{1}<<20)+4);
    VideoCommon::CommandListDiagnosticHarness::ConsumeCall(f.split); REQUIRE(calls==2);
}
TEST_CASE("cmd real ring MacroEnd clears the failure flags at its position", "[cmd-integration]") {
    using H=VideoCommon::CommandListDiagnosticHarness;
    Fixture f; Engine engine; bool a=false,b=false;
    engine.native_failure_flags={&a,&b};
    int calls=0;
    auto callback=+[](void* pointer) { ++*static_cast<int*>(pointer); };
    // Ring order: call, MacroEnd, call, MacroEnd (the layout of the macros the front ends with no draw).
    std::vector<u64> at; at.push_back(H::WritePosition(f.split));
    REQUIRE(f.split.TryCommandCapture(callback,&calls)); at.push_back(H::WritePosition(f.split));
    f.split.MacroEnd(&engine); at.push_back(H::WritePosition(f.split));
    REQUIRE(f.split.TryCommandCapture(callback,&calls)); at.push_back(H::WritePosition(f.split));
    f.split.MacroEnd(&engine); at.push_back(H::WritePosition(f.split));
    REQUIRE(at[2]-at[1]==2); REQUIRE(at[4]-at[3]==2);
    // Round trip: the sizes the back reads are the sizes the front wrote, and the entries run in order.
    a=true; b=true; // a failure set by the entries before
    REQUIRE(H::ExecuteAt(f.split,at[0])==at[1]-at[0]); REQUIRE(calls==1); REQUIRE(a); REQUIRE(b); // a call leaves it
    REQUIRE(H::ExecuteAt(f.split,at[1])==2); REQUIRE_FALSE(a); REQUIRE_FALSE(b);                    // MacroEnd clears
    a=true; // a failure set after it survives until the next MacroEnd
    REQUIRE(H::ExecuteAt(f.split,at[2])==at[3]-at[2]); REQUIRE(calls==2); REQUIRE(a);
    REQUIRE(H::ExecuteAt(f.split,at[3])==2); REQUIRE_FALSE(a); REQUIRE_FALSE(b);
    // A null flag slot (an engine without a compute twin) is skipped, as ClearNativeFailures has it.
    engine.native_failure_flags={&a,nullptr}; a=true;
    f.split.MacroEnd(&engine); REQUIRE(H::ExecuteAt(f.split,at[4])==2); REQUIRE_FALSE(a);
}
namespace {
struct ReferenceBackend : VideoCore::RasterizerInterface {
    std::vector<Identity> cuts;
    bool SupportsCommandCapture() const override { return true; }
    void CaptureCommandList(const std::shared_ptr<Session>& session,const std::shared_ptr<Request>& request,
        const std::shared_ptr<Tegra::MemoryManager>& memory) override {
        cuts.push_back(request->id);
        struct Env {
            std::shared_ptr<Session> session; std::shared_ptr<Request> request; std::shared_ptr<Tegra::MemoryManager> memory;
            bool Prepare(Request& r) { r.generation=memory->generation; return true; }
            std::string Reason() { return ""; }
            void Copy(Request&) {} void Unlock() {} u64 Submit() { return 7; }
            bool Complete(u64 tick) { return tick==7; } void Poll() { throw std::runtime_error("fake tick stalled"); }
            bool Validate(Request&) { return true; } void Invalidate() {}
            std::vector<u8> Read() { return {memory->data.begin()+request->id.address,memory->data.begin()+request->id.address+request->id.bytes}; }
            void ReleaseCompleted() { session->Retire(request); } void ReleaseUnrecorded() { session->Retire(request); }
            void Quarantine(u64) {}
        } env{session,request,memory};
        Capture(*session,request,env);
    }
};
std::vector<Tegra::CommandHeader> Increasing() {
    auto words=NI(0x80,{17,23,31}); words[0].mode.Assign(Tegra::SubmissionMode::Increasing); return words;
}
void Push(Fixture& f,const std::vector<Tegra::CommandHeader>& words,bool submitted) {
    Tegra::CommandList list(1); list.command_lists[0].raw=0;
    list.command_lists[0].addr.Assign(4092); list.command_lists[0].size.Assign(words.size());
    if (submitted) { list.submitted_words=words; list.submitted_offsets={0}; list.submitted_generations={1}; list.diagnostic_submission=19; }
    std::memcpy(f.channel->memory_manager_owner->data.data()+4092,words.data(),words.size()*4);
    f.p.Push(std::move(list));
}
}
TEST_CASE("cmd real Step preserves C1 and both guest sources across a page", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split); Engine e; e.execution_mask.set();
    f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D);
    ReferenceBackend backend; f.p.BindRasterizer(&backend);
    auto words=Increasing();
    bool submitted=false;
    SECTION("C1 snapshot") { submitted=true; }
    SECTION("C2 safe") { Settings::safe_dma=true; }
    SECTION("C3 unsafe") {}
    Push(f,words,submitted);
    const u32 newer=99; std::memcpy(f.channel->memory_manager_owner->data.data()+4096,&newer,4);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(backend.cuts.size()==1); REQUIRE(backend.cuts[0].address==4092); REQUIRE(backend.cuts[0].bytes==16);
    REQUIRE(e.consumed==std::vector<u32>{submitted ? 17u : 99u,23,31});
    if (submitted) REQUIRE(active.load()->different==1);
    else REQUIRE(active.load()->different==0);
}
TEST_CASE("cmd real acquire resumes with new cut only on suffix", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split); Engine e; e.execution_mask.set();
    f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D);
    ReferenceBackend backend; f.p.BindRasterizer(&backend);
    auto words=Increasing(); Push(f,words,true);
    e.on_word=[&] { if (e.consumed.size()==1) Tegra::CommandListDiagnosticHarness::Acquire(f.p,8192,7); };
    REQUIRE_FALSE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(Tegra::CommandListDiagnosticHarness::ResumeOffset(f.p)==2);
    REQUIRE_FALSE(Tegra::CommandListDiagnosticHarness::Step(f.p)); // unsatisfied: no new cut
    REQUIRE(backend.cuts.size()==1);
    const u32 value=7,newer=99; auto& data=f.channel->memory_manager_owner->data;
    std::memcpy(data.data()+8192,&value,4); std::memcpy(data.data()+4100,&newer,4);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(backend.cuts.size()==2); REQUIRE(backend.cuts[1].resume==2); REQUIRE(backend.cuts[1].address==4100);
    REQUIRE(backend.cuts[1].bytes==8); REQUIRE(backend.cuts[1].attempt!=backend.cuts[0].attempt);
    REQUIRE(e.consumed==std::vector<u32>{17,99,31});
}
TEST_CASE("cmd real prefetch and empty list never capture", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split);
    ReferenceBackend backend; f.p.BindRasterizer(&backend);
    f.p.Push(Tegra::CommandList{}); REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    boost::container::small_vector<Tegra::CommandHeader,512> words;
    words.push_back(Tegra::BuildCommandHeader(Tegra::BufferMethods::Nop,0,Tegra::SubmissionMode::Increasing));
    f.p.Push(Tegra::CommandList{std::move(words)}); REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(backend.cuts.empty()); REQUIRE(active.load()->host_prefetch==1); REQUIRE(active.load()->empty==1);
}
TEST_CASE("cmd real owner loop sees first queued writer before fetch and excludes future writer", "[cmd-integration]") {
    Fixture f; Engine e; e.execution_mask.set();
    f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D);
    ReferenceBackend backend; f.p.BindRasterizer(&backend);
    auto words=Increasing(); Push(f,words,true);
    VideoCommon::CommandListDiagnosticHarness::Start(f.split);
    auto* memory=f.channel->memory_manager_owner.get();
    f.split.Defer([memory] { const u32 value=99; std::memcpy(memory->data.data()+4096,&value,4); });
    // Neither Defer nor a previous guest packet needs to reach PublishEvery: capture publishes now.
    REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(backend.cuts.size()==1); REQUIRE(active.load()->different==1);
    f.split.Defer([memory] { const u32 value=111; std::memcpy(memory->data.data()+4096,&value,4); });
    f.split.Drain();
    REQUIRE(e.consumed==std::vector<u32>{17,23,31});
    REQUIRE(active.load()->different==1);
}
TEST_CASE("cmd callback allocation failure is terminal and preserves legacy execution", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split); Engine e; e.execution_mask.set();
    f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D);
    struct FailingBackend : ReferenceBackend {
        void CaptureCommandList(const std::shared_ptr<Session>&,const std::shared_ptr<Request>&,
            const std::shared_ptr<Tegra::MemoryManager>&) override { throw std::bad_alloc{}; }
    } backend;
    f.p.BindRasterizer(&backend); Push(f,Increasing(),true);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(active.load()->disabled.load()); REQUIRE(active.load()->slot->state==State::Failed); REQUIRE(active.load()->stale==0);
    REQUIRE(e.consumed==std::vector<u32>{17,23,31});
}

TEST_CASE("cmd disabled real Step performs no capture actions", "[cmd-integration]") {
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split); Engine e; e.execution_mask.set();
    f.p.BindSubchannel(&e,0,Tegra::Engines::EngineTypes::Fermi2D);
    ReferenceBackend backend; f.p.BindRasterizer(&backend); Push(f,Increasing(),true);
    enabled=false;
    REQUIRE(Tegra::CommandListDiagnosticHarness::Step(f.p));
    REQUIRE(backend.cuts.empty()); REQUIRE(active.load()->eligible==0); REQUIRE(active.load()->submits==0);
    REQUIRE(e.consumed==std::vector<u32>{17,23,31});
}

namespace {
template <class Engine>
void CheckRealFrontMacro(Tegra::Engines::EngineTypes type) {
    Fixture f;
    VideoCommon::CommandListDiagnosticHarness::Init(f.split, f.system, true);
    Engine engine;
    f.p.BindSubchannel(&engine, 0, type);
    auto& code = engine.macro.native_decoded_code;
    code.resize(3);
    for (auto& instruction : code) {
        instruction.src_a.fill(24); instruction.src_b.fill(24); instruction.dst.fill(24);
        instruction.load_mask = 1;
        instruction.out_emit[0] = 3; // real interpreter: load parameter FIFO then emit it
    }
    code[0].out_method[0] = 5;
    code[0].imm[0] = 0x180; // a harmless hardware write handled by the fixture sink
    code[1].end_next = true;
    auto words = NI(0xe00, {17, 23, 31});
    Observe(f.p, words);
    REQUIRE(Tegra::CommandListDiagnosticHarness::Parse(f.p, {words.data(), 3}) == 3);
    REQUIRE(engine.state.parameters == std::vector<u32>{17, 23});
    REQUIRE(engine.emitted.empty()); // the macro must not run before its final batch
    engine.before_consume = [&] { words[3].argument = 41; };
    // Continuation is a second entry, no new header. Change its live span between the
    // diagnostic consumer and the real engine parameter consumer, not after parsing.
    REQUIRE(Tegra::CommandListDiagnosticHarness::Parse(f.p, {words.data() + 3, 1}, 3) == 1);
    REQUIRE(words[3].argument == 41);
    REQUIRE(engine.state.parameters.empty());
    REQUIRE(engine.emitted == std::vector<u32>{17, 23, 41});
    auto& observation = Tegra::CommandListDiagnosticHarness::O(f.p);
    REQUIRE(observation.comparable == 1);
    REQUIRE(observation.unavailable == 3);
    REQUIRE(observation.session->front_consumed == 3);
    REQUIRE(observation.differences == 0);
    observation.Finalize();
    REQUIRE(observation.session->unknown_words == 3);
}
}
TEST_CASE("cmd real Maxwell front macro ends in a batch across entries with a changing span", "[cmd-integration]") {
    CheckRealFrontMacro<Tegra::Engines::Maxwell3D>(Tegra::Engines::EngineTypes::Maxwell3D);
}
TEST_CASE("cmd one-shot Maxwell front macro passes the input span in both macro_on_back modes",
          "[cmd-integration]") {
    using Mode = VideoCommon::MacroOnBack::Mode;
    for (const auto mode : {Mode::On, Mode::Verify}) {
        Fixture f;
        Tegra::Engines::Maxwell3D engine;
        engine.state.on_back = mode;
        const std::array<u32, 3> input{17, 23, 31};
        (void)engine.state.plans.Find(0, engine.macro.native_code_generation, [] {
            VideoCommon::MacroOnBack::Plan eligible;
            eligible.eligibility = Tegra::MacroEffects::Eligibility::Eligible;
            return eligible;
        });
        using H = VideoCommon::CommandListDiagnosticHarness;
        const u64 start = H::WritePosition(f.split);
        engine.FrontCallMultiMethod(f.system, f.split, 0xe00, input.data(), input.size(), input.size());
        const u64 end = H::WritePosition(f.split);
        REQUIRE(end > start);
        CHECK(H::ExecuteAt(f.split, start) == end - start);
        CHECK(engine.back_parameters == std::vector<u32>{17, 23, 31});
        CHECK(engine.verify_parameters == (mode == Mode::Verify ? engine.back_parameters : std::vector<u32>{}));
        CHECK(engine.state.parameters.capacity() == 0);
    }
}

TEST_CASE("cmd real Kepler front macro ends in a batch across entries with a changing span", "[cmd-integration]") {
    CheckRealFrontMacro<Tegra::Engines::KeplerCompute>(Tegra::Engines::EngineTypes::KeplerCompute);
}
#include "core/policy_registry.h"
namespace {
struct FenceBackend : VideoCore::RasterizerInterface {
    int forced=0, released=0;
    std::function<void(bool)> on_release;
    void ReleaseFences(bool force) override { (force ? forced : released)++; if (on_release) on_release(force); }
};
void SetWord(Fixture& f,u32 value) { std::memcpy(f.channel->memory_manager_owner->data.data()+8192,&value,4); }
}
// The [.fences-idle] cases run with native_acquire_fences=idle and native_read_back=trap-early (idle in effect on a native
// channel, 32.202); the [.fences-idle-fence] case with idle and native_read_back=fence (named: trap-early is the default
// since draw-path-plan.md 32.215).
TEST_CASE("cmd real native acquire fences (V1.2), idle: busy checks do nothing; first idle check forces, later ones release", "[cmd-integration][.fences-idle]") {
    REQUIRE(Core::Policy::Session().native_acquire_fences == Core::Policy::NativeAcquireFences::Idle);
    REQUIRE(Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back));
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split);
    FenceBackend b; f.p.BindRasterizer(&b);
    SetWord(f,1);
    Tegra::CommandListDiagnosticHarness::Suspend(f.p,8192,7);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(false));
    CHECK(b.forced==0); CHECK(b.released==0);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(true));
    CHECK(b.forced==1); CHECK(b.released==0);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(true));
    CHECK(b.forced==1); CHECK(b.released==1);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(false));
    CHECK(b.forced==1); CHECK(b.released==1);
    // A new suspension owes the forced wait again.
    Tegra::CommandListDiagnosticHarness::Suspend(f.p,8192,7);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(true));
    CHECK(b.forced==2); CHECK(b.released==1);
}
TEST_CASE("cmd real native acquire fences (V1.2), idle: the word written by the forced wait or the release resumes the channel", "[cmd-integration][.fences-idle]") {
    REQUIRE(Core::Policy::Session().native_acquire_fences == Core::Policy::NativeAcquireFences::Idle);
    REQUIRE(Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back));
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split);
    FenceBackend b; f.p.BindRasterizer(&b);
    SetWord(f,1);
    b.on_release=[&](bool force) { if (force) SetWord(f,7); };
    Tegra::CommandListDiagnosticHarness::Suspend(f.p,8192,7);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(false));
    CHECK(f.p.CanResumeNativeAcquire(true)); // the word is read again after the forced wait
    CHECK(b.forced==1);
    SetWord(f,1);
    b.on_release=[&](bool force) { if (!force) SetWord(f,7); };
    Tegra::CommandListDiagnosticHarness::Suspend(f.p,8192,7);
    CHECK_FALSE(f.p.CanResumeNativeAcquire(true)); // forced: the GPU delivered nothing
    CHECK(b.forced==2);
    CHECK(f.p.CanResumeNativeAcquire(true)); // the later release is read again too
    CHECK(b.released==1);
}
// 32.202: a channel that is not native arms no read traps; idle is in effect as quiet there (checks neither wait nor
// release), while a native channel of the same process keeps idle.
void CheckIdleAsQuiet(Fixture& f) {
    FenceBackend b; f.p.BindRasterizer(&b);
    SetWord(f,1);
    Tegra::CommandListDiagnosticHarness::Suspend(f.p,8192,7);
    for (const bool idle : {true, false, true}) {
        CHECK_FALSE(f.p.CanResumeNativeAcquire(idle));
        CHECK(b.forced==0); CHECK(b.released==0);
    }
}
TEST_CASE("cmd real native acquire fences (V1.2), idle on a channel that is not native: in effect as quiet (32.202)", "[cmd-integration][.fences-idle]") {
    REQUIRE(Core::Policy::Session().native_acquire_fences == Core::Policy::NativeAcquireFences::Idle);
    REQUIRE(Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back));
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split);
    f.channel->memory_manager_owner->native_tiling=false;
    CheckIdleAsQuiet(f);
}
TEST_CASE("cmd real native acquire fences (32.202), idle without read traps: in effect as quiet on a native channel", "[cmd-integration][.fences-idle-fence]") {
    REQUIRE(Core::Policy::Session().native_acquire_fences == Core::Policy::NativeAcquireFences::Idle);
    REQUIRE_FALSE(Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back));
    Fixture f; VideoCommon::CommandListDiagnosticHarness::End(f.split);
    REQUIRE(f.channel->memory_manager_owner->native_tiling);
    CheckIdleAsQuiet(f);
}

namespace {
namespace RT = VideoCommon::RenderThread;
using SplitHarness = VideoCommon::CommandListDiagnosticHarness;

struct CutHooks {
    unsigned waits{};
    unsigned flushes{};
    RT::CarriedFlush reason{};
    std::atomic<bool> pending{};

    CutHooks() {
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.context.store(this, std::memory_order_relaxed);
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.function.store([](void* context) {
            auto& hooks = *static_cast<CutHooks*>(context);
            ++hooks.waits;
            return RT::WaitForPostedAndCarried(hooks.pending, [] { return false; }, [](auto) {});
        }, std::memory_order_release);
        VideoCommon::SessionLifecycle::Current().Hooks().flush_carried.context.store(this, std::memory_order_relaxed);
        VideoCommon::SessionLifecycle::Current().Hooks().flush_carried.function.store([](void* context, RT::CarriedFlush reason) {
            auto& hooks = *static_cast<CutHooks*>(context);
            if (hooks.pending.exchange(false, std::memory_order_acq_rel)) {
                ++hooks.flushes;
                hooks.reason = reason;
            }
        }, std::memory_order_release);
    }
    ~CutHooks() {
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.function.store(nullptr, std::memory_order_release);
        VideoCommon::SessionLifecycle::Current().Hooks().flush_carried.function.store(nullptr, std::memory_order_release);
        RT::front_asks_carried.store(false, std::memory_order_release);
        RT::fatal_halt.store(false, std::memory_order_relaxed);
    }
};
} // namespace

TEST_CASE("BC1-B5: the three command-list cut paths observe a render halt before reading",
          "[cmd-integration][bc1-b5]") {
    Fixture fixture;
    CutHooks hooks;
    Cancel(true);
    ReferenceBackend backend;
    fixture.p.BindRasterizer(&backend);
    Engine engine;
    fixture.p.BindSubchannel(&engine, 0, Tegra::Engines::EngineTypes::Fermi2D);
    Tegra::CommandListDiagnosticHarness::EnableListCuts(fixture.p);
    Push(fixture, Increasing(), false);

    const auto check_cut = [&](bool waits, bool halted) {
        auto& reads = fixture.channel->memory_manager_owner->guest_reads;
        if (halted) {
            CHECK_THROWS_AS(Tegra::CommandListDiagnosticHarness::Step(fixture.p), std::runtime_error);
            CHECK(reads == 0);
        } else {
            CHECK(Tegra::CommandListDiagnosticHarness::Step(fixture.p));
            CHECK(reads == 1);
        }
        CHECK(hooks.waits == (waits ? 1u : 0u));
        CHECK(hooks.flushes == 0);
    };
    for (const bool halted : {false, true}) {
        DYNAMIC_SECTION("cached cut, halt " << halted) {
            if (halted) {
                RT::PublishFatalHalt();
            }
            SplitHarness::CutPosition(fixture.split, 0, 0);
            check_cut(false, halted);
        }
        DYNAMIC_SECTION("already consumed when the slow path loads, halt " << halted) {
            if (halted) {
                RT::PublishFatalHalt();
            }
            SplitHarness::CutPosition(fixture.split, 1, 1);
            check_cut(false, halted);
        }
        DYNAMIC_SECTION("waits for E and R, halt " << halted) {
            SplitHarness::CutPosition(fixture.split, 1, 0);
            std::jthread back{[&] {
                while (SplitHarness::Published(fixture.split) == 0) {
                    std::this_thread::yield();
                }
                if (halted) {
                    RT::PublishFatalHalt();
                }
                // This cut may ask E to flush once it starts waiting. No carry is pending.
                SplitHarness::StoreConsumed(fixture.split, 1);
            }};
            check_cut(true, halted);
            back.join();
        }
    }
}

TEST_CASE("BC1-D11: handing back GPU ring space flushes carry only for a drain",
          "[cmd-integration][bc1-d11]") {
    Fixture fixture;
    CutHooks hooks;
    hooks.pending.store(true, std::memory_order_relaxed);

    SplitHarness::WaitFlags(fixture.split, true, false);
    SplitHarness::StoreConsumed(fixture.split, 1);
    CHECK(hooks.flushes == 0);
    CHECK(hooks.pending.load(std::memory_order_acquire));

    SplitHarness::WaitFlags(fixture.split, false, true);
    SplitHarness::StoreConsumed(fixture.split, 2);
    CHECK(hooks.flushes == 1);
    CHECK(hooks.reason == RT::CarriedFlush::Drain);
    CHECK_FALSE(hooks.pending.load(std::memory_order_acquire));

    SplitHarness::WaitFlags(fixture.split, false, false);
    SplitHarness::CutPosition(fixture.split, 2, 2);
    CHECK_FALSE(fixture.split.Drain());
    CHECK(hooks.waits == 1);
    CHECK(hooks.flushes == 1);

    RT::front_asks_carried.store(true, std::memory_order_release);
    hooks.pending.store(true, std::memory_order_relaxed);
    SplitHarness::StoreConsumed(fixture.split, 3);
    CHECK(hooks.flushes == 2);
    CHECK_FALSE(hooks.pending.load(std::memory_order_acquire));
}

namespace {
// docs/critical-path-study.md 10.129 N1: what the render thread's hook sees at a list cut.
struct CutMarkHooks {
    VideoCommon::GpuSplit* split{};
    std::atomic<unsigned> cut_calls{};
    std::atomic<unsigned> drain_calls{};
    u64 consumed_at_first_cut{~u64{}};
    RT::CutRenderWait first_mode{RT::CutRenderWait::All};
    // Verify's cases: whether the mark's wait leaves R behind, and a guest word R writes in the full wait (null: none).
    bool leave_behind{};
    u8* write_in_full{};

    explicit CutMarkHooks(VideoCommon::GpuSplit& split_) : split{&split_} {
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.context.store(this, std::memory_order_relaxed);
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.function.store([](void* context) {
            auto& hooks = *static_cast<CutMarkHooks*>(context);
            if (RT::CutRequest* const request = RT::cut_request) {
                // The emulator's hook reads the guest write mark here (RenderThread::WaitAtCut).
                if (hooks.cut_calls.load() == 0) {
                    hooks.consumed_at_first_cut = SplitHarness::Consumed(*hooks.split);
                    hooks.first_mode = request->mode;
                }
                request->behind = hooks.leave_behind;
                ++hooks.cut_calls;
            } else {
                if (hooks.write_in_full != nullptr) {
                    ++*hooks.write_in_full;
                }
                ++hooks.drain_calls;
            }
            return false;
        }, std::memory_order_release);
    }
    ~CutMarkHooks() {
        VideoCommon::SessionLifecycle::Current().Hooks().front_drain.function.store(nullptr, std::memory_order_release);
    }
};
} // namespace

TEST_CASE("N1: a list cut asks the render thread for the guest write mark only after the back reached the cut",
          "[cmd-integration][n1]") {
    using W = RT::CutRenderWait;
    for (const W mode : {W::All, W::Mark, W::Verify}) {
        DYNAMIC_SECTION("list_cut_render_wait=" << RT::CutRenderWaitName(mode)) {
            Fixture fixture;
            CutMarkHooks hooks{fixture.split};
            Cancel(true);
            ReferenceBackend backend;
            fixture.p.BindRasterizer(&backend);
            Engine engine;
            fixture.p.BindSubchannel(&engine, 0, Tegra::Engines::EngineTypes::Fermi2D);
            Tegra::CommandListDiagnosticHarness::EnableListCuts(fixture.p);
            Push(fixture, Increasing(), false);
            SplitHarness::CutRenderWait(fixture.split, mode);
            SplitHarness::CutPosition(fixture.split, 1, 0);
            std::jthread back{[&] {
                while (SplitHarness::Published(fixture.split) == 0) {
                    std::this_thread::yield();
                }
                // Gives a hook called before the back's position (the order N1 forbids) the time to be seen.
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
                while (hooks.cut_calls.load() == 0 && hooks.drain_calls.load() == 0 &&
                       std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::yield();
                }
                SplitHarness::StoreConsumed(fixture.split, 1);
            }};
            CHECK(Tegra::CommandListDiagnosticHarness::Step(fixture.p));
            back.join();
            SplitHarness::CutRenderWait(fixture.split, W::All);
            if (mode == W::All) {
                // The wait before N1: everything, no request.
                CHECK(hooks.cut_calls.load() == 0);
                CHECK(hooks.drain_calls.load() == 1);
            } else {
                CHECK(hooks.cut_calls.load() == 1);
                CHECK(hooks.consumed_at_first_cut >= 1);
                CHECK(hooks.first_mode == mode);
                // verify still owes the full wait; mark does not.
                CHECK(hooks.drain_calls.load() == (mode == W::Verify ? 1u : 0u));
            }
        }
    }
}

TEST_CASE("N1 verify: the entry's words are compared around the one full wait; a change is a disagreement",
          "[cmd-integration][n1]") {
    using W = RT::CutRenderWait;
    struct Row {
        const char* name;
        W mode;
        bool behind;
        bool write;
        u64 cuts, behind_count, compared, disagree;
        unsigned drains;
    };
    const Row rows[] = {
        // R caught up at the mark: the full wait is still made, nothing can differ, nothing compared.
        {"verify, R caught up", W::Verify, false, false, 1, 0, 0, 0, 1},
        // R behind, its later packets write nothing the entry holds: compared, equal.
        {"verify, R behind, words kept", W::Verify, true, false, 1, 1, 1, 0, 1},
        // R behind and a later packet writes a word of the entry: the disagreement mark would have missed.
        {"verify, R behind, a word written", W::Verify, true, true, 1, 1, 1, 1, 1},
        // mark: counted, no full wait, no comparison.
        {"mark, R behind", W::Mark, true, false, 1, 1, 0, 0, 0},
    };
    for (const Row& row : rows) {
        DYNAMIC_SECTION(row.name) {
            (void)RT::cut_counters.Take();
            Fixture fixture;
            CutMarkHooks hooks{fixture.split};
            hooks.leave_behind = row.behind;
            // The entry is at 4092 (Push): its second word.
            hooks.write_in_full = row.write ? fixture.channel->memory_manager_owner->data.data() + 4096 : nullptr;
            Cancel(true);
            ReferenceBackend backend;
            fixture.p.BindRasterizer(&backend);
            Engine engine;
            fixture.p.BindSubchannel(&engine, 0, Tegra::Engines::EngineTypes::Fermi2D);
            Tegra::CommandListDiagnosticHarness::EnableListCuts(fixture.p);
            Push(fixture, Increasing(), false);
            SplitHarness::CutRenderWait(fixture.split, row.mode);
            SplitHarness::CutPosition(fixture.split, 1, 0);
            std::jthread back{[&] {
                while (SplitHarness::Published(fixture.split) == 0) {
                    std::this_thread::yield();
                }
                SplitHarness::StoreConsumed(fixture.split, 1);
            }};
            CHECK(Tegra::CommandListDiagnosticHarness::Step(fixture.p));
            back.join();
            SplitHarness::CutRenderWait(fixture.split, W::All);
            CHECK(hooks.cut_calls.load() == 1);
            CHECK(hooks.drain_calls.load() == row.drains);
            const RT::CutWaitCounters::Snapshot s = RT::cut_counters.Take();
            CHECK(s.cuts == row.cuts);
            CHECK(s.behind == row.behind_count);
            CHECK(s.compared == row.compared);
            CHECK(s.uncovered == 0);
            CHECK(s.disagree == row.disagree);
        }
    }
}

TEST_CASE("N2: the front notes the last entry that may write guest memory, and a cut targets it by mode",
          "[cmd-integration][n2]") {
    // docs/critical-path-study.md 10.129 N2 (list_cut_target): the real ring producers and NoteListCut.
    using T = RT::CutTarget;
    for (const T mode : {T::Sync, T::Writer, T::Verify}) {
        DYNAMIC_SECTION("list_cut_target=" << RT::CutTargetName(mode)) {
            Fixture fixture;
            auto& split = fixture.split;
            SplitHarness::CutTargetMode(split, mode);
            (void)RT::cut_target_counters.Take();
            const bool notes = mode != T::Sync;
            Engine other;                        // another engine (copy, 2D...): every entry counts
            Tegra::Engines::Maxwell3D maxwell3d; // the 3D engine, by its type
            constexpr u32 Register = 0x40;       // not executable: the back sinks it, a pure register write
            constexpr u32 Executable = 0x41;
            static_cast<Tegra::Engines::EngineInterface&>(maxwell3d).execution_mask[Executable] = true;
            other.execution_mask.reset();
            u64 expected = 0;
            const auto writes = [&](bool writer) {
                SplitHarness::ClosePending(split);
                if (writer && notes) {
                    expected = SplitHarness::WritePosition(split);
                }
                CHECK(SplitHarness::LastWriter(split) == expected);
            };
            split.Method(&other, Register, 1, true, nullptr);
            writes(true); // another engine's register write
            split.Method(&maxwell3d, Register, 2, true, nullptr);
            writes(false); // a 3D register write
            split.Method(&maxwell3d, Executable, 3, true, nullptr);
            writes(true);
            split.Method(&maxwell3d, Register, 4, true, nullptr);
            writes(false);
            split.MacroWrite(&maxwell3d, Register, 5, true);
            writes(true); // a quiet macro write may issue a deferred instanced draw
            const u32 words[2]{6, 7};
            split.MultiMethod(&maxwell3d, Register, words, 2, 2, nullptr);
            writes(true);
            split.Method(&maxwell3d, Register, 8, true, nullptr);
            writes(false);
            split.Defer([] {});
            writes(true); // a call is not classified
            split.MacroEnd(&maxwell3d);
            writes(false);
            split.Method(&maxwell3d, Register, 9, true, nullptr);
            writes(false);
            const u64 sent = SplitHarness::WritePosition(split);
            REQUIRE(sent > expected);
            split.NoteListCut();
            CHECK(SplitHarness::CutTarget(split) == (mode == T::Writer ? expected : sent));
            CHECK(SplitHarness::CutWriterTarget(split) == (mode == T::Verify ? expected : 0));
            // A queued release past the last writer (an acquire met by it) is kept by the next cut, never lowered.
            split.NoteQueuedRelease(sent);
            split.Method(&maxwell3d, Register, 10, true, nullptr);
            split.NoteListCut();
            CHECK(SplitHarness::CutTarget(split) ==
                  (mode == T::Writer ? sent : SplitHarness::WritePosition(split)));
            if (mode == T::Verify) {
                CHECK(SplitHarness::CutWriterTarget(split) == sent);
            }
            // Both cuts counted, and both had their last writer (or the queued release) before the sync position.
            const RT::CutTargetCounters::Snapshot counted = RT::cut_target_counters.Take();
            CHECK(counted.cuts == (notes ? 2u : 0u));
            CHECK(counted.shortened == (notes ? 2u : 0u));
            // writer: the back past the last writer is enough; the front reads the entry without waiting.
            if (mode == T::Writer && SplitHarness::CutTarget(split) <= sent) {
                SplitHarness::StoreConsumed(split, sent);
                split.WaitListCut();
                CHECK(SplitHarness::Consumed(split) < SplitHarness::WritePosition(split));
            }
        }
    }
}

TEST_CASE("N2: the engine kind a switch reads is the engine's own field, for every engine class",
          "[cmd-integration][n2][n2-engine-kind]") {
    // docs/critical-path-study.md 10.174 item 4: the build has no RTTI, so the kind is EngineInterface::engine_type, set by
    // each engine's constructor (the real ones are not built here; the fakes and Engine name theirs). Only the 3D kind is
    // not "another engine": a register write of it that the back sinks is no writer, any other engine's entry is.
    namespace E = Tegra::Engines;
    using T = RT::CutTarget;
    const E::EngineTypes kinds[]{E::EngineTypes::Nv01Timer,   E::EngineTypes::KeplerCompute, E::EngineTypes::Maxwell3D,
                                 E::EngineTypes::Fermi2D,     E::EngineTypes::MaxwellDMA,    E::EngineTypes::KeplerMemory};
    for (const T mode : {T::Writer, T::Verify}) {
        for (const E::EngineTypes kind : kinds) {
            DYNAMIC_SECTION("list_cut_target=" << RT::CutTargetName(mode) << " kind=" << static_cast<u32>(kind)) {
                Fixture fixture;
                auto& split = fixture.split;
                SplitHarness::CutTargetMode(split, mode);
                Engine engine{kind};
                REQUIRE(static_cast<E::EngineInterface&>(engine).engine_type == kind);
                const bool is_3d = kind == E::EngineTypes::Maxwell3D;
                split.Method(&engine, 0x40, 1, true, nullptr); // a register the back sinks (the mask of Engine is empty)
                CHECK(SplitHarness::FrontEngineOther(split) == !is_3d);
                CHECK(SplitHarness::LastWriter(split) == (is_3d ? 0 : SplitHarness::WritePosition(split)));
            }
        }
    }
    // The real 3D stand-in carries the 3D kind from its constructor too.
    Tegra::Engines::Maxwell3D maxwell3d;
    CHECK(static_cast<E::EngineInterface&>(maxwell3d).engine_type == E::EngineTypes::Maxwell3D);
    Tegra::Engines::KeplerCompute compute;
    CHECK(static_cast<E::EngineInterface&>(compute).engine_type == E::EngineTypes::KeplerCompute);
}

TEST_CASE("N2 verify: the entry is classified past the last writer and again after the one wait of sync",
          "[cmd-integration][n2]") {
    using T = RT::CutTarget;
    struct Row {
        const char* name;
        T mode;
        u64 consumed;       // where the back stands when the front reaches the cut
        bool reach_between; // a page bit set on the entry while the front waits for the sync target
        u64 compared, uncovered, disagree;
    };
    const Row rows[] = {
        // The back past the sync target already: writer and sync read at once, nothing to compare.
        {"verify, back past both targets", T::Verify, 3, false, 0, 0, 0},
        // The back between the two targets: classified twice, the same.
        {"verify, back between, classification kept", T::Verify, 1, false, 1, 0, 0},
        // ... and a page bit set while the front waited for sync: the disagreement writer would have missed.
        {"verify, back between, a page bit set", T::Verify, 1, true, 1, 0, 1},
        // writer: no second wait, no comparison.
        {"writer, back past the last writer", T::Writer, 1, false, 0, 0, 0},
    };
    for (const Row& row : rows) {
        DYNAMIC_SECTION(row.name) {
            (void)RT::cut_target_counters.Take();
            VideoCommon::SessionGpuReachPages().Clear();
            Fixture fixture;
            CutMarkHooks hooks{fixture.split};
            Cancel(true);
            ReferenceBackend backend;
            fixture.p.BindRasterizer(&backend);
            Engine engine;
            fixture.p.BindSubchannel(&engine, 0, Tegra::Engines::EngineTypes::Fermi2D);
            Tegra::CommandListDiagnosticHarness::EnableListCuts(fixture.p);
            Push(fixture, Increasing(), false);
            SplitHarness::CutTargetMode(fixture.split, row.mode);
            // The last writer at 1, the cut sent at 3 (writer waits for 1 only).
            SplitHarness::CutTargets(fixture.split, 1, row.mode == T::Writer ? 1 : 3, row.consumed);
            std::jthread back{[&] {
                if (row.consumed >= 3 || row.mode == T::Writer) {
                    return;
                }
                // The front classified at the writer's target, then sleeps in the wait of sync.
                while (!SplitHarness::FrontSleeps(fixture.split)) {
                    std::this_thread::yield();
                }
                if (row.reach_between) {
                    VideoCommon::SessionGpuReachPages().Mark(4096, 4); // the entry's second page (4092 + 16 bytes)
                }
                SplitHarness::StoreConsumed(fixture.split, 3);
            }};
            CHECK(Tegra::CommandListDiagnosticHarness::Step(fixture.p));
            back.join();
            SplitHarness::CutTargetMode(fixture.split, T::Sync);
            VideoCommon::SessionGpuReachPages().Clear();
            const RT::CutTargetCounters::Snapshot s = RT::cut_target_counters.Take();
            CHECK(s.compared == row.compared);
            CHECK(s.uncovered == row.uncovered);
            CHECK(s.disagree == row.disagree);
            CHECK(SplitHarness::Consumed(fixture.split) >= (row.mode == T::Writer ? 1u : 3u));
        }
    }
}

TEST_CASE("N2 verify: a cut with no classification to read is counted as not compared", "[cmd-integration][n2]") {
    (void)RT::cut_target_counters.Take();
    Fixture fixture;
    CutMarkHooks hooks{fixture.split};
    SplitHarness::CutTargetMode(fixture.split, RT::CutTarget::Verify);
    SplitHarness::CutTargets(fixture.split, 1, 3, 1);
    std::jthread back{[&] {
        while (!SplitHarness::FrontSleeps(fixture.split)) {
            std::this_thread::yield();
        }
        SplitHarness::StoreConsumed(fixture.split, 3);
    }};
    fixture.split.WaitListCut(); // no classify: a caller outside the command list entries
    back.join();
    SplitHarness::CutTargetMode(fixture.split, RT::CutTarget::Sync);
    const RT::CutTargetCounters::Snapshot s = RT::cut_target_counters.Take();
    CHECK(s.compared == 0);
    CHECK(s.uncovered == 1);
    CHECK(s.disagree == 0);
}

TEST_CASE("cmd split Kind::Regs batches quiet writes and Kind::Run coalesces inline runs across CommandCapturePosition",
          "[cmd-integration][split-batch]") {
    using H = VideoCommon::CommandListDiagnosticHarness;
    using Tegra::Engines::Maxwell3D;
    Fixture f;
    auto& split = f.split;
    H::Start(split);
    Maxwell3D engine;
    auto& iface = static_cast<Tegra::Engines::EngineInterface&>(engine);
    constexpr u32 inline_data = MAXWELL3D_REG_INDEX(inline_data);
    iface.execution_mask.reset();
    iface.execution_mask[inline_data] = true;

    // 70 quiet Method writes span MaxBatch (64 + 6) into engine.method_sink via Kind::Regs.
    for (u32 i = 0; i < 70; ++i) {
        split.Method(&engine, 0x200 + i, 0x1000 + i, true, nullptr);
    }
    split.Drain();
    REQUIRE(engine.method_sink.size() == 70);
    CHECK(engine.method_sink.front() == std::pair<u32, u32>{0x200, 0x1000});
    CHECK(engine.method_sink.back() == std::pair<u32, u32>{0x200 + 69, 0x1000 + 69});

    // Direct quiet MacroWrites close any prior non-direct batch, consume the sink, and apply via ApplyQuietMacroWrites.
    for (u32 i = 0; i < 70; ++i) {
        split.MacroWrite(&engine, 0x200 + i, 0x2000 + i, true);
    }
    split.MacroWrite(&engine, 0x200, 0x2999, true);
    split.Method(&engine, 0x290, 0x3333, true, nullptr);
    split.Drain();
    CHECK(engine.method_sink == std::vector<std::pair<u32, u32>>{{0x290, 0x3333}});
    CHECK(engine.state.regs[0x200] == 0x2999);
    for (u32 i = 1; i < 70; ++i) {
        CHECK(engine.state.regs[0x200 + i] == 0x2000 + i);
    }

    // Kind::Run coalesces even when CommandCapturePosition() is polled on every word.
    u64 prev_pos = split.CommandCapturePosition();
    std::vector<u32> expected_10;
    for (u32 i = 0; i < 10; ++i) {
        const u32 word = 0x5000 + i;
        expected_10.push_back(word);
        split.MacroWrite(&engine, inline_data, word, false);
        const u64 pos = split.CommandCapturePosition();
        CHECK(pos >= prev_pos);
        CHECK(pos > H::WritePosition(split));
        prev_pos = pos;
    }
    split.Drain();
    CHECK(H::WritePosition(split) == prev_pos);
    REQUIRE(engine.macro_runs.size() == 1);
    CHECK(engine.macro_runs[0].method == inline_data);
    CHECK(engine.macro_runs[0].words == expected_10);

    // 130 words split cleanly across MaxRun (128 + 2) while CommandCapturePosition() stays monotonic.
    engine.macro_runs.clear();
    std::vector<u32> expected_130;
    for (u32 i = 0; i < 130; ++i) {
        const u32 word = 0x6000 + i;
        expected_130.push_back(word);
        split.MacroWrite(&engine, inline_data, word, false);
        const u64 pos = split.CommandCapturePosition();
        CHECK(pos >= prev_pos);
        prev_pos = pos;
    }
    split.Drain();
    CHECK(H::WritePosition(split) == prev_pos);
    REQUIRE(engine.macro_runs.size() == 2);
    CHECK(engine.macro_runs[0].words == std::vector<u32>(expected_130.begin(), expected_130.begin() + 128));
    CHECK(engine.macro_runs[1].words == std::vector<u32>(expected_130.begin() + 128, expected_130.end()));

    // NoteListCut() closes open Kind::Regs | Direct, Kind::Run, and non-direct Kind::Regs entries.
    H::CutTargetMode(split, RT::CutTarget::Writer);
    const u64 before_direct = H::WritePosition(split);
    split.MacroWrite(&engine, 0x200, 1, true);
    split.NoteListCut();
    CHECK(H::WritePosition(split) > before_direct);
    CHECK(H::LastWriter(split) == H::WritePosition(split));
    CHECK(H::CutTarget(split) == H::LastWriter(split));

    const u64 before_run = H::WritePosition(split);
    split.MacroWrite(&engine, inline_data, 777, false);
    split.NoteListCut();
    CHECK(H::WritePosition(split) > before_run);
    CHECK(H::LastWriter(split) == H::WritePosition(split));
    CHECK(H::CutTarget(split) == H::LastWriter(split));

    const u64 writer_after_run = H::LastWriter(split);
    split.Method(&engine, 0x200, 55, true, nullptr);
    split.NoteListCut();
    CHECK(H::WritePosition(split) > writer_after_run);
    CHECK(H::LastWriter(split) == writer_after_run);
    CHECK(H::CutTarget(split) == writer_after_run);
    split.Drain();
}

