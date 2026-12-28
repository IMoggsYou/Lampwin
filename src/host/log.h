// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <cstdint>
#include <string>

// Host log: %LOCALAPPDATA%\MacWin\host.log. Each start moves the previous one to
// host.old.log; past 4 MB it starts over the same way.
void LogInit(bool traceAnimations = false);
bool TraceAnimations();
void TraceSwitch(uint64_t sequence, unsigned long pid, const wchar_t* result, int frames = -1,
                 unsigned long lagMs = 0);
void LogClose();
void Log(const wchar_t* fmt, ...);
std::wstring LogPath();

// %APPDATA%\MacWin (settings) and %LOCALAPPDATA%\MacWin (log), created on demand.
std::wstring RoamingDataDir();
std::wstring LocalDataDir();
