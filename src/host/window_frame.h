// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <math.h>
#include "common/names.h"

// The box of a window's region on screen, physical px. With a region (MacWin's corners, or
// a program's own shape) DWM's extended frame bounds are the whole window rect, invisible
// resize border included; the DLL crops its snapshot to this box, so the genie must start
// from it too. Region coordinates are the window's own: scaled for a DPI-virtualized one.
inline bool RegionScreenRect(HWND hwnd, RECT* out) {
    RECT box, win;
    if (GetWindowRgnBox(hwnd, &box) == ERROR || IsRectEmpty(&box) || !GetWindowRect(hwnd, &win)) return false;
    const UINT windowDpi = GetDpiForWindow(hwnd);
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    const float scale = windowDpi ? (float)dpiX / (float)windowDpi : 1.0f;
    RECT r = {win.left + (LONG)lroundf(box.left * scale), win.top + (LONG)lroundf(box.top * scale),
              win.left + (LONG)lroundf(box.right * scale), win.top + (LONG)lroundf(box.bottom * scale)};
    IntersectRect(out, &r, &win);
    return !IsRectEmpty(out);
}

inline float WindowCorners(HWND hwnd, float& radius, float& smoothing) {
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    const float scale = (float)dpiY / 96.0f;
    if (IsZoomed(hwnd)) {
        radius = smoothing = 0;
        return scale;
    }
    // A region alone says nothing about the app's shape. Only a successful cut
    // supplies these metrics. Never impose the global radius on another mask.
    RECT rgnBox;
    if (GetWindowRgnBox(hwnd, &rgnBox) != ERROR) {
        const auto shape = (uintptr_t)GetPropW(hwnd, MACWIN_REGION_PROP);
        const UINT dpi = GetDpiForWindow(hwnd);
        radius = smoothing = 0;
        if (dpi && shape && (shape >> 8) <= 1024 && (shape & 255) <= 100) {
            radius = (float)(shape >> 8) * (float)dpiY / (float)dpi;
            smoothing = (float)(shape & 255) / 100.0f;
        }
    } else {
        DWORD pref = DWMWCP_DEFAULT;
        DwmGetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
        const float dwmRadius = pref == DWMWCP_DONOTROUND ? 0.0f : pref == DWMWCP_ROUNDSMALL ? 4.0f : 8.0f;
        radius = dwmRadius * scale;
        smoothing = 0.0f;
    }
    return scale;
}
