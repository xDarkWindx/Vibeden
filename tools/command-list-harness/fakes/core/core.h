// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace Tegra { class GPU; }
namespace Core { class System { public: void RegisterHostThread() {} bool powered{true}; bool IsPoweredOn() const { return powered; } Tegra::GPU& GPU(); }; }
