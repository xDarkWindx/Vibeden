#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Extract complete unmodified puller functions, not a second parser. Hardware-only branches
# retain their symbols and deliberately fail in the fixture if a test accidentally takes them.
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[2]
overlay=Path(sys.argv[2]) if len(sys.argv)>2 else None
def read(rel):
    path=overlay/rel if overlay else root/'src'/rel
    if not path.exists(): path=root/'src'/rel
    return path.read_text()
s=read('video_core/engines/puller.cpp')
def function(name):
    start=s.index(name)
    opening=s.index('{',start)
    depth=1
    end=opening+1
    while depth:
        depth += (s[end]=='{')-(s[end]=='}')
        end+=1
    return s[start:end]
functions=[function(n) for n in ('void Puller::BeginSuspension(', 'void Puller::CheckSuspensionAlarm(', 'bool Puller::CanResumeNativeAcquire(', 'bool Puller::LookAtNativeAcquire(', 'bool Puller::ResumeNativeAcquire(', 'void Puller::CallPullerMethod(', 'void Puller::CallMultiMethod(', '[[nodiscard]] bool Puller::ExecuteMethodOnEngine(')]
# The register file of the real Maxwell3D names two enums that live in the heavy gpu.h (RenderTargetFormat, DepthFormat),
# which the fixture replaces: they are copied from it, unmodified, next to the extracted puller.
gpu=read('video_core/gpu.h')
def enum_of(name):
    start=gpu.index('enum class '+name)
    return gpu[start:gpu.index('};',start)+2]
Path(sys.argv[1]).with_name('gpu_enums.h').write_text('#pragma once\n#include "common/common_types.h"\nnamespace Tegra {\n'+enum_of('RenderTargetFormat')+'\n'+enum_of('DepthFormat')+'\n}\n')
def anonymous_namespace():
    # The whole helper namespace of puller.cpp, unmodified: the front helpers grow with the policies (acquire_answer, the
    # release notes, the fence modes) and a list of the ones the Puller bodies need went stale every time (CLH-FIX).
    start=s.index('namespace {\n')
    end=s.index('} // Anonymous namespace')+len('} // Anonymous namespace')
    return s[start:end]
Path(sys.argv[1]).write_text('''#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <optional>
#include "common/assert.h"
#include "common/logging.h"
#include "core/core.h"
#include "video_core/dma_pusher.h"
#include "video_core/gpu_split.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/memory_manager.h"
#include "video_core/control/channel_state.h"
#include "video_core/back_thread_stats.h"
#include "video_core/list_diag/thread_mark.h"
#include "core/policy_registry.h"
#include "common/log_budget.h"
#include "video_core/macro_read_md_memory.h"
#include "common/settings.h"
#include "video_core/accuracy_parts.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/video_core.h"
namespace Tegra::Engines {
'''+anonymous_namespace()+'\n'+'\n'.join(functions)+'\n}\n')
# The full real front consumers and runners, including all non-macro branches. Only their
# storage/hardware collaborators are supplied by the fixture headers. JIT is not enabled here.
front = []
for engine, filename in [('Maxwell3D','maxwell_3d'), ('KeplerCompute','kepler_compute')]:
    s=read(f'video_core/engines/{filename}.cpp')
    for method in ['FrontCallMethod', 'FrontCallMultiMethod', 'FrontRunMacro']:
        front.append(function(f'void {engine}::{method}('))
    if engine == 'Maxwell3D':
        front.append(function('bool Maxwell3D::FrontRunOnBack('))
        front.append(function('void Maxwell3D::RunOnBackThunk('))
    if engine == 'KeplerCompute':
        front.append(function('KeplerCompute::InlineQmdPlan KeplerCompute::FrontPrepareInlineQmd('))
        front.append(function('void KeplerCompute::FrontCommitInlineQmd('))
    s=read(f'video_core/engines/{filename}.h')
    if engine == 'Maxwell3D':
        body=function('[[nodiscard]] bool FrontRunsMacros()')
        front.append(body.replace('[[nodiscard]] bool FrontRunsMacros()', 'bool Maxwell3D::FrontRunsMacros()'))
    else:
        body=function('[[nodiscard]] bool FrontRunsMacros()')
        front.append(body.replace('[[nodiscard]] bool FrontRunsMacros()', 'bool KeplerCompute::FrontRunsMacros()'))
with Path(sys.argv[1]).open('a') as output:
    output.write('''
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/native_qmd.h"
namespace Tegra::Engines::FrontSimNote {
// MD-0: the fixture's Maxwell3D has no register layout; the real front_sim_note.h is tested by tools/cq-harness.
inline void NoteSentMethod(VideoCommon::MacroReadSim::Simulation&, const u32*, u32, u32, u64) {}
} // namespace Tegra::Engines::FrontSimNote
namespace Tegra::Engines {
constexpr u32 MacroRegistersStart=0xe00;
'''+ '\n'.join(front)+'\n}\n')
