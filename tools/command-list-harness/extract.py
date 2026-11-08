#!/usr/bin/env python3
# Extract complete unmodified puller functions, not a second parser. Hardware-only branches
# retain their symbols and deliberately fail in the fixture if a test accidentally takes them.
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[2]
s=(root/'src/video_core/engines/puller.cpp').read_text()
def function(name):
    start=s.index(name)
    opening=s.index('{',start)
    depth=1
    end=opening+1
    while depth:
        depth += (s[end]=='{')-(s[end]=='}')
        end+=1
    return s[start:end]
functions=[function(n) for n in ('bool Puller::CanResumeNativeAcquire(', 'bool Puller::ResumeNativeAcquire(', 'void Puller::CallPullerMethod(', 'void Puller::CallMultiMethod(', '[[nodiscard]] bool Puller::ExecuteMethodOnEngine(')]
Path(sys.argv[1]).write_text('''#include "common/assert.h"
#include "common/logging.h"
#include "video_core/dma_pusher.h"
#include "video_core/gpu_split.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/memory_manager.h"
#include "video_core/control/channel_state.h"
#include "video_core/back_thread_stats.h"
#include "video_core/list_diag/thread_mark.h"
namespace Tegra::Engines {
namespace {
'''+function('u32 ReadNativeSemaphoreWord(')+'\n'+function('template <typename Func>\nvoid OnBack(')+'\n'+function('void DrainBack(')+'''
}
'''+ '\n'.join(functions)+ '\n}\n')
