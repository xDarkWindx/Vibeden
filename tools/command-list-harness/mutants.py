#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Copied sources only; assertion-only classification is the shared production executor."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[2]
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT/'tools/common'))
from catch2_executor import ExecutorError,run_controls,list_cases,run_case,case_spec
OUT=Path(os.environ.get('CMD_DIAG_MUTANTS_OUT','/tmp/command-list-mutants'))
CXX=os.environ.get('CXX','g++')
# Include flags (the fmt 10+ headers on a cloud image with fmt 9) come from CMD_DIAG_INCLUDES, as in run.sh.
MUTANTS={
 'maxwell-early-run':('engines/maxwell_3d.cpp','if (amount == methods_pending) {','if (amount != 0) {'),
 # Three loops in KeplerCompute::FrontCallMultiMethod pass this flag; the case of this name reaches the first (registers 0xe00 and up).
 'kepler-early-run':('engines/kepler_compute.cpp','method >= 0xe00 && method < fs.registers.size()) {\n        for (u32 i = 0; i < amount; ++i) {\n            FrontCallMethod(system, split, method, base_start[i], methods_pending - i <= 1, segment','method >= 0xe00 && method < fs.registers.size()) {\n        for (u32 i = 0; i < amount; ++i) {\n            FrontCallMethod(system, split, method, base_start[i], true, segment'),
 'maxwell-drop-continuation':('engines/maxwell_3d.cpp','fs.parameters.insert(fs.parameters.end(), base_start, base_start + amount);','fs.parameters.assign(base_start, base_start + amount);'),
 'kepler-drop-continuation':('engines/kepler_compute.cpp','fs.parameters.push_back(argument);','fs.parameters.assign(1, argument);'),
 'compute-front-as-observed':('dma_pusher.cpp','''if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
                        compute->FrontCallMultiMethod''','''if constexpr (Observe) if (command_observation) command_observation->Ring({base_start,num_methods}, dma_state.dma_word_offset / 4);
                        compute->FrontCallMultiMethod'''),
 'ready-after-deadline':('list_diag/cmd.h','if (next == State::Ready && Expired())','if (false && next == State::Ready && Expired())'),
 'no-copy':('list_diag/cmd.h','        env.Copy(r);','        (void)0;'),
 'wrong-tick':('list_diag/cmd.h','r.tick = env.Submit();','r.tick = env.Submit()+1;'),
 'no-completion':('list_diag/cmd.h','while (!env.Complete(r.tick))','while (false && !env.Complete(r.tick))'),
 'no-invalidate':('list_diag/cmd.h','            env.Invalidate();','            (void)0;'),
 'no-map-validation':('list_diag/cmd.h','else if (!env.Validate(r))','else if (false && !env.Validate(r))'),
 'ready-after-cancel':('list_diag/cmd.h','if (state != State::Pending) return false;','if (false && state != State::Pending) return false;'),
 'free-incomplete':('list_diag/cmd.h','env.Quarantine(r.tick);\n                return;','env.ReleaseCompleted();\n                return;'),
 'stale-unprepared-final':('list_diag/cmd.h','request->state == State::Ready && generation()','generation()'),
 'stale-unprepared-word':('list_diag/cmd.h','if (r.state != State::Ready) { ++unavailable; return; }','(void)0;'),
 'capture-disabled':('dma_pusher.cpp','if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {\n            try {','if (true) {\n            try {'),
 'no-word-generation':('list_diag/cmd.h','if (generation() != r.generation)','if (false && generation() != r.generation)'),
 'no-slot-limit':('list_diag/cmd.h','if (slot) { ++busy; return {}; }','if (false && slot) { ++busy; return {}; }'),
 'no-size-limit':('list_diag/cmd.h','id.bytes > MaxBytes','false'),
 'no-ledger-limit':('list_diag/cmd.h','ledger.size() + dependencies.size() == MaxEvidence','false'),
 'no-contamination':('list_diag/cmd.h','|| session->contaminated ||','|| false ||'),
 'cross-owner-origin':('list_diag/cmd.h','it->epoch == dependency.epoch && ',' '),
 'no-normal-retirement':('list_diag/cmd.h','if (retired) retire(std::move(*retired));','(void)retire;'),
 'no-allocation-pin':('list_diag/cmd.h','retired.emplace(std::move(allocation));','return false;'),
 'no-AMG-qualification':('list_diag/cmd.h','AMG-not-proven;limited-dependency','limited-dependency'),
 'promote-rejected-prefix':('list_diag/cmd.h',' && !e.qualified',''),
 'reset-detail-budget':('list_diag/cmd.h','session->logged_differences.fetch_add(1, std::memory_order_relaxed) < 16','first_differences.size() < 16'),
 'no-unknown-count':('list_diag/cmd.h','session->unknown_words += unavailable;','(void)0;'),
 'no-class-count':('list_diag/cmd.h','++classes[static_cast<size_t>(kind)];','(void)0;'),
 'implicit-alias-cmd':('list_diag/config.h','parts = PartPop | PartBlk | PartList;','parts = PartPop | PartBlk | PartList | PartCmd;'),
 'puller-as-observed':('dma_pusher.cpp','''        if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
        puller.CallMultiMethod''','''        if constexpr (Observe) if (command_observation) command_observation->Ring({base_start,num_methods}, dma_state.dma_word_offset / 4);
        puller.CallMultiMethod'''),
 'front-as-observed':('dma_pusher.cpp','''if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
                        maxwell3d->FrontCallMultiMethod''','''if constexpr (Observe) if (command_observation) command_observation->Ring({base_start,num_methods}, dma_state.dma_word_offset / 4);
                        maxwell3d->FrontCallMultiMethod'''),
 'no-ring-observation':('gpu_split.cpp','if (observation) observation->Ring({reinterpret_cast<const u32*>(entry + head), piece}, word_offset);','(void)observation;'),
 'macro-end-no-clear':('gpu_split.cpp','        ClearNativeFailures(reinterpret_cast<Tegra::Engines::EngineInterface*>(entry[1]));\n        return 2;','        return 2;'),
 'no-immediate-publish':('gpu_split.cpp','Commit(words);\n    NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);\n    Publish();','Commit(words);\n    NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);'),
 'no-suffix-resume':('dma_pusher.cpp','id.resume = command_resume_offset;','id.resume = 0;'),
 # docs/speed-round.md V1.2: the native acquire's fences when a suspended channel is checked again.
 'acquire-check-ignores-idle':('engines/puller.cpp','acquire_fences.OnCheck(EffectiveFencesMode(dma_pusher).mode, idle)','acquire_fences.OnCheck(EffectiveFencesMode(dma_pusher).mode, true)'),
 # docs/draw-path-plan.md 32.202: idle in effect only where read traps arm.
 'acquire-check-ignores-effective':('engines/puller.cpp','acquire_fences.OnCheck(EffectiveFencesMode(dma_pusher).mode, idle)','acquire_fences.OnCheck(AcquireFencesMode(), idle)'),
 'acquire-effective-ignores-channel':('engines/puller.cpp','ReadBackTraps(), dma_pusher.memory_manager.UsesNativeTiling())','ReadBackTraps(), true)'),
 'acquire-effective-ignores-read-back':('engines/puller.cpp','ReadBackTraps(), dma_pusher.memory_manager.UsesNativeTiling())','true, dma_pusher.memory_manager.UsesNativeTiling())'),
 'acquire-idle-release-forces':('engines/puller.cpp','ReleaseFences(false);\n            observed','ReleaseFences(true);\n            observed'),
 'acquire-idle-release-no-reread':('engines/puller.cpp','            observed = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);\n            matched = native_acquire->Matches(observed);\n            break;\n        case NativeAcquireFences::Action::Force:','            break;\n        case NativeAcquireFences::Action::Force:'),
 'acquire-idle-force-no-reread':('engines/puller.cpp','BackStats::shared.acquire_idle_force_ticks);\n            matched = native_acquire->Matches(observed);','BackStats::shared.acquire_idle_force_ticks);'),
 'acquire-forced-wait-releases':('engines/puller.cpp','dma_pusher.rasterizer->ReleaseFences(true);\n        word','dma_pusher.rasterizer->ReleaseFences(false);\n        word'),
 'bc1-b5-cached-cut-ignores-halt':('gpu_split.h','''            WaitListCutSlow(digest, digest_context, classify);
        } else {
            RenderThread::ThrowIfFatalHalt();
        }''','''            WaitListCutSlow(digest, digest_context, classify);
        }'''),
 'bc1-b5-slow-early-cut-ignores-halt':('gpu_split.cpp','''    if (!active || consumed_cache >= cut_target) {
        RenderThread::ThrowIfFatalHalt();
        return;''','''    if (!active || consumed_cache >= cut_target) {
        return;'''),
 'bc1-b5-waiting-cut-skips-render':('gpu_split.cpp','    (void)RenderThread::WaitForRenderAtDrain();','    (void)0;'),
 'bc1-d11-space-flushes-carry':('gpu_split.cpp','    if (drain || RenderThread::front_asks_carried.load(std::memory_order_acquire)) {',
                                '    if (drain || front_waiting.load(std::memory_order_seq_cst) || RenderThread::front_asks_carried.load(std::memory_order_acquire)) {'),
 # docs/critical-path-study.md 10.129 N1: the hook reads the guest write mark; asked before the back reached the cut, a
 # report of an entry before the cut could be missed.
 'n1-mark-before-consumed':('gpu_split.cpp','    WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_target; });',
                            '''    if (cut_render_wait != RenderThread::CutRenderWait::All) {
        RenderThread::CutRequest early_request{cut_render_wait};
        (void)RenderThread::WaitForRenderAtCut(early_request);
    }
    WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_target; });'''),
 'n1-mark-skips-render':('gpu_split.cpp','    (void)RenderThread::WaitForRenderAtCut(request);','    (void)request;'),
 # N1 verify: the words around the one full wait, and the counters.
 'n1-verify-digest-after-full':('gpu_split.cpp','''    const bool covered = request.behind && digest != nullptr && digest(digest_context, &before);
    [[maybe_unused]] const bool full_waited = RenderThread::WaitForRenderAtDrain();''','''    [[maybe_unused]] const bool full_waited = RenderThread::WaitForRenderAtDrain();
    const bool covered = request.behind && digest != nullptr && digest(digest_context, &before);'''),
 'n1-verify-skips-full-wait':('gpu_split.cpp','    [[maybe_unused]] const bool full_waited = RenderThread::WaitForRenderAtDrain();','    [[maybe_unused]] const bool full_waited = false;'),
 'n1-verify-disagree-uncounted':('gpu_split.cpp','''        counters.disagree.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutRenderWait]''','''        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutRenderWait]'''),
 'n1-behind-uncounted':('gpu_split.cpp','        counters.behind.fetch_add(1, std::memory_order_relaxed);\n',''),
 # docs/critical-path-study.md 10.129 N2: the front's writer notes and the cut's target.
 'n2-other-engine-entry-uncounted':('gpu_split.cpp','        front_engine_other = engine == nullptr || engine->engine_type != Tegra::Engines::EngineTypes::Maxwell3D;',
                                    '        front_engine_other = engine == nullptr;'),
 # 10.174 item 4: the 3D engine taken for another (an inverted compare). The one above takes every engine for the 3D one.
 'n2-3d-engine-is-other':('gpu_split.cpp','        front_engine_other = engine == nullptr || engine->engine_type != Tegra::Engines::EngineTypes::Maxwell3D;',
                          '        front_engine_other = engine == nullptr || engine->engine_type == Tegra::Engines::EngineTypes::Maxwell3D;'),
 'n2-method-not-noted':('gpu_split.h','        NoteCutWriter(RenderThread::CutRingEntry::Method, engine, method);\n',''),
 'n2-macro-write-not-noted':('gpu_split.h','        NoteCutWriter(RenderThread::CutRingEntry::MacroWrite, engine, method);\n',''),
 'n2-multi-not-noted':('gpu_split.cpp','    NoteCutWriter(RenderThread::CutRingEntry::Multi, engine, noted_method);\n',''),
 'n2-call-not-noted':('gpu_split.h','''        Commit(2 + payload);
        NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);
    }

    /// MD-0''','''        Commit(2 + payload);
    }

    /// MD-0'''),
 'n2-mask-ignored':('gpu_split.cpp','        engine != nullptr && method < engine->execution_mask.size() && engine->execution_mask[method];',
                    '        engine != nullptr && method < engine->execution_mask.size();'),
 'n2-cut-ignores-writer':('gpu_split.h','            cut_target = note_writers ? NoteCutTargets() : write_position;',
                          '            cut_target = note_writers ? (NoteCutTargets(), write_position) : write_position;'),
 'n2-queued-release-lowered':('gpu_split.cpp','    const u64 target = RenderThread::PlanCutTarget(cut_target_mode, cut_target, write_position, last_writer_position);',
                              '    const u64 target = RenderThread::PlanCutTarget(cut_target_mode, 0, write_position, last_writer_position);'),
 'n2-verify-writer-target-unset':('gpu_split.cpp','''        cut_writer_target = RenderThread::PlanCutTarget(RenderThread::CutTarget::Writer, cut_writer_target,
                                                        write_position, last_writer_position);''','''        (void)RenderThread::PlanCutTarget(RenderThread::CutTarget::Writer, cut_writer_target, write_position,
                                          last_writer_position);'''),
 # N2 verify: the classification around the one wait of sync, and the counters.
 'n2-verify-classifies-after-sync':('gpu_split.cpp','''        WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_writer_target; });''',
                                    '''        WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_target; });'''),
 'n2-verify-disagree-uncounted':('gpu_split.cpp','''        counters.disagree.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutTarget]''','''        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutTarget]'''),
 'n2-verify-uncovered-as-compared':('gpu_split.cpp','''    if (!covered || !classify(context, &after)) {
        counters.uncovered.fetch_add(1, std::memory_order_relaxed);''','''    if (!covered || !classify(context, &after)) {
        counters.compared.fetch_add(1, std::memory_order_relaxed);'''),
 'n2-shortened-uncounted':('gpu_split.cpp','        counters.shortened.fetch_add(1, std::memory_order_relaxed);\n',''),
 'n2-cuts-uncounted':('gpu_split.cpp','    counters.cuts.fetch_add(1, std::memory_order_relaxed);\n    if ((verify','    if ((verify'),
 'n2-classify-not-passed':('dma_pusher.cpp','''                cut_split.WaitListCut(&DigestCutEntryWords, &entry_words, &ClassifyCutEntry);''',
                           '''                cut_split.WaitListCut(&DigestCutEntryWords, &entry_words, nullptr);'''),
 'n1-verify-compares-caught-up':('gpu_split.cpp','    if (!request.behind) {\n        return;\n    }\n    u64 after = 0;','    u64 after = 0;'),

 'fm-1-copies-the-one-shot': ('engines/maxwell_3d.cpp',
    'if (fs.parameters.empty() && amount == methods_pending) {',
    'if (false && fs.parameters.empty() && amount == methods_pending) {'),

}
def build(directory,mutation=None):
    directory.mkdir(parents=True,exist_ok=True)
    target=None
    if mutation:
        rel,old,new=mutation
        source=ROOT/'src/video_core'/rel
        text=source.read_text()
        if text.count(old)!=1: raise ExecutorError(f'{rel}: pattern count {text.count(old)}')
        target=directory/'video_core'/rel
        target.parent.mkdir(parents=True,exist_ok=True)
        target.write_text(text.replace(old,new))
    subprocess.run([sys.executable,'-I',str(HERE/'extract.py'),str(directory/'puller.cpp'),str(directory)],check=True)
    binary=directory/'tests'
    binary.unlink(missing_ok=True)
    source=lambda rel: str(target if target and target.name==Path(rel).name and target.suffix=='.cpp' else ROOT/rel)
    args=[CXX,'-std=c++20','-O2','-pthread','-DFMT_HEADER_ONLY','-ffunction-sections','-fdata-sections',*os.environ.get('CMD_DIAG_INCLUDES','').split(),'-I',str(directory),'-I',str(HERE/'fakes'),'-I',str(ROOT/'src'),source('src/video_core/dma_pusher.cpp'),source('src/video_core/gpu_split.cpp'),str(ROOT/'src/video_core/gpu_thread_placement.cpp'),str(directory/'puller.cpp'),str(HERE/'integration.cpp'),str(ROOT/'src/tests/video_core/command_list_diag.cpp'),'-Wl,--gc-sections','-lCatch2Main','-lCatch2','-o',str(binary)]
    with (directory/'build.log').open('w') as log: subprocess.run(args,check=True,stdout=log,stderr=subprocess.STDOUT)
    return binary

