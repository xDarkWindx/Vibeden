// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/engines/engine_interface.h"
#include "video_core/gpu_split.h"
namespace Tegra::Engines {
class KeplerCompute : public EngineInterface {
public:
    bool front{true}; bool FrontRunsMacros() const { return front; }
    void FrontCallMethod(Core::System&,VideoCommon::GpuSplit&,u32,u32,bool,const GPUVAddr*) {}
    void FrontCallMultiMethod(Core::System&,VideoCommon::GpuSplit&,u32,const u32*,u32,u32,const GPUVAddr*) {}
    void CallMethod(Core::System&,u32,u32,bool) override {}
    void CallMultiMethod(Core::System&,u32,const u32*,u32,u32) override {}
};
}
