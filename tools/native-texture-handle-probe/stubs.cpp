// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Stubs: zeroed Settings::values (everything off), Setting<bool>::operator bool const&, Log::Stop.
alignas(64) char settings_blob[1 << 22] __asm__("_ZN8Settings6valuesE");
static const bool kFalse = false;
extern "C" const bool& setting_false() __asm__("_ZNK8Settings7SettingIbLb0EEcvRKbEv");
extern "C" const bool& setting_false() { return kFalse; }
extern "C" void log_stop() __asm__("_ZN6Common3Log4StopEv");
extern "C" void log_stop() {}