def exercise(binary,directory,protocol):
    cases=list_cases(binary,'[cmd-diag],[cmd-integration]',dict(os.environ))
    killed=[]
    for i,name in enumerate(cases):
        env=dict(os.environ)
        # The fence cases of mode idle are hidden from the plain runs and get their policies named here, as run.sh does
        # (read once; with read traps, 32.202, unless the case says without; idle and trap-early are the defaults since
        # draw-path-plan.md 32.215, so "without" names native_read_back=fence).
        if 'idle without read traps' in name: env['EDEN_POLICY']='native_acquire_fences=idle,native_read_back=fence'
        elif 'native acquire fences (V1.2), idle' in name: env['EDEN_POLICY']='native_acquire_fences=idle,native_read_back=trap-early'
        outcome=run_case(binary,case_spec(name),env,directory/f'{i}.xml',protocol)
        if outcome=='kill': killed.append(name)
    return cases,killed

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    protocol=run_controls(OUT/'controls',dict(os.environ))
    subprocess.run([sys.executable,'-I',str(HERE/'extract.py'),str(OUT/'puller.cpp')],check=True)
    requested=sys.argv[1:]
    if requested and set(requested)-set(MUTANTS): raise ExecutorError('unknown mutant')
    names,killed=exercise(build(OUT/'control'),OUT/'control',protocol)
    print(f'control: {len(killed)}/{len(names)}',flush=True)
    if killed: raise ExecutorError(str(killed))
    for name,mutation in MUTANTS.items():
        if requested and name not in requested: continue
        directory=OUT/name
        names,killed=exercise(build(directory,mutation),directory,protocol)
        print(f'{name}: {len(killed)}/{len(names)} '+str(killed),flush=True)
        if not killed: return 1
    return 0
if __name__=='__main__':
    try: sys.exit(main())
    except (ExecutorError,subprocess.CalledProcessError) as error:
        print(f'EXECUTOR ERROR: {error}',file=sys.stderr); sys.exit(2)
