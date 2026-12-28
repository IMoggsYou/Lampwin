// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once

#include <windows.h>

// Only the test window and its observer exchange this record. Keep it identical
// across bitness and avoid file or console I/O between ShowWindow and WM_PAINT.
struct ShowTiming {
    DWORD window;
    DWORD ordinal;
    LONGLONG show;
    LONGLONG returned;
    LONGLONG paint;
    LONGLONG painted;
};
static_assert(sizeof(ShowTiming) == 40);

inline LONGLONG ShowTick() {
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    return tick.QuadPart;
}
