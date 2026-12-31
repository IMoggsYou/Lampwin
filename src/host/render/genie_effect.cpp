// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
// Portions ported from the Windhawk mod "MacOS Minimize Animation" (MIT, Abdullah Masood
// and Potassiumuncher); see THIRD_PARTY_NOTICES.md.

#include "host/render/genie_effect.h"
#include <shellscalingapi.h>
#include <math.h>
#include "common/shadow_look.h"

#define COMPAT_TASKBAR_HEIGHT 70

namespace {

const float kClassicSpread = 0.65f;   // rows nearest the dock lead the morph

// Union of the monitors involved (the window's own and the one the genie funnels
// to), so a window on another monitor than the dock target is never clipped.
RECT GetGenieMonitorUnion(const RECT& winRect, HMONITOR hDockMon) {
    RECT winMon;
    HMONITOR hWinMon = MonitorFromRect(&winRect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO wmi = {sizeof(wmi)};
    winMon = (hWinMon && GetMonitorInfoW(hWinMon, &wmi)) ? wmi.rcMonitor : winRect;

    RECT dockMon;
    MONITORINFO dmi = {sizeof(dmi)};
    dockMon = (hDockMon && GetMonitorInfoW(hDockMon, &dmi)) ? dmi.rcMonitor : winMon;

    RECT u;
    u.left = winMon.left < dockMon.left ? winMon.left : dockMon.left;
    u.top = winMon.top < dockMon.top ? winMon.top : dockMon.top;
    u.right = winMon.right > dockMon.right ? winMon.right : dockMon.right;
    u.bottom = winMon.bottom > dockMon.bottom ? winMon.bottom : dockMon.bottom;
    return u;
}

// Allow for shadow falloff, then trim the canvas to the monitors in use
// without losing the source window or the dock column.
void SetCanvas(GenieParams* out, int left, int top, int right, int bottom, const RECT& winRect,
               int dockX, const RECT& monUnion) {
    if (out->shadowScale > 0.0f) {
        const int margin = mw::WindowShadow(out->shadowScale).margin;
        left -= margin;
        top -= margin;
        right += margin;
        bottom += margin;
    }
    if (left < monUnion.left) left = monUnion.left;
    if (right > monUnion.right) right = monUnion.right;
    if (top < monUnion.top) top = monUnion.top;
    if (bottom > monUnion.bottom) bottom = monUnion.bottom;

    if (left > winRect.left) left = winRect.left;
    if (right < winRect.right) right = winRect.right;
    if (top > winRect.top) top = winRect.top;
    if (bottom < winRect.bottom) bottom = winRect.bottom;
    if (left > dockX - 16) left = dockX - 16;
    if (right < dockX + 16) right = dockX + 16;

    // The shell can treat a monitor-sized ghost as fullscreen. Keep the
    // original guard for the older styles. A tight modern canvas must not
    // lose the bottom row when the icon is above or beside the window.
    const bool full = left <= monUnion.left && top <= monUnion.top &&
                      right >= monUnion.right && bottom >= monUnion.bottom;
    if (out->style != kGenieModern || full) {
        if (out->style == kGenieModern && bottom == winRect.bottom && top < winRect.top) ++top;
        else --bottom;
    }
    out->canvasLeft = left;
    out->canvasTop = top;
    out->canvasWidth = right - left;
    out->canvasHeight = bottom - top;
    if (out->canvasWidth < 1) out->canvasWidth = 1;
    if (out->canvasHeight < 1) out->canvasHeight = 1;
}

void LampVertex(float tx, float ty, float t, const Geometry& w, const Geometry& i, float* outX, float* outY) {
    const LampFrame f = LampFrame::At(w, i, t);
    const bool side = i.height > 0.5f;
    const float u = side ? ty : tx, v = side ? tx : ty;
    const float cross = side ? w.y + u * w.height : w.x + u * w.width;
    const float along = side ? w.x + v * w.width : w.y + v * w.height;
    const float target = side ? i.x : i.y;
    const float mouth = (side ? i.y : i.x) + (u - 0.5f) * i.width;
    const float middle = side ? w.x + w.width * 0.5f : w.y + w.height * 0.5f;
    const float row = fminf(1.0f, fmaxf(0.0f, target < middle ? 1.0f - v : v));
    const float q = row + f.bend * row * (1.0f - row);
    // Zero slope and curvature at both ends keep the lips of the sheet flat.
    const float mix = f.tail + f.lead * q * q * q * (q * (6.0f * q - 15.0f) + 10.0f);
    const float x = cross + (mouth - cross) * mix;
    const float y = along + (target - along) * f.tail + row * f.reach;
    *outX = side ? y : x;
    *outY = side ? x : y;
}

float ClassicMorph(float v, float tt) {
    float m = tt * (1.0f + kClassicSpread) - (1.0f - v) * kClassicSpread;
    if (m < 0.0f) m = 0.0f;
    if (m > 1.0f) m = 1.0f;
    return m * m * (3.0f - 2.0f * m);
}

// The classic warp: every source row slides towards the dock edge and narrows towards
// the neck, the rows nearest the dock first.
void ClassicVertex(float tx, float ty, float tt, const Geometry& w, const Geometry& d, float* outX, float* outY) {
    bool above = d.height > 0.5f;
    float e = ClassicMorph(above ? 1.0f - ty : ty, tt);
    float idY = w.y + w.height * ty;
    float y = idY + (d.y - idY) * e;
    float width = w.width + (d.width - w.width) * e;
    float cx0 = w.x + w.width * 0.5f;
    float cx = cx0 + (d.x - cx0) * e;
    *outX = cx + (tx - 0.5f) * width;
    *outY = y;
}

float Smoothstep(float a, float b, float x) {
    float s = (x - a) / (b - a);
    s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
    return s * s * (3.0f - 2.0f * s);
}

// The scale effect: the window shrinks to the end rect `e` (its shape fitted into the
// icon). The size leads - the window first draws back, then glides - and both settle
// together, so the motion feels like one gesture rather than a slide.
void ScaleVertex(float tx, float ty, float t, const Geometry& w, const Geometry& e, float* outX, float* outY) {
    const float size = 1.0f - (1.0f - t) * (1.0f - t);
    const float pos = t * t * (3.0f - 2.0f * t);
    const float cx = w.x + w.width * 0.5f + (e.x + e.width * 0.5f - w.x - w.width * 0.5f) * pos;
    const float cy = w.y + w.height * 0.5f + (e.y + e.height * 0.5f - w.y - w.height * 0.5f) * pos;
    const float width = w.width + (e.width - w.width) * size;
    const float height = w.height + (e.height - w.height) * size;
    *outX = cx + (tx - 0.5f) * width;
    *outY = cy + (ty - 0.5f) * height;
}

}  // namespace

LampFrame LampFrame::At(const Geometry& win, const Geometry& icon, float t) {
    const float tail = Smoothstep(0, 1, t * (0.35f + 0.65f * t));
    const float remaining = 1.0f - t;
    const float head = 1.0f - Smoothstep(0, 1, remaining * remaining * (1.0f - 0.65f * t));
    const bool side = icon.height > 0.5f;
    const float start = side ? win.x : win.y;
    const float extent = side ? win.width : win.height;
    const float end = side ? icon.x : icon.y;
    // Stretch only across the gap outside the visible frame. A target
    // inside the window may shrink the sheet but must never invert it.
    const float gap = end - fminf(start + extent, fmaxf(start, end));
    return {tail, head - tail, 1.2f * (t - 0.5f), gap * (head - tail)};
}

HWND FindTaskbarForMonitor(HMONITOR hMon) {
    HWND hMainTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    HMONITOR mainMon = MonitorFromWindow(hMainTray, MONITOR_DEFAULTTOPRIMARY);
    if (hMon == mainMon || !hMon) return hMainTray;
    HWND hSecTray = nullptr;
    while ((hSecTray = FindWindowExW(nullptr, hSecTray, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr) {
        if (MonitorFromWindow(hSecTray, MONITOR_DEFAULTTONULL) == hMon) return hSecTray;
    }
    return hMainTray;
}

int DefaultDockX(HMONITOR hMon) {
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(hMon, &mi)) {
        mi.rcMonitor = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    DWORD alignVal = 1, dataSize = sizeof(alignVal);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                 L"TaskbarAl", RRF_RT_REG_DWORD, nullptr, &alignVal, &dataSize);
    int monWidth = mi.rcMonitor.right - mi.rcMonitor.left;
    return alignVal == 0 ? mi.rcMonitor.left + 160 : mi.rcMonitor.left + monWidth / 2;
}

void ShatterGrid(int w, int h, int cells, int* cols, int* rows) {
    const float aspect = h > 0 ? (float)w / (float)h : 1.0f;
    *cols = aspect >= 1.0f ? cells : (int)lroundf(cells * aspect);
    *rows = aspect >= 1.0f ? (int)lroundf(cells / aspect) : cells;
    if (*cols < 3) *cols = 3;
    if (*rows < 3) *rows = 3;
}

bool ComputeGenieParams(const RECT& r, HMONITOR hMon, const DockTarget& dock, int style, GenieParams* out) {
    int dockX = dock.x;
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    Geometry wGeom = {(float)r.left, (float)r.top, (float)w, (float)h};

    if (style == kGenieZoom) {
        // The window at ~8 % of its size, its own shape, centred on the point.
        out->style = style;
        out->win = wGeom;
        const float cx = wGeom.x + out->impactU * w, cy = wGeom.y + out->impactV * h;
        const float ew = w * kZoomEndScale, eh = h * kZoomEndScale;
        out->icon = {cx - ew * 0.5f, cy - eh * 0.5f, ew, eh};
        // Room for the opening's overshoot around the window.
        const int pad = (int)(fmaxf((float)w, (float)h) * (kZoomOvershoot + 0.02f));
        int left = (int)fminf(wGeom.x - pad, out->icon.x), top = (int)fminf(wGeom.y - pad, out->icon.y);
        int right = (int)ceilf(fmaxf(wGeom.x + w + pad, out->icon.x + ew));
        int bottom = (int)ceilf(fmaxf(wGeom.y + h + pad, out->icon.y + eh));
        SetCanvas(out, left, top, right, bottom, r, (int)cx, GetGenieMonitorUnion(r, hMon));
        return true;
    }

    if (IsShatterStyle(style)) {
        // No dock: the pieces fly up to ~0.6 of the window's diagonal away from it.
        const bool fragments = style == kGenieFragments;
        out->style = style;
        out->win = wGeom;
        int cols, rows;
        ShatterGrid(w, h, fragments ? kFragmentCells : kShatterCells, &cols, &rows);
        out->icon = {(float)cols, (float)rows, (float)(GetTickCount() & 0xFFFF), fragments ? 1.0f : 0.0f};
        const int reach = (int)(sqrtf((float)w * w + (float)h * h) * 0.75f);
        int left = r.left - reach, top = r.top - reach, right = r.right + reach, bottom = r.bottom + reach;
        SetCanvas(out, left, top, right, bottom, r, r.left + w / 2, GetGenieMonitorUnion(r, hMon));
        return true;
    }

    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(hMon, &mi)) {
        mi.rcMonitor = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    const RECT& mon = mi.rcMonitor;
    HWND hTray = FindTaskbarForMonitor(hMon);
    RECT tr = {};
    bool haveTray = hTray && GetWindowRect(hTray, &tr) && tr.bottom - tr.top > 0;
    RECT monUnion = GetGenieMonitorUnion(r, hMon);
    out->style = style;
    out->win = wGeom;
    UINT dpiX = 96, dpiY = 96;
    if (FAILED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) dpiY = 96;
    const float dpiScale = dpiY / 96.0f;

    if (style == kGenieScale) {
        // Into the middle of the icon, or of the taskbar above the guessed x.
        float cx = (float)dockX, cy;
        if (dock.hasRect) {
            cy = (float)dock.y;
        } else if (haveTray) {
            cy = (tr.top + tr.bottom) * 0.5f;
        } else {
            cy = (float)mon.bottom - COMPAT_TASKBAR_HEIGHT * 0.5f * dpiScale;
        }
        // The window's own shape, as large as the icon.
        const float icon = dock.hasRect && dock.size > 0 ? (float)dock.size : 24.0f * dpiScale;
        const float ew = w >= h ? icon : icon * w / h;
        const float eh = w >= h ? icon * h / w : icon;
        out->icon = {cx - ew * 0.5f, cy - eh * 0.5f, ew, eh};

        int left = (int)fminf(wGeom.x, out->icon.x);
        int top = (int)fminf(wGeom.y, out->icon.y);
        int right = (int)ceilf(fmaxf(wGeom.x + wGeom.width, out->icon.x + ew));
        int bottom = (int)ceilf(fmaxf(wGeom.y + wGeom.height, out->icon.y + eh));
        SetCanvas(out, left, top, right, bottom, r, (int)cx, monUnion);
        return true;
    }

    if (style == kGenieClassic) {
        // Funnel to the taskbar edge of the monitor (top if the taskbar is in the upper
        // half), kept outside the window's own span so the row map stays monotonic.
        if (dockX < mon.left) dockX = mon.left;
        if (dockX > mon.right) dockX = mon.right;
        // The taskbar's edge facing the screen, below the icon when its button is known:
        // the window pours into the taskbar and comes out of it. (The mod's screen edge
        // showed the neck running on under the taskbar whenever the ghost window was above
        // it, as on an empty desktop. Ending in the middle of the icon, only when the
        // button was found, made the style look like two different animations.) An
        // auto-hidden taskbar's edge is the screen's.
        float dockY = (float)mon.bottom;
        if (haveTray) {
            const bool trayAtTop = (tr.top + tr.bottom) < (mon.top + mon.bottom);
            dockY = trayAtTop ? (float)(tr.bottom > mon.top ? tr.bottom : mon.top)
                              : (float)(tr.top < mon.bottom ? tr.top : mon.bottom);
        }
        const float bottomF = (float)(r.top + h);
        const bool above = dockY < ((float)r.top + bottomF) * 0.5f;
        if (above) {
            if (dockY > (float)r.top) dockY = (float)r.top;
        } else if (dockY < bottomF) {
            dockY = bottomF;
        }
        float neckW = w * 0.03f;
        if (neckW < 12.0f) neckW = 12.0f;
        if (neckW > 60.0f) neckW = 60.0f;
        out->icon = {(float)dockX, dockY, neckW, above ? 1.0f : 0.0f};

        int left = (r.left < dockX ? r.left : dockX) - w / 2;
        int right = ((r.left + w) > dockX ? (r.left + w) : dockX) + w / 2;
        int top = r.top < (int)dockY ? r.top : (int)dockY;
        int bottom = (r.top + h) > (int)dockY ? (r.top + h) : (int)dockY;
        SetCanvas(out, left, top, right, bottom, r, dockX, monUnion);
        return true;
    }

    const bool side = haveTray && (tr.right - tr.left < tr.bottom - tr.top);
    const float size = dock.hasRect && dock.size > 0 ? (float)dock.size : 22.0f * dpiScale;
    float x = (float)dockX;
    float y = (float)mon.bottom - COMPAT_TASKBAR_HEIGHT * dpiScale;
    if (dock.hasRect) {
        y = (float)dock.y;
    } else if (side) {
        x = (tr.left + tr.right < mon.left + mon.right) ? (float)tr.right : (float)tr.left;
        y = (tr.top + tr.bottom) * 0.5f;
    } else if (haveTray) {
        y = (tr.top + tr.bottom < mon.top + mon.bottom) ? (float)tr.bottom : (float)tr.top;
    }
    out->icon = {x, y, size, side ? 1.0f : 0.0f};

    // Every row stays between the window and the mouth. The moving bend
    // needs no additional width, even on a distant monitor.
    const float half = size * 0.5f;
    int left = (int)floorf(fminf(wGeom.x, x - half));
    int right = (int)ceilf(fmaxf(wGeom.x + wGeom.width, x + half));
    int top = (int)floorf(fminf(wGeom.y, y - half));
    int bottom = (int)ceilf(fmaxf(wGeom.y + wGeom.height, y + half));
    SetCanvas(out, left, top, right, bottom, r, (int)x, monUnion);
    return true;
}

float GenieEase(const GenieParams& g, float raw) {
    if (raw < 0.0f) raw = 0.0f;
    if (raw > 1.0f) raw = 1.0f;
    if (g.style == kGenieClassic || g.style == kGenieModern) return raw;
    if (g.style == kGenieZoom && !g.closing) {
        // Opening (played from t = 1 to 0): out fast, a touch past the window's size (t < 0
        // grows it by about kZoomOvershoot), then settling - easeOutBack.
        const float c = 0.75f, x = raw - 1.0f;
        return 1.0f + (c + 1.0f) * x * x * x + c * x * x;
    }
    if (IsShatterStyle(g.style)) {
        // Closing eases every shard on its own (ShatterVS). Opening plays it backwards
        // (the renderer runs t from 1 to 0), eased out so the pieces slow down as they
        // settle into place instead of hitting it.
        return g.closing ? raw : 1.0f - (1.0f - raw) * (1.0f - raw);
    }
    return raw * raw * raw * (raw * (raw * 6.0f - 15.0f) + 10.0f);
}

float GenieFade(const GenieParams& g, float t) {
    switch (g.style) {
        case kGenieClassic: return 1.0f - Smoothstep(0.8f, 1.0f, t);
        case kGenieScale: return 1.0f - Smoothstep(0.6f, 1.0f, t);
        case kGenieZoom: return 1.0f - Smoothstep(0.65f, 1.0f, t);
        case kGenieShatter:
        case kGenieFragments: return 1.0f - Smoothstep(0.96f, 1.0f, t);   // the pieces fade themselves
        default: return 1.0f - Smoothstep(0.81f, 0.985f, t);
    }
}

void GenieVertex(const GenieParams& g, float tx, float ty, float t, float* outX, float* outY) {
    if (g.style == kGenieClassic) {
        ClassicVertex(tx, ty, t, g.win, g.icon, outX, outY);
    } else if (g.style == kGenieScale || g.style == kGenieZoom) {
        ScaleVertex(tx, ty, t, g.win, g.icon, outX, outY);
    } else {
        LampVertex(tx, ty, t, g.win, g.icon, outX, outY);
    }
}

bool GenieFrameDegenerate(const GenieParams& g, float t) {
    if (GenieFade(g, t) <= 0.0f) return true;
    if (IsShatterStyle(g.style)) return false;   // pieces never collapse to a line
    if (g.style == kGenieModern) {
        const auto f = LampFrame::At(g.win, g.icon, t);
        const float length = g.icon.height > 0.5f ? g.win.width : g.win.height;
        return length * (1.0f - f.tail) + fabsf(f.reach) < 2.0f;
    }
    // The mesh outline is its border, so sampling the four edges bounds it.
    const int n = 8;
    float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
    for (int e = 0; e < 4; ++e) {
        for (int s = 0; s <= n; ++s) {
            float u = (float)s / n;
            float tx = (e == 0 || e == 1) ? u : (e == 2) ? 0.0f : 1.0f;
            float ty = (e == 0) ? 0.0f : (e == 1) ? 1.0f : u;
            float px, py;
            GenieVertex(g, tx, ty, t, &px, &py);
            left = fminf(left, px);
            right = fmaxf(right, px);
            top = fminf(top, py);
            bottom = fmaxf(bottom, py);
        }
    }
    return (right - left) < 2.0f || (bottom - top) < 2.0f;
}
