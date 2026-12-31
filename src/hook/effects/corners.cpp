// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Window corners: cuts the windows of this process to the corner MacWin draws in the
// genie (macOS squircle or a plain round corner, radius from the settings) with a
// window region. Windows 11 itself can only round by 8 px; anything else needs a
// region, and a region switches DWM's frame off for that window: no shadow, no 1 px
// border, no DWM title bar or caption buttons (Windows falls back to the old "basic"
// frame), and no anti-aliasing. So only windows that draw their whole frame themselves
// are cut, including Chromium, Electron and GPUI (Discord Phoenix). Windows with a
// system title bar, a system backdrop or their own transparency keep DWM's frame.
// Maximized and full-screen windows stay square. Windows 11's 8 px circle is DWM's.
//
// The region is the client area, which a region does not change (DWM's extended frame
// bounds collapse to the window rect once a region is set). It follows the window from
// DefWindowProc's WM_WINDOWPOSCHANGED, in the window's own thread, so it is in place
// before the resized window is composed.
//
// What DWM no longer draws, the shade does: a soft two-layer shadow and an anti-aliased
// edge that hides the region's pixel steps, composed by DWM on the GPU (see LayoutShade). And what the region cut
// off - the invisible resize border around the window - the grip gives back.

#include <windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <new>
#include <unordered_map>
#include <vector>
#include <MinHook.h>
#include "common/corner_region.h"
#include "common/names.h"
#include "common/shadow_look.h"
#include "common/strutil.h"
#include "hook/runtime.h"

UINT g_cornersMsg = 0xFFFFFFFFu;   // no message has this number until CornersOnActivate

namespace {

enum : WPARAM { kRefresh = 0, kRemove = 1, kFit = 2 };   // kFit: see FitArranged

// What MacWin did to a window, so it is only redone on a change and undone exactly.
struct Cut {
    RECT frame;      // client area, window coordinates
    UINT dpi = 0;
    int radius;      // px, window coordinates
    int smoothing;   // percent
    bool region;     // our window region is set
    bool hideBorder; // DWM's border is hidden while cut or by the user's preference
    int originalCorner = DWMWCP_DEFAULT;   // may have been set before we were loaded
    HWND shade = nullptr;          // shadow + edge window (with a region only)
    struct ShadeVisuals* vis = nullptr;   // its DirectComposition content (owned)
    HWND grip = nullptr;           // invisible resize border around the window
    int gripW = 0, gripH = 0, gripBand = 0;      // frame size its region was made for
    RECT arranged = {};            // window rect FitArranged gave a snapped window
    bool arrangedSet = false;
};

SRWLOCK g_lock = SRWLOCK_INIT;
std::unordered_map<HWND, Cut> g_cuts;
thread_local int t_cutting = 0;   // our own SetWindowRgn re-enters through WM_WINDOWPOSCHANGED

bool FindCut(HWND h, Cut* out) {
    AcquireSRWLockShared(&g_lock);
    auto it = g_cuts.find(h);
    bool found = it != g_cuts.end();
    if (found && out) *out = it->second;
    ReleaseSRWLockShared(&g_lock);
    return found;
}

// The "Excluded programs" list, matched against this process once per publish.
bool ExcludedHere(const SharedSettings* s) {
    static SRWLOCK lock = SRWLOCK_INIT;
    static uint32_t gen = 0xFFFFFFFFu;
    static bool excluded = false;
    static wchar_t list[MACWIN_LIST_CHARS];
    AcquireSRWLockExclusive(&lock);
    if (gen != s->generation) {
        gen = s->generation;
        excluded = false;
        wchar_t path[MAX_PATH];
        DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
        mw::ImageNames self;
        if (len && len < MAX_PATH && mw::MakeImageNames(path, &self)) {
            SettingsCopyList(s, s->genieExcluded, list, MACWIN_LIST_CHARS);
            excluded = mw::ListMatches(list, self);
        }
    }
    bool r = excluded;
    ReleaseSRWLockExclusive(&lock);
    return r;
}

typedef HRESULT(WINAPI* DwmSetWindowAttribute_t)(HWND, DWORD, LPCVOID, DWORD);
DwmSetWindowAttribute_t DwmSetWindowAttribute_Original;

// Bypasses our own hook (see DwmSetWindowAttribute_Hook).
void SetDwmInt(HWND h, DWORD attr, int value) {
    auto set = DwmSetWindowAttribute_Original ? DwmSetWindowAttribute_Original : DwmSetWindowAttribute;
    set(h, attr, &value, sizeof(value));
}

// DWM refuses reads of DWMWA_BORDER_COLOR, and its corner preference is documented
// as set-only. Keep the latest request even while our own value is in use. Under g_lock.
std::unordered_map<HWND, int> g_programBorder;
std::unordered_map<HWND, int> g_programCorner;

// What MacWin set on a window it does not cut (UpdateLook): Windows' own smooth rounding
// where Windows would leave the window square, and no border. Under g_lock.
struct LookState {
    int corner = DWMWCP_DEFAULT;  // the preference currently set by Lampwin
    bool noBorder = false;   // we set DWMWA_COLOR_NONE
};
std::unordered_map<HWND, LookState> g_looks;

int ProgramValue(const std::unordered_map<HWND, int>& map, HWND h, int fallback) {
    AcquireSRWLockShared(&g_lock);
    auto it = map.find(h);
    const int v = it != map.end() ? it->second : fallback;
    ReleaseSRWLockShared(&g_lock);
    return v;
}

// Ends MacWin's look on a window (it is being cut) without touching DWM: what it had.
LookState TakeLook(HWND h) {
    LookState look;
    AcquireSRWLockExclusive(&g_lock);
    auto it = g_looks.find(h);
    if (it != g_looks.end()) {
        look = it->second;
        g_looks.erase(it);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return look;
}

// A region removes the system material behind the client area. In ChatGPT / Codex
// the sidebar depends on that material, so clipping it can expose the desktop. Never
// change the backdrop, including when an app asks for one after showing its window.
bool HasSystemBackdrop(int type) {
    return type != DWMSBT_AUTO && type != DWMSBT_NONE;
}

bool KnownFrameClass(HWND h) {
    wchar_t cls[64];
    if (!GetClassNameW(h, cls, ARRAYSIZE(cls))) return false;
    return wcsncmp(cls, L"Chrome_WidgetWin_", 17) == 0 || wcscmp(cls, L"Zed::Window") == 0;
}

// Explorer's shell surfaces include taskbar flyouts and Alt+Tab. Keep the
// same exclusion for native rounding and for newly recognized custom frames.
bool InExplorer() {
    static const bool explorer = [] {
        wchar_t path[MAX_PATH];
        mw::ImageNames self;
        const DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
        return len && len < MAX_PATH && mw::MakeImageNames(path, &self) && wcscmp(self.base, L"explorer.exe") == 0;
    }();
    return explorer;
}

// Only custom frames whose client area fills the visible window. Check before
// applying the region, while DWM's extended bounds still describe the visible frame.
bool DrawsOwnFrame(HWND h) {
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    RECT frame, client;
    POINT origin = {0, 0};
    bool ok = SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
              GetClientRect(h, &client) && ClientToScreen(h, &origin);
    if (old) SetThreadDpiAwarenessContext(old);
    if (!ok) return false;
    // The client area may leave out DWM's 1 px border.
    return labs(origin.y - frame.top) <= 1 && labs(origin.x - frame.left) <= 2 &&
           labs(origin.x + client.right - frame.right) <= 2 && labs(origin.y + client.bottom - frame.bottom) <= 2;
}

// Recheck capabilities even after the first cut. A framework can change
// its composition mode or replace a normal frame with a popup at run time.
bool Eligible(HWND h, LONG_PTR style, LONG_PTR ex, bool cut) {
    if (!DwmSetWindowAttribute_Original || InExplorer() || GetAncestor(h, GA_ROOT) != h ||
        ((style & WS_CAPTION) != WS_CAPTION && !(style & WS_THICKFRAME)) ||
        (ex & (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT))) return false;
    int backdrop = DWMSBT_AUTO;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)))) return false;
    const bool known = KnownFrameClass(h);
    const bool direct = (ex & WS_EX_NOREDIRECTIONBITMAP) != 0;
    BOOL nc = TRUE;
    if (direct && (!known || backdrop == DWMSBT_AUTO) &&
        FAILED(DwmGetWindowAttribute(h, DWMWA_NCRENDERING_ENABLED, &nc, sizeof(nc)))) return false;
    if (!mw::CanShapeFrame(known, (style & WS_THICKFRAME) != 0, GetWindow(h, GW_OWNER) != nullptr,
                           direct, nc != FALSE, backdrop)) return false;
    if (ProgramValue(g_programCorner, h, DWMWCP_DEFAULT) == DWMWCP_DONOTROUND) return false;
    // A region collapses DWM's extended bounds to the window rect. Only
    // compare them to the client area while the original frame is visible.
    if (cut) return true;
    RECT box;
    if (GetWindowRgnBox(h, &box) != ERROR) return false;
    DWORD pref = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref))) &&
        pref == DWMWCP_DONOTROUND) {
        return false;
    }
    return DrawsOwnFrame(h);
}

// The client area in window coordinates (the region's coordinates), read in the
// window's own DPI mode; full screen is judged in physical pixels.
bool Measure(HWND h, RECT* frame, bool* fullScreen) {
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    RECT pr, wr, client;
    POINT origin = {0, 0};
    bool ok = GetWindowRect(h, &pr) != FALSE;
    MONITORINFO mi = {sizeof(mi)};
    *fullScreen = ok && GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi) &&
                  pr.left <= mi.rcMonitor.left && pr.top <= mi.rcMonitor.top &&
                  pr.right >= mi.rcMonitor.right && pr.bottom >= mi.rcMonitor.bottom;
    SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(h));
    ok = ok && GetWindowRect(h, &wr) && GetClientRect(h, &client) && ClientToScreen(h, &origin);
    if (old) SetThreadDpiAwarenessContext(old);
    if (!ok) return false;
    frame->left = origin.x - wr.left;
    frame->top = origin.y - wr.top;
    frame->right = frame->left + client.right;
    frame->bottom = frame->top + client.bottom;
    return client.right >= 40 && client.bottom >= 40;
}

enum class RegionOwner { Missing, Lampwin, Other };

// SetWindowRgn transfers ownership. Compare copies instead of retaining or
// deleting a region that belongs to Windows. An app can replace it with a
// different shape even when the bounding rectangle stays exactly the same.
RegionOwner RegionOf(HWND h, const Cut& c) {
    RECT box;
    if (GetWindowRgnBox(h, &box) == ERROR) return RegionOwner::Missing;
    if (!c.region || !EqualRect(&box, &c.frame)) return RegionOwner::Other;
    static const auto read = (decltype(&GetWindowRgn))(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                                            "GetWindowRgn");
    static const auto equal = (decltype(&EqualRgn))(void*)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "EqualRgn");
    if (!read || !equal) return RegionOwner::Other;
    HRGN current = CreateRectRgn(0, 0, 0, 0);
    HRGN expected = mw::MakeCornerRegion(c.frame, c.radius, c.smoothing);
    const bool ours = current && expected && read(h, current) != ERROR && equal(current, expected);
    if (current) DeleteObject(current);
    if (expected) DeleteObject(expected);
    return ours ? RegionOwner::Lampwin : RegionOwner::Other;
}

// ---------------------------------------------------------------------------
// The shade: a layered, click-through, disabled popup OWNED by the cut window, so
// Windows keeps it right above that window in the z-order and hides it along with it
// when the window is minimized. It paints only outside the window's shape plus the
// shape's outermost pixels, so lying above the window it looks exactly like a shadow
// below it. Its window procedure is DefWindowProcW and its class belongs to the
// program, not to this DLL: a shade left behind after an unload holds no code of ours,
// and WM_CLOSE (posted from any thread) destroys it in its own thread.
// ---------------------------------------------------------------------------

const wchar_t kShadeClass[] = L"MacWinCornerShade";

// The macOS-like window shadow, edge and hairline (common/shadow_look.h), both
// anti-aliased. The genie draws the same shadow. Without `lines` (window borders turned
// off) only the shadow: no dark edge, no light hairline.
using ShadeLook = mw::ShadowLook;

ShadeLook Look(float scale, bool lines) {
    ShadeLook l = mw::WindowShadow(scale);
    if (!lines) l.edge = l.highlight = 0.0f;
    return l;
}

// The window borders setting, as the shade draws it.
bool ShadeLines() {
    const SharedSettings* s = Settings();
    return !s || !s->hideBorders;
}

float Clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// Signed distance (px, < 0 inside) to the window shape centred at 0 with half size
// (hw, hh): the superellipse corner of mw::CornerShape, to first order like GeniePS.
float ShapeDistance(float px, float py, float hw, float hh, float extent, float n, float& nx, float& ny) {
    nx = 1.0f;
    ny = 0.0f;
    float qx = fabsf(px) - hw, qy = fabsf(py) - hh;
    if (extent > 0.0f) {
        float kx = qx + extent, ky = qy + extent;
        if (kx > 0.0f && ky > 0.0f) {
            float ax = kx > 0.0f ? kx / extent : 0.0f, ay = ky > 0.0f ? ky / extent : 0.0f;
            float tx = powf(ax, n), ty = powf(ay, n);
            float m = powf(tx + ty, 1.0f / n);
            float mn = powf(m, n - 1.0f);
            float gx = ax > 0.0f ? tx / ax / fmaxf(mn, 1e-6f) : 0.0f;
            float gy = ay > 0.0f ? ty / ay / fmaxf(mn, 1e-6f) : 0.0f;
            const float length = fmaxf(sqrtf(gx * gx + gy * gy), 1e-3f);
            nx = gx / length;
            ny = gy / length;
            return (m - 1.0f) * extent / length;
        }
    }
    return fmaxf(qx, qy);
}

// Exact distance to a plain rounded rectangle: the shadow's shape (blurred, the
// squircle's difference does not show) - also correct far away from the window.
float RoundRectDistance(float px, float py, float hw, float hh, float r) {
    float qx = fabsf(px) - hw + r, qy = fabsf(py) - hh + r;
    float ox = fmaxf(qx, 0.0f), oy = fmaxf(qy, 0.0f);
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.0f) - r;
}

// The window shape a shade pixel belongs to: half sizes, corner (see mw::CornerShape).
struct ShadeShape {
    float hw, hh, extent, n, r;
};

ShadeShape MakeShadeShape(float hw, float hh, int radius, int smoothing) {
    ShadeShape sh;
    sh.hw = hw;
    sh.hh = hh;
    mw::CornerShape((float)radius, (float)smoothing / 100.0f, 2.0f * hw, 2.0f * hh, &sh.extent, &sh.n);
    sh.r = fminf((float)radius, fminf(hw, hh));
    return sh;
}

// One premultiplied BGRA shade pixel at (cx, cy) from the window's centre.
uint32_t ShadePixel(float cx, float cy, const ShadeShape& sh, const ShadeLook& l) {
    float nx, ny;
    const float d = ShapeDistance(cx, cy, sh.hw, sh.hh, sh.extent, sh.n, nx, ny);
    if (d <= -2.71f) return 0;
    const float cover = mw::EdgeCoverage(d, nx, ny);
    const float inner = mw::EdgeCoverage(d + 1, nx, ny);
    const float edge = (cover - inner) * l.edge;
    const float light = (inner - mw::EdgeCoverage(d + 2, nx, ny)) * l.highlight;
    const float k1 = 1.0f / (l.sigma1 * 1.41421356f), k2 = 1.0f / (l.sigma2 * 1.41421356f);
    const float s1 = l.op1 * 0.5f * erfcf(RoundRectDistance(cx, cy - l.dy1, sh.hw, sh.hh, sh.r) * k1);
    const float s2 = l.op2 * 0.5f * erfcf(RoundRectDistance(cx, cy - l.dy2, sh.hw, sh.hh, sh.r) * k2);
    const float shadow = (1.0f - (1.0f - s1) * (1.0f - s2)) * (1.0f - cover);
    // Black shadow and edge, the white hairline over them.
    const float a = light + (edge + shadow * (1.0f - edge)) * (1.0f - light);
    const uint32_t A = (uint32_t)(Clamp01(a) * 255.0f + 0.5f);
    const uint32_t C = (uint32_t)(light * 255.0f + 0.5f);
    return (A << 24) | (C << 16) | (C << 8) | C;
}

// The parts of a shade that do not depend on the window's size, made once for a window
// far larger than the shade's reach: the top-left and bottom-left corner blocks (the
// shadow sits a little low, so top and bottom differ; the right side is the left one
// mirrored) and the profiles across the top, bottom and left edges. A resize then only
// copies them into place instead of evaluating the shadow per pixel.
struct ShadeTiles {
    int radius = -1, smoothing = -1, lines = -1;
    UINT dpi = 0;
    int c = 0;                                     // corner block size (px)
    std::vector<uint32_t> topLeft, bottomLeft;     // c x c
    std::vector<uint32_t> top, bottom, left;       // c each
};

SRWLOCK g_tilesLock = SRWLOCK_INIT;
ShadeTiles g_tiles;   // the last look used (one radius and scale at a time, as a rule)

void MakeTiles(int radius, int smoothing, UINT dpi, bool lines) {
    ShadeTiles& t = g_tiles;
    if (t.radius == radius && t.smoothing == smoothing && t.dpi == dpi && t.lines == (int)lines) return;
    const ShadeLook l = Look((float)dpi / 96.0f, lines);
    const float big = 4096.0f;   // half size of the stand-in window
    const ShadeShape sh = MakeShadeShape(big, big, radius, smoothing);
    const int m = l.margin;
    // Wide enough that the corner's influence on the blurred shadow has died out.
    const int c = m + (int)ceilf(sh.extent + 3.0f * l.sigma1) + 3;
    t.c = c;
    t.topLeft.assign((size_t)c * c, 0);
    t.bottomLeft.assign((size_t)c * c, 0);
    t.top.assign(c, 0);
    t.bottom.assign(c, 0);
    t.left.assign(c, 0);
    for (int y = 0; y < c; ++y) {
        const float ty = (float)y + 0.5f - (float)m - big;        // shade rows from the top
        const float by = big + (float)m - (float)c + (float)y + 0.5f;   // the last c rows
        for (int x = 0; x < c; ++x) {
            const float lx = (float)x + 0.5f - (float)m - big;
            t.topLeft[(size_t)y * c + x] = ShadePixel(lx, ty, sh, l);
            t.bottomLeft[(size_t)y * c + x] = ShadePixel(lx, by, sh, l);
        }
        t.top[y] = ShadePixel(0.0f, ty, sh, l);
        t.bottom[y] = ShadePixel(0.0f, by, sh, l);
        t.left[y] = ShadePixel((float)y + 0.5f - (float)m - big, 0.0f, sh, l);
    }
    t.radius = radius;
    t.smoothing = smoothing;
    t.lines = lines;
    t.dpi = dpi;
}

// ---------------------------------------------------------------------------
// The shade on the GPU. The tiles above (two corner blocks and three 1 px edge profiles)
// go into DirectComposition surfaces once per radius, smoothing and scale; each shade is
// eight visuals showing them - the corners as they are (the right ones mirrored), the
// edges stretched along the window. A resize then only moves and stretches visuals: no
// pixel is computed or uploaded, DWM composes the shade with the window.
//
// The device is the GPU's (an integrated one too) or, without one, WARP - Windows'
// software rasterizer, which DWM itself uses on such machines. It is created on the first
// shade of a process; d3d11.dll and dcomp.dll are only loaded then, so a program that
// never has a cut window pays nothing. A lost device (driver update, GPU reset) is
// recreated and every shade rebuilt the next time it is placed. All of it is under
// g_gpuLock: windows of several threads share the device.
// ---------------------------------------------------------------------------

template <class T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

// The tile surfaces for one radius, smoothing and scale: top-left and bottom-left corner
// blocks (c x c), the top and bottom profiles (1 x c) and the left one (c x 1).
struct TileSet {
    int radius = -1, smoothing = -1, lines = -1;
    UINT dpi = 0;
    int c = 0;
    IDCompositionSurface* surface[5] = {};
    ULONGLONG used = 0;
};

struct Gpu {
    HMODULE d3d11 = nullptr, dcomp = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDCompositionDevice* comp = nullptr;
    uint32_t generation = 1;     // bumped whenever the device is replaced
    bool missing = false;        // no d3d11 / dcomp at all: no shade
    ULONGLONG retryAt = 0;       // after a failed device creation
    TileSet sets[4];             // a few scales at once (windows on monitors with other DPI)
};

SRWLOCK g_gpuLock = SRWLOCK_INIT;
Gpu g_gpu;

// A window's shade content: the visuals, and what they were laid out for.
struct ShadeVisuals {
    uint32_t generation = 0;     // Gpu::generation its objects belong to
    IDCompositionTarget* target = nullptr;
    IDCompositionVisual* root = nullptr;
    IDCompositionVisual* part[8] = {};   // corners TL TR BL BR, edges top bottom left right
    IDCompositionSurface* whole = nullptr;   // a window too small for the tiles: one piece
    int W = 0, H = 0, radius = -1, smoothing = -1, lines = -1;
    UINT dpi = 0;
};

void ReleaseTileSet(TileSet& t) {
    for (IDCompositionSurface*& surface : t.surface) SafeRelease(surface);
    t = TileSet();
}

void ReleaseGpu() {
    for (TileSet& t : g_gpu.sets) ReleaseTileSet(t);
    SafeRelease(g_gpu.comp);
    SafeRelease(g_gpu.ctx);
    SafeRelease(g_gpu.device);
    ++g_gpu.generation;
}

bool EnsureGpu() {
    if (g_gpu.device) {
        if (g_gpu.device->GetDeviceRemovedReason() == S_OK) return true;
        DbgLog(L"corners: GPU device lost, recreating");
        ReleaseGpu();
    }
    if (g_gpu.missing || GetTickCount64() < g_gpu.retryAt) return false;
    if (!g_gpu.d3d11) g_gpu.d3d11 = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!g_gpu.dcomp) g_gpu.dcomp = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef HRESULT(WINAPI * CreateComp_t)(IDXGIDevice*, REFIID, void**);
    auto createDevice =
        g_gpu.d3d11 ? (PFN_D3D11_CREATE_DEVICE)(void*)GetProcAddress(g_gpu.d3d11, "D3D11CreateDevice") : nullptr;
    auto createComp = g_gpu.dcomp ? (CreateComp_t)(void*)GetProcAddress(g_gpu.dcomp, "DCompositionCreateDevice") : nullptr;
    if (!createDevice || !createComp) {
        g_gpu.missing = true;
        DbgLog(L"corners: d3d11 / dcomp unavailable, no shade");
        return false;
    }
    // The GPU (integrated ones included), else WARP. Shaders are never used - the
    // surfaces are only written - so the oldest feature levels do.
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0,
                                        D3D_FEATURE_LEVEL_9_3,  D3D_FEATURE_LEVEL_9_2,  D3D_FEATURE_LEVEL_9_1};
    HRESULT hr = E_FAIL;
    const D3D_DRIVER_TYPE types[] = {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP};
    for (D3D_DRIVER_TYPE type : types) {
        hr = createDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, ARRAYSIZE(levels),
                          D3D11_SDK_VERSION, &g_gpu.device, nullptr, &g_gpu.ctx);
        if (SUCCEEDED(hr)) {
            DbgLog(L"corners: shade device %ls", type == D3D_DRIVER_TYPE_WARP ? L"WARP" : L"GPU");
            break;
        }
    }
    IDXGIDevice* dxgi = nullptr;
    if (SUCCEEDED(hr)) hr = g_gpu.device->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi);
    if (SUCCEEDED(hr)) hr = createComp(dxgi, __uuidof(IDCompositionDevice), (void**)&g_gpu.comp);
    SafeRelease(dxgi);
    if (FAILED(hr)) {
        DbgLog(L"corners: shade device failed: 0x%08lX", (unsigned long)hr);
        ReleaseGpu();
        g_gpu.retryAt = GetTickCount64() + 5000;
        return false;
    }
    ++g_gpu.generation;
    return true;
}

// A premultiplied BGRA w x h image as a new surface (DirectComposition atlases small
// surfaces itself; BeginDraw says where this one sits in its texture).
IDCompositionSurface* MakeSurface(const uint32_t* px, int w, int h) {
    IDCompositionSurface* surface = nullptr;
    if (FAILED(g_gpu.comp->CreateSurface((UINT)w, (UINT)h, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                         &surface))) {
        return nullptr;
    }
    RECT r = {0, 0, w, h};
    POINT at = {0, 0};
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(surface->BeginDraw(&r, __uuidof(ID3D11Texture2D), (void**)&tex, &at))) {
        SafeRelease(surface);
        return nullptr;
    }
    D3D11_BOX box = {(UINT)at.x, (UINT)at.y, 0, (UINT)(at.x + w), (UINT)(at.y + h), 1};
    g_gpu.ctx->UpdateSubresource(tex, 0, &box, px, (UINT)w * 4, 0);
    tex->Release();
    if (FAILED(surface->EndDraw())) SafeRelease(surface);
    return surface;
}

// The tile surfaces for a look, made (from the CPU tiles) when no set has it yet; the
// least recently used set makes room.
TileSet* Tiles(int radius, int smoothing, UINT dpi, bool lines) {
    TileSet* slot = &g_gpu.sets[0];
    for (TileSet& t : g_gpu.sets) {
        if (t.radius == radius && t.smoothing == smoothing && t.dpi == dpi && t.lines == (int)lines && t.surface[0]) {
            t.used = GetTickCount64();
            return &t;
        }
        if (t.used < slot->used) slot = &t;
    }
    ReleaseTileSet(*slot);
    AcquireSRWLockExclusive(&g_tilesLock);
    MakeTiles(radius, smoothing, dpi, lines);
    const ShadeTiles& cpu = g_tiles;
    const int c = cpu.c;
    slot->surface[0] = MakeSurface(cpu.topLeft.data(), c, c);
    slot->surface[1] = MakeSurface(cpu.bottomLeft.data(), c, c);
    slot->surface[2] = MakeSurface(cpu.top.data(), 1, c);
    slot->surface[3] = MakeSurface(cpu.bottom.data(), 1, c);
    slot->surface[4] = MakeSurface(cpu.left.data(), c, 1);
    ReleaseSRWLockExclusive(&g_tilesLock);
    for (IDCompositionSurface* surface : slot->surface) {
        if (!surface) {
            ReleaseTileSet(*slot);
            return nullptr;
        }
    }
    slot->radius = radius;
    slot->smoothing = smoothing;
    slot->lines = lines;
    slot->dpi = dpi;
    slot->c = c;
    slot->used = GetTickCount64();
    return slot;
}

void ReleaseVisuals(ShadeVisuals* v) {
    for (IDCompositionVisual*& part : v->part) SafeRelease(part);
    SafeRelease(v->whole);
    SafeRelease(v->root);
    SafeRelease(v->target);
    v->W = v->H = 0;
}

bool BuildVisuals(ShadeVisuals* v, HWND shade) {
    if (FAILED(g_gpu.comp->CreateTargetForHwnd(shade, TRUE, &v->target)) ||
        FAILED(g_gpu.comp->CreateVisual(&v->root)) || FAILED(v->target->SetRoot(v->root))) {
        return false;
    }
    for (IDCompositionVisual*& part : v->part) {
        if (FAILED(g_gpu.comp->CreateVisual(&part))) return false;
        // Edges are 1 px tiles stretched: exact copies, nothing blended in at their ends.
        part->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        part->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD);
        v->root->AddVisual(part, TRUE, nullptr);
    }
    v->generation = g_gpu.generation;
    return true;
}

// Scale (sx, sy) then offset (dx, dy).
D2D_MATRIX_3X2_F Matrix(float sx, float sy, float dx, float dy) {
    D2D_MATRIX_3X2_F m = {};
    m._11 = sx;
    m._22 = sy;
    m._31 = dx;
    m._32 = dy;
    return m;
}

// Lays the shade out for a W x H shade window (the window plus the margin on each side).
// g_gpuLock held. False when there is no device: the shade then stays hidden.
bool LayoutShade(ShadeVisuals* v, HWND shade, int W, int H, int radius, int smoothing, UINT dpi, bool lines,
                 const ShadeLook& l, bool force) {
    if (!EnsureGpu()) return false;
    if (v->generation != g_gpu.generation) {   // new shade, or the device was replaced
        ReleaseVisuals(v);
        if (!BuildVisuals(v, shade)) {
            ReleaseVisuals(v);
            return false;
        }
        force = true;
    }
    if (!force && v->W == W && v->H == H && v->radius == radius && v->smoothing == smoothing && v->dpi == dpi &&
        v->lines == (int)lines) {
        return true;
    }
    TileSet* t = Tiles(radius, smoothing, dpi, lines);
    if (!t) {
        ReleaseGpu();   // most likely a lost device: rebuilt next time
        return false;
    }
    const int c = t->c;
    if (W >= 2 * c && H >= 2 * c) {
        const float w = (float)W, h = (float)H, cf = (float)c;
        const D2D_MATRIX_3X2_F m[8] = {
            Matrix(1, 1, 0, 0),                     // top left
            Matrix(-1, 1, w, 0),                    // top right (mirrored)
            Matrix(1, 1, 0, h - cf),                // bottom left
            Matrix(-1, 1, w, h - cf),               // bottom right
            Matrix(w - 2 * cf, 1, cf, 0),           // top edge, stretched
            Matrix(w - 2 * cf, 1, cf, h - cf),      // bottom edge
            Matrix(1, h - 2 * cf, 0, cf),           // left edge
            Matrix(-1, h - 2 * cf, w, cf),          // right edge (mirrored)
        };
        IDCompositionSurface* const content[8] = {t->surface[0], t->surface[0], t->surface[1], t->surface[1],
                                                  t->surface[2], t->surface[3], t->surface[4], t->surface[4]};
        for (int i = 0; i < 8; ++i) {
            v->part[i]->SetContent(content[i]);
            v->part[i]->SetTransform(m[i]);
        }
        SafeRelease(v->whole);
    } else {
        // Corners meet: the whole (small) shade computed on the CPU, in one piece.
        std::vector<uint32_t> px((size_t)W * H);
        const ShadeShape sh = MakeShadeShape((W - 2 * l.margin) * 0.5f, (H - 2 * l.margin) * 0.5f, radius, smoothing);
        for (int y = 0; y < H; ++y) {
            const float cy = (float)y + 0.5f - (float)l.margin - sh.hh;
            for (int x = 0; x < W; ++x) {
                px[(size_t)y * W + x] = ShadePixel((float)x + 0.5f - (float)l.margin - sh.hw, cy, sh, l);
            }
        }
        SafeRelease(v->whole);
        v->whole = MakeSurface(px.data(), W, H);
        if (!v->whole) {
            ReleaseGpu();
            return false;
        }
        v->part[0]->SetContent(v->whole);
        v->part[0]->SetTransform(Matrix(1, 1, 0, 0));
        for (int i = 1; i < 8; ++i) v->part[i]->SetContent(nullptr);
    }
    if (FAILED(g_gpu.comp->Commit())) {
        ReleaseGpu();
        return false;
    }
    v->W = W;
    v->H = H;
    v->radius = radius;
    v->smoothing = smoothing;
    v->lines = lines;
    v->dpi = dpi;
    return true;
}

void CloakLike(HWND helper, HWND owner) {
    UINT cloaked = 0;
    BOOL cloak = SUCCEEDED(DwmGetWindowAttribute(owner, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
    DwmSetWindowAttribute(helper, DWMWA_CLOAK, &cloak, sizeof(cloak));
}

HWND CreateShade(HWND owner) {
    HINSTANCE exe = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = exe;
    wc.lpszClassName = kShadeClass;
    RegisterClassExW(&wc);   // fails harmlessly once it exists
    // Click-through (layered + transparent) and without a redirection bitmap: its pixels
    // come from DirectComposition, so its size costs no memory.
    HWND shade = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                     WS_EX_TOOLWINDOW,
                                 kShadeClass, L"", WS_POPUP | WS_DISABLED, 0, 0, 1, 1, owner, nullptr, exe, nullptr);
    if (!shade) return nullptr;
    SetLayeredWindowAttributes(shade, 0, 255, LWA_ALPHA);
    BOOL on = TRUE;
    DwmSetWindowAttribute(shade, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof(on));
    DwmSetWindowAttribute(shade, DWMWA_EXCLUDED_FROM_PEEK, &on, sizeof(on));
    CloakLike(shade, owner);   // hidden with its window while that one is cloaked
    return shade;
}

void DestroyShade(HWND shade) {
    if (!shade) return;
    if (GetWindowThreadProcessId(shade, nullptr) == GetCurrentThreadId()) {
        DestroyWindow(shade);
    } else {
        PostMessageW(shade, WM_CLOSE, 0, 0);   // DefWindowProc destroys it in its thread
    }
}

void FreeVisuals(ShadeVisuals* v) {
    if (!v) return;
    AcquireSRWLockExclusive(&g_gpuLock);
    ReleaseVisuals(v);
    ReleaseSRWLockExclusive(&g_gpuLock);
    delete v;
}

// ---------------------------------------------------------------------------
// The grip: the resize border the region took away (Windows' is outside the visible
// window, in the invisible frame). A practically invisible (alpha 1) popup owned by the
// window, shaped to a ring from the window's edge out to the border width, that tells
// Windows "left / right / corner ..." and hands a press on to the window as a resize.
// Unlike the shade it runs code of this DLL, so every grip is destroyed, in its own
// thread, before the DLL may go (CornersOnShutdown).
// ---------------------------------------------------------------------------

const wchar_t kGripClass[] = L"MacWinCornerGrip";
bool g_gripLeft = false;   // a grip could not be destroyed: the DLL must stay

LRESULT GripHitTest(HWND g, int sx, int sy) {
    RECT gr;
    if (!GetWindowRect(g, &gr)) return HTNOWHERE;
    const int x = sx - gr.left, y = sy - gr.top, W = gr.right - gr.left, H = gr.bottom - gr.top;
    const int band = (int)GetWindowLongPtrW(g, GWLP_USERDATA);
    const int corner = band * 3;   // how far along an edge a press still sizes diagonally
    const bool left = x < corner, right = x >= W - corner, top = y < corner, bottom = y >= H - corner;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (x < band) return HTLEFT;
    if (x >= W - band) return HTRIGHT;
    if (y < band) return HTTOP;
    if (y >= H - band) return HTBOTTOM;
    return HTNOWHERE;
}

LRESULT CALLBACK GripProc(HWND g, UINT msg, WPARAM wp, LPARAM lp) {
    HookScope scope;
    switch (msg) {
        case WM_NCHITTEST:
            return GripHitTest(g, (short)LOWORD(lp), (short)HIWORD(lp));
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (wp >= HTLEFT && wp <= HTBOTTOMRIGHT) {
                // The window's own sizing loop, as if its border had been pressed:
                // SC_SIZE + WMSZ_LEFT .. WMSZ_BOTTOMRIGHT (= HTLEFT .. HTBOTTOMRIGHT - 9).
                if (HWND owner = GetWindow(g, GW_OWNER)) {
                    SetForegroundWindow(owner);
                    SendMessageW(owner, WM_SYSCOMMAND, SC_SIZE | (WPARAM)(wp - HTLEFT + 1), lp);
                }
                return 0;
            }
            break;
    }
    return DefWindowProcW(g, msg, wp, lp);
}

HWND CreateGrip(HWND owner) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = GripProc;
    wc.hInstance = g_hModule;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = kGripClass;
    RegisterClassExW(&wc);   // unregistered again in CornersOnShutdown
    HWND grip = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kGripClass, L"", WS_POPUP, 0, 0,
                                1, 1, owner, nullptr, g_hModule, nullptr);
    if (!grip) return nullptr;
    if (!SetLayeredWindowAttributes(grip, 0, 1, LWA_ALPHA)) {
        DestroyWindow(grip);
        return nullptr;
    }
    BOOL on = TRUE;
    DwmSetWindowAttribute(grip, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof(on));
    DwmSetWindowAttribute(grip, DWMWA_EXCLUDED_FROM_PEEK, &on, sizeof(on));
    CloakLike(grip, owner);
    return grip;
}

void DestroyGrip(HWND grip) {
    if (!grip) return;
    if (GetWindowThreadProcessId(grip, nullptr) == GetCurrentThreadId()) {
        DestroyWindow(grip);
        return;
    }
    DWORD_PTR result = 0;
    SendMessageTimeoutW(grip, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 500, &result);
    if (IsWindow(grip)) g_gripLeft = true;
}

// The ring the grip covers: band px around the window, minus the window's shape (so the
// spots the rounded corners leave free size the window too).
bool ShapeGrip(HWND grip, int fw, int fh, int band, int radius, int smoothing) {
    if (band <= 0 || fw <= 0 || fh <= 0) return false;
    HRGN ring = CreateRectRgn(0, 0, fw + 2 * band, fh + 2 * band);
    if (!ring) return false;
    RECT inner = {band, band, band + fw, band + fh};
    HRGN hole = mw::MakeCornerRegion(inner, radius, smoothing);
    const bool valid = hole && CombineRgn(ring, ring, hole, RGN_DIFF) == COMPLEXREGION;
    if (hole) DeleteObject(hole);
    if (valid && SetWindowRgn(grip, ring, FALSE)) return true;
    DeleteObject(ring);
    return false;
}

void Uncut(HWND h);

// Puts the shade and the grip around the window and shows them. The shade is redrawn
// only for a new look (`render`: radius, scale) - a new size just re-lays its visuals.
// The windows move in one DeferWindowPos, so they travel together. Coordinates in the
// window's own DPI mode.
void PlaceShade(HWND h, bool render) {
    Cut c;
    if (!FindCut(h, &c) || !c.region) return;
    const UINT dpi = GetDpiForWindow(h);
    if (!dpi) return;
    if (dpi != c.dpi) {
        // A per-monitor-aware app can consume WM_DPICHANGED itself. Rebuild
        // the region as well as the shadow on its next move.
        if (!t_cutting) PostMessageW(h, g_cornersMsg, kRefresh, 0);
        return;
    }
    const bool resizable = (GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME) != 0;
    ShadeVisuals* newVis = nullptr;
    HWND newShade = nullptr, newGrip = nullptr;
    if (!c.vis) {
        c.vis = newVis = new (std::nothrow) ShadeVisuals();
        if (!c.vis) {   // out of memory: the window gets Windows' own frame back
            Uncut(h);
            return;
        }
    }
    if (!c.shade) c.shade = newShade = CreateShade(h);
    if (resizable && !c.grip) c.grip = newGrip = CreateGrip(h);
    if (!resizable && c.grip && IsWindowVisible(c.grip)) ShowWindow(c.grip, SW_HIDE);
    if (newVis || newShade || newGrip) {
        AcquireSRWLockExclusive(&g_lock);
        auto it = g_cuts.find(h);
        const bool stillCut = it != g_cuts.end();
        if (stillCut) {
            it->second.shade = c.shade;
            it->second.vis = c.vis;
            it->second.grip = c.grip;
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (!stillCut) {   // uncut meanwhile: what was made here would have no owner
            DestroyShade(newShade);
            FreeVisuals(newVis);
            DestroyGrip(newGrip);
            return;
        }
        render = true;
    }
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(h));
    RECT wr;
    if (GetWindowRect(h, &wr)) {
        const int fw = c.frame.right - c.frame.left, fh = c.frame.bottom - c.frame.top;
        const int left = wr.left + c.frame.left, top = wr.top + c.frame.top;
        const bool lines = ShadeLines();
        const ShadeLook l = Look((float)dpi / 96.0f, lines);
        const int W = fw + 2 * l.margin, H = fh + 2 * l.margin;
        bool drawn = false;
        if (c.shade) {
            AcquireSRWLockExclusive(&g_gpuLock);
            drawn = LayoutShade(c.vis, c.shade, W, H, c.radius, c.smoothing, dpi, lines, l, render);
            ReleaseSRWLockExclusive(&g_gpuLock);
        }
        const int band = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        const bool reshape = render || fw != c.gripW || fh != c.gripH || band != c.gripBand;
        const bool gripReady = !resizable || (c.grip &&
            (!reshape || ShapeGrip(c.grip, fw, fh, band, c.radius, c.smoothing)));
        if (!drawn || !gripReady) {
            if (c.grip) ShowWindow(c.grip, SW_HIDE);
            if (old) SetThreadDpiAwarenessContext(old);
            Uncut(h);
            return;
        }
        // DeferWindowPos discards the whole batch when either call fails.
        // Never leave an invisible grip at the old location.
        constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW;
        if (resizable) SetWindowLongPtrW(c.grip, GWLP_USERDATA, band);
        HDWP defer = BeginDeferWindowPos(resizable ? 2 : 1);
        if (defer) defer = DeferWindowPos(defer, c.shade, nullptr, left - l.margin, top - l.margin, W, H, flags);
        if (defer && resizable)
            defer = DeferWindowPos(defer, c.grip, nullptr, left - band, top - band, fw + 2 * band, fh + 2 * band, flags);
        if (!defer || !EndDeferWindowPos(defer)) {
            if (old) SetThreadDpiAwarenessContext(old);
            Uncut(h);
            return;
        }

        AcquireSRWLockExclusive(&g_lock);
        auto it = g_cuts.find(h);
        if (it != g_cuts.end()) {
            it->second.gripW = fw;
            it->second.gripH = fh;
            it->second.gripBand = resizable ? band : 0;
        }
        ReleaseSRWLockExclusive(&g_lock);
    }
    if (old) SetThreadDpiAwarenessContext(old);
}

void HideShade(HWND h) {
    Cut c;
    if (!FindCut(h, &c)) return;
    if (c.shade && IsWindowVisible(c.shade)) ShowWindow(c.shade, SW_HIDE);
    if (c.grip && IsWindowVisible(c.grip)) ShowWindow(c.grip, SW_HIDE);
}

void Uncut(HWND h) {
    Cut c;
    AcquireSRWLockExclusive(&g_lock);
    auto it = g_cuts.find(h);
    bool found = it != g_cuts.end();
    if (found) {
        c = it->second;
        g_cuts.erase(it);
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!found) return;
    ++t_cutting;
    DestroyShade(c.shade);
    FreeVisuals(c.vis);
    DestroyGrip(c.grip);
    RemovePropW(h, MACWIN_REGION_PROP);
    if (c.region && RegionOf(h, c) == RegionOwner::Lampwin) SetWindowRgn(h, nullptr, TRUE);
    SetDwmInt(h, DWMWA_WINDOW_CORNER_PREFERENCE, ProgramValue(g_programCorner, h, c.originalCorner));
    if (c.hideBorder) {
        SetDwmInt(h, DWMWA_BORDER_COLOR, ProgramValue(g_programBorder, h, (int)DWMWA_COLOR_DEFAULT));
    }
    --t_cutting;
}

// MacWin's own corner (a window region, with the shade and the grip): any radius and the
// squircle, for windows that draw their whole frame themselves; its edge is whole pixels.
void UpdateCut(HWND h) {
    LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    // Minimized: the cut stays for the restore (Windows hides the shade with the window).
    // Hidden: the cut stays too, the shade goes.
    if (style & WS_CHILD) {
        Uncut(h);
        return;
    }
    if (style & WS_MINIMIZE) return;
    if (!(style & WS_VISIBLE)) {
        HideShade(h);
        return;
    }
    Cut prev;
    bool had = FindCut(h, &prev);
    const auto owner = had ? RegionOf(h, prev) : RegionOwner::Missing;
    if (owner == RegionOwner::Other) {
        Uncut(h);
        return;
    }

    const SharedSettings* s = Settings();
    if (!s || !s->windowCorners || s->smoothCorners || (style & WS_MAXIMIZE) ||
        !EffectsActiveHere() || ExcludedHere(s) ||
        !Eligible(h, style, GetWindowLongPtrW(h, GWL_EXSTYLE), had && (!prev.region || owner == RegionOwner::Lampwin))) {
        if (had) Uncut(h);
        return;
    }
    RECT frame;
    bool fullScreen = false;
    if (!Measure(h, &frame, &fullScreen) || fullScreen) {
        if (had) Uncut(h);
        return;
    }

    Cut next;
    if (had) {
        next.shade = prev.shade;
        next.vis = prev.vis;
        next.grip = prev.grip;
        next.arranged = prev.arranged;
        next.arrangedSet = prev.arrangedSet;
    }
    next.frame = frame;
    next.dpi = GetDpiForWindow(h);
    if (!next.dpi) {
        if (had) Uncut(h);
        return;
    }
    next.radius = MulDiv(s->cornerRadius, (int)next.dpi, 96);
    next.smoothing = s->cornerSmoothing;
    next.region = next.radius > 0;
    next.hideBorder = next.region || s->hideBorders;
    if (had && prev.dpi == next.dpi && EqualRect(&prev.frame, &next.frame) && prev.radius == next.radius &&
        prev.smoothing == next.smoothing && prev.hideBorder == next.hideBorder &&
        (!next.region || owner == RegionOwner::Lampwin)) {   // Chromium may reset the region
        PlaceShade(h, false);
        return;
    }
    bool borderWasHidden;
    if (had) {
        next.originalCorner = prev.originalCorner;
        borderWasHidden = prev.hideBorder;
    } else {
        const LookState look = TakeLook(h);
        borderWasHidden = look.noBorder;
        if (look.corner == DWMWCP_DEFAULT) {
            DwmGetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &next.originalCorner, sizeof(next.originalCorner));
        }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_cuts[h] = next;
    ReleaseSRWLockExclusive(&g_lock);

    ++t_cutting;
    if (!had) SetDwmInt(h, DWMWA_WINDOW_CORNER_PREFERENCE, DWMWCP_DONOTROUND);
    if (next.hideBorder != borderWasHidden) {
        SetDwmInt(h, DWMWA_BORDER_COLOR, next.hideBorder ? (int)DWMWA_COLOR_NONE
                                                        : ProgramValue(g_programBorder, h, (int)DWMWA_COLOR_DEFAULT));
    }
    const bool newShape = !had || !prev.region || prev.radius != next.radius || prev.smoothing != next.smoothing;
    if (next.region) {
        // No forced repaint for a resize: the program repaints for its new size anyway,
        // and a second full repaint per step is what made resizing stutter.
        HRGN rgn = mw::MakeCornerRegion(frame, next.radius, next.smoothing);
        if (!rgn || !SetWindowRgn(h, rgn, newShape)) {
            if (rgn) DeleteObject(rgn);   // on success the system owns it
            if (had && owner == RegionOwner::Lampwin && RegionOf(h, prev) == RegionOwner::Lampwin)
                SetWindowRgn(h, nullptr, TRUE);
            --t_cutting;
            Uncut(h);
            return;
        }
        if (!SetPropW(h, MACWIN_REGION_PROP, (HANDLE)(uintptr_t)((next.radius << 8) | next.smoothing))) {
            --t_cutting;
            Uncut(h);
            return;
        }
    } else if (had && prev.region) {
        RemovePropW(h, MACWIN_REGION_PROP);
        if (RegionOf(h, prev) == RegionOwner::Lampwin) SetWindowRgn(h, nullptr, TRUE);
    }
    if (!next.region && had && prev.region) {   // square now: DWM's frame is back
        DestroyShade(next.shade);
        FreeVisuals(next.vis);
        DestroyGrip(next.grip);
        AcquireSRWLockExclusive(&g_lock);
        auto it = g_cuts.find(h);
        if (it != g_cuts.end()) {
            it->second.shade = nullptr;
            it->second.vis = nullptr;
            it->second.grip = nullptr;
        }
        ReleaseSRWLockExclusive(&g_lock);
    }
    --t_cutting;
    PlaceShade(h, newShape);
}

// Window classes MacWin never rounds: the shell's own windows, menus, tooltips, its shade
// and grip.
const wchar_t* const kNeverRound[] = {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                                      L"#32768", L"tooltips_class32", kShadeClass, kGripClass};

// A window Windows 11 may leave square that it rounds smoothly when asked (DWMWCP_ROUND):
// no frame styles, an empty non-client area, a custom shadow made of extra windows -
// Office-style frames, WPF / Qt / Java windows without a frame, launchers. Only main
// windows: top-level with a frame or a taskbar button (no menus, drop-downs or tooltips),
// not a tool window, not shaped by the program itself (per-pixel alpha or a region: DWM
// cannot round those), no corner the program asked for, not full screen (games, videos).
// `ours`: MacWin's DWMWCP_ROUND is on it already, so DWM would only report that back.
bool RoundCandidate(HWND h, LONG_PTR style, bool ours) {
    // Explorer's shell surfaces (taskbar flyouts, Alt+Tab, ...) look the way Windows draws
    // them, and File Explorer's own windows are rounded by Windows already.
    if (InExplorer() || (style & WS_MAXIMIZE) || GetAncestor(h, GA_ROOT) != h) return false;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    if (ex & WS_EX_LAYERED) {
        // A uniform alpha is different from per-pixel alpha. Leave the latter
        // and color-key shapes entirely to their owner.
        static const auto read = (decltype(&GetLayeredWindowAttributes))(void*)GetProcAddress(
            GetModuleHandleW(L"user32.dll"), "GetLayeredWindowAttributes");
        DWORD flags = 0;
        BYTE alpha = 0;
        if (!read || !read(h, nullptr, &alpha, &flags) || flags != LWA_ALPHA) return false;
    }
    const bool framed = (style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME);
    const bool onTaskbar = (ex & WS_EX_APPWINDOW) || !GetWindow(h, GW_OWNER);
    if (!framed && !onTaskbar) return false;
    RECT box;
    if (GetWindowRgnBox(h, &box) != ERROR) return false;
    wchar_t cls[64];
    if (GetClassNameW(h, cls, ARRAYSIZE(cls))) {
        for (const wchar_t* name : kNeverRound) {
            if (wcscmp(cls, name) == 0) return false;
        }
    }
    int pref = DWMWCP_DEFAULT;
    if (!ours && FAILED(DwmGetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref)))) {
        pref = DWMWCP_DEFAULT;
    }
    if (ProgramValue(g_programCorner, h, pref) != DWMWCP_DEFAULT) return false;

    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    RECT r;
    MONITORINFO mi = {sizeof(mi)};
    bool ok = GetWindowRect(h, &r) && GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    if (old) SetThreadDpiAwarenessContext(old);
    const UINT dpi = GetDpiForWindow(h);
    if (!ok || r.right - r.left < MulDiv(120, (int)dpi, 96) || r.bottom - r.top < MulDiv(80, (int)dpi, 96)) {
        return false;
    }
    const bool fullScreen = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
                            r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
    return !fullScreen;
}

// Windows' own look on a window MacWin does not cut: its smooth rounding (DWM, 8 px) on
// windows it would leave square, and no border when borders are off. Both are given back
// exactly - the program's own values - when the setting or the window changes.
void UpdateLook(HWND h) {
    const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    // Minimized or hidden: it keeps its look for when it comes back.
    if (!(style & WS_CHILD) && ((style & WS_MINIMIZE) || !(style & WS_VISIBLE))) return;
    if (FindCut(h, nullptr)) return;   // UpdateCut handles both attributes
    LookState prev;
    AcquireSRWLockShared(&g_lock);
    auto it = g_looks.find(h);
    if (it != g_looks.end()) prev = it->second;
    ReleaseSRWLockShared(&g_lock);

    const SharedSettings* s = Settings();
    const bool on = s && !(style & WS_CHILD) && EffectsActiveHere() && !ExcludedHere(s);
    LookState next;
    if (on && s->windowCorners && RoundCandidate(h, style, prev.corner != DWMWCP_DEFAULT))
        next.corner = mw::NativeCorner(s->cornerRadius);
    next.noBorder = on && s->hideBorders && GetAncestor(h, GA_ROOT) == h;
    if (next.corner == prev.corner && next.noBorder == prev.noBorder) return;

    ++t_cutting;   // our own attribute changes never re-enter Update
    if (next.corner != prev.corner) {
        SetDwmInt(h, DWMWA_WINDOW_CORNER_PREFERENCE,
                  next.corner != DWMWCP_DEFAULT ? next.corner : ProgramValue(g_programCorner, h, DWMWCP_DEFAULT));
    }
    if (next.noBorder != prev.noBorder) {
        SetDwmInt(h, DWMWA_BORDER_COLOR,
                  next.noBorder ? (int)DWMWA_COLOR_NONE : ProgramValue(g_programBorder, h, (int)DWMWA_COLOR_DEFAULT));
    }
    --t_cutting;
    AcquireSRWLockExclusive(&g_lock);
    if (next.corner != DWMWCP_DEFAULT || next.noBorder) {
        g_looks[h] = next;
    } else {
        g_looks.erase(h);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// Gives every window the look its program gave it (MacWin shutting down).
void GiveBackLooks() {
    std::unordered_map<HWND, LookState> looks;
    AcquireSRWLockExclusive(&g_lock);
    looks.swap(g_looks);
    ReleaseSRWLockExclusive(&g_lock);
    for (const auto& kv : looks) {
        if (!IsWindow(kv.first)) continue;
        if (kv.second.corner != DWMWCP_DEFAULT) {
            SetDwmInt(kv.first, DWMWA_WINDOW_CORNER_PREFERENCE,
                      ProgramValue(g_programCorner, kv.first, DWMWCP_DEFAULT));
        }
        if (kv.second.noBorder) {
            SetDwmInt(kv.first, DWMWA_BORDER_COLOR, ProgramValue(g_programBorder, kv.first, (int)DWMWA_COLOR_DEFAULT));
        }
    }
}

void Update(HWND h) {
    if (t_cutting) return;
    UpdateCut(h);
    UpdateLook(h);
}

// Snap (snap layouts, Win + arrows, dragging to an edge) puts a window so that its
// visible frame - DWM's extended frame bounds - fills the zone. A cut window has no
// such bounds any more (they collapse to the window rect), so the invisible resize
// border would end up in the zone and leave a gap at screen edges and between windows.
// A window Windows reports as arranged gets that border back outside the zone: its
// visible part then fills the zone exactly, as an uncut window's does.
thread_local int t_fitting = 0;

void FitArranged(HWND h) {
    typedef BOOL(WINAPI * IsWindowArranged_t)(HWND);
    static const auto isArranged =
        (IsWindowArranged_t)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged");
    if (!isArranged || t_cutting || t_fitting) return;
    Cut c;
    if (!FindCut(h, &c) || !c.region) return;
    const bool arranged = isArranged(h) != FALSE;
    if (!arranged) {
        if (c.arrangedSet) {
            AcquireSRWLockExclusive(&g_lock);
            auto it = g_cuts.find(h);
            if (it != g_cuts.end()) it->second.arrangedSet = false;
            ReleaseSRWLockExclusive(&g_lock);
        }
        return;
    }
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(h));
    RECT wr;
    if (GetWindowRect(h, &wr) && !(c.arrangedSet && EqualRect(&wr, &c.arranged))) {
        // The border: where the client area (the visible window) sits in the window rect.
        const int l = c.frame.left, t = c.frame.top;
        const int r = (wr.right - wr.left) - c.frame.right, b = (wr.bottom - wr.top) - c.frame.bottom;
        if (l > 0 || t > 0 || r > 0 || b > 0) {
            RECT want = {wr.left - l, wr.top - t, wr.right + r, wr.bottom + b};
            AcquireSRWLockExclusive(&g_lock);
            auto it = g_cuts.find(h);
            if (it != g_cuts.end()) {
                it->second.arranged = want;
                it->second.arrangedSet = true;
            }
            ReleaseSRWLockExclusive(&g_lock);
            ++t_fitting;
            SetWindowPos(h, nullptr, want.left, want.top, want.right - want.left, want.bottom - want.top,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            --t_fitting;
        }
    }
    if (old) SetThreadDpiAwarenessContext(old);
}

BOOL CALLBACK PostRefresh(HWND h, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h)) PostMessageW(h, g_cornersMsg, kRefresh, 0);
    return TRUE;
}

}  // namespace

LRESULT CornersDefWindowProc(DefWindowProcFn original, HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    HookScope scope;
    if (msg == WM_NCDESTROY) {
        ShadeVisuals* vis = nullptr;
        RemovePropW(h, MACWIN_REGION_PROP);
        AcquireSRWLockExclusive(&g_lock);
        auto it = g_cuts.find(h);
        if (it != g_cuts.end()) {
            vis = it->second.vis;
            g_cuts.erase(it);
        }
        g_programBorder.erase(h);
        g_programCorner.erase(h);
        g_looks.erase(h);
        ReleaseSRWLockExclusive(&g_lock);
        FreeVisuals(vis);   // the shade window itself goes with its owner
        return original(h, msg, wp, lp);
    }
    if (msg == WM_EXITSIZEMOVE || msg == WM_DPICHANGED || msg == WM_DWMCOMPOSITIONCHANGED ||
        msg == WM_THEMECHANGED || msg == WM_STYLECHANGED) {
        // Re-evaluate the whole frame after Windows has applied the change.
        // A DPI transition need not resize a window, and a style change can
        // replace a top-level window with a child or a layered surface.
        bool childChanged = false;
        if (msg == WM_STYLECHANGED && lp) {
            const auto* change = (const STYLESTRUCT*)lp;
            const DWORD flags = change->styleOld ^ change->styleNew;
            const bool standard = (int)wp == GWL_STYLE;
            const DWORD mask = standard ? WS_CHILD | WS_CAPTION | WS_THICKFRAME | WS_POPUP
                                        : WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
                                          WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW;
            if (!(flags & mask)) return original(h, msg, wp, lp);
            childChanged = standard && (flags & WS_CHILD);
        }
        LRESULT r = original(h, msg, wp, lp);
        if (!t_cutting && !t_fitting && g_cornersMsg != 0xFFFFFFFFu && IsWindow(h) &&
            (childChanged || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_CHILD)))
            PostMessageW(h, g_cornersMsg, kRefresh, 0);
        return r;
    }
    if (msg == g_cornersMsg) {
        if (wp == kRemove) {
            Uncut(h);
        } else if (wp == kFit) {
            FitArranged(h);
        } else {
            Update(h);
        }
        return 0;
    }
    // WM_WINDOWPOSCHANGED: only a new size (or a window being shown, hidden or restyled)
    // can change the cut; a plain move only takes the shade along.
    LRESULT r = original(h, msg, wp, lp);
    const WINDOWPOS* pos = (const WINDOWPOS*)lp;
    if (pos && !(GetWindowLongPtrW(h, GWL_STYLE) & WS_CHILD)) {
        if (!(pos->flags & SWP_NOSIZE) || (pos->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED))) {
            Update(h);
        } else if (!(pos->flags & SWP_NOMOVE) && !t_cutting) {
            PlaceShade(h, false);
        }
        // Snapped? Asked once the move is through (Windows may mark the window arranged
        // only after placing it).
        Cut c;
        if ((!(pos->flags & SWP_NOSIZE) || !(pos->flags & SWP_NOMOVE)) && !t_fitting && FindCut(h, &c) && c.region) {
            PostMessageW(h, g_cornersMsg, kFit, 0);
        }
    }
    return r;
}

void CornersOnActivate() {
    UINT msg = RegisterWindowMessageW(MACWIN_CORNERS_MESSAGE);
    if (!msg) return;
    g_cornersMsg = msg;
    // Windows that are already open get their corners right away.
    EnumWindows(PostRefresh, 0);
}

// Before the hooks go: every window gets its own shape back. The window's thread does
// it (in DefWindowProc); if the program never passes the message on, it is done from
// here - only for a thread that answered, never blocking on a hung one.
bool CornersOnShutdown() {
    // DWM attributes can be set from any thread of the window's process.
    GiveBackLooks();
    std::vector<HWND> windows;
    AcquireSRWLockShared(&g_lock);
    for (const auto& kv : g_cuts) windows.push_back(kv.first);
    ReleaseSRWLockShared(&g_lock);
    bool hung = false;
    for (HWND h : windows) {
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(h, g_cornersMsg, kRemove, 0, SMTO_ABORTIFHUNG, 500, &result)) {
            Uncut(h);
        } else {
            // A hung window keeps its region, but its shade goes once the thread wakes up.
            hung = true;
            Cut c;
            if (FindCut(h, &c)) {
                DestroyShade(c.shade);
                DestroyGrip(c.grip);
            }
        }
    }
    if (hung) {
        // That window's thread may be inside PlaceShade right now, using its visuals and
        // the GPU objects: free nothing, and the DLL stays loaded (hooks off) for good.
        DbgLog(L"a cut window is hung; keeping the corner resources");
        return false;
    }
    std::vector<ShadeVisuals*> left;
    AcquireSRWLockExclusive(&g_lock);
    for (const auto& kv : g_cuts) left.push_back(kv.second.vis);
    // Swapped out, not cleared: the memory goes too (a shut-down DLL may stay mapped).
    std::unordered_map<HWND, Cut>().swap(g_cuts);
    std::unordered_map<HWND, int>().swap(g_programBorder);
    std::unordered_map<HWND, int>().swap(g_programCorner);
    std::unordered_map<HWND, LookState>().swap(g_looks);
    ReleaseSRWLockExclusive(&g_lock);
    for (ShadeVisuals* v : left) FreeVisuals(v);
    AcquireSRWLockExclusive(&g_gpuLock);
    ReleaseGpu();   // d3d11 / dcomp stay loaded: the program may use them itself
    ReleaseSRWLockExclusive(&g_gpuLock);
    AcquireSRWLockExclusive(&g_tilesLock);
    g_tiles = ShadeTiles();   // the CPU shade tiles (up to a few hundred KB)
    ReleaseSRWLockExclusive(&g_tilesLock);
    // The grip class points at this DLL's code: it must go (and can only go once no grip
    // is left), or a later load at another address would reuse a stale window procedure.
    if (!UnregisterClassW(kGripClass, g_hModule) && GetLastError() != ERROR_CLASS_DOES_NOT_EXIST) g_gripLeft = true;
    return !g_gripLeft;
}

namespace {

// A theme change can add or remove a backdrop. Let DWM apply the request as-is,
// then recheck the region on the owning thread, outside the app's DWM call.
__attribute__((noinline)) HRESULT WINAPI BackdropSlow(HWND h, DWORD attr, LPCVOID data, DWORD size) {
    HookScope scope;
    HRESULT hr = DwmSetWindowAttribute_Original(h, attr, data, size);
    if (FAILED(hr) || !data || size != sizeof(int) || g_cornersMsg == 0xFFFFFFFFu ||
        g_unloading.load(std::memory_order_relaxed) || !IsWindowVisible(h)) return hr;
    if (!HasSystemBackdrop(*(const int*)data) || FindCut(h, nullptr))
        PostMessageW(h, g_cornersMsg, kRefresh, 0);
    return hr;
}

// Remember the program's preference so it survives a change of shape or a shutdown.
__attribute__((noinline)) HRESULT WINAPI OverrideSlow(HWND h, DWORD attr, LPCVOID data, DWORD size) {
    HookScope scope;
    if (data && size == sizeof(int)) {
        const int value = *(const int*)data;
        const bool border = attr == DWMWA_BORDER_COLOR;
        AcquireSRWLockExclusive(&g_lock);
        const auto previous = g_programCorner.find(h);
        const bool optedIn = !border && value != DWMWCP_DONOTROUND && previous != g_programCorner.end() &&
                             previous->second == DWMWCP_DONOTROUND;
        (border ? g_programBorder : g_programCorner)[h] = value;
        auto cut = g_cuts.find(h);
        bool overrideValue = cut != g_cuts.end() && (!border || cut->second.hideBorder);
        auto look = g_looks.find(h);
        if (look != g_looks.end()) {
            if (border) overrideValue = look->second.noBorder;
            else look->second.corner = DWMWCP_DEFAULT;
            if (look->second.corner == DWMWCP_DEFAULT && !look->second.noBorder) g_looks.erase(look);
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (overrideValue) {
            int ours = border ? (int)DWMWA_COLOR_NONE : DWMWCP_DONOTROUND;
            const HRESULT result = DwmSetWindowAttribute_Original(h, attr, &ours, sizeof(ours));
            if (!border && value == DWMWCP_DONOTROUND && SUCCEEDED(result))
                PostMessageW(h, g_cornersMsg, kRefresh, 0);
            return result;
        }
        if (optedIn) {
            const HRESULT result = DwmSetWindowAttribute_Original(h, attr, data, size);
            if (SUCCEEDED(result) && IsWindowVisible(h)) PostMessageW(h, g_cornersMsg, kRefresh, 0);
            return result;
        }
    }
    return DwmSetWindowAttribute_Original(h, attr, data, size);
}

// The program cloaking its own window (Chromium does, e.g. while it is hidden or being
// set up): the shade and grip go with it.
__attribute__((noinline)) HRESULT WINAPI CloakSlow(HWND h, DWORD attr, LPCVOID data, DWORD size) {
    HookScope scope;
    HRESULT hr = DwmSetWindowAttribute_Original(h, attr, data, size);
    if (SUCCEEDED(hr) && data && size == sizeof(BOOL)) CornersOnCloak(h, *(const BOOL*)data != FALSE);
    return hr;
}

HRESULT WINAPI DwmSetWindowAttribute_Hook(HWND h, DWORD attr, LPCVOID data, DWORD size) {
    if (attr == DWMWA_SYSTEMBACKDROP_TYPE) MW_MUSTTAIL return BackdropSlow(h, attr, data, size);
    if (attr == DWMWA_BORDER_COLOR || attr == DWMWA_WINDOW_CORNER_PREFERENCE) {
        MW_MUSTTAIL return OverrideSlow(h, attr, data, size);
    }
    if (attr == DWMWA_CLOAK) MW_MUSTTAIL return CloakSlow(h, attr, data, size);
    MW_MUSTTAIL return DwmSetWindowAttribute_Original(h, attr, data, size);
}

}  // namespace

// Optional: without it a program that sets one of the overridden attributes again just
// gets it back until the next cut, so a failure never costs the genie.
bool CornersInstallHooks() {
    HMODULE dwm = GetModuleHandleW(L"dwmapi.dll");
    void* target = dwm ? (void*)GetProcAddress(dwm, "DwmSetWindowAttribute") : nullptr;
    MH_STATUS st = target ? MH_CreateHook(target, (void*)DwmSetWindowAttribute_Hook,
                                          (void**)&DwmSetWindowAttribute_Original)
                          : MH_ERROR_FUNCTION_NOT_FOUND;
    if (st != MH_OK) {
        DwmSetWindowAttribute_Original = nullptr;
        DbgLog(L"MH_CreateHook(DwmSetWindowAttribute) failed: %d", (int)st);
    }
    return true;
}

void CornersOnCloak(HWND h, bool cloaked) {
    Cut c;
    if (!FindCut(h, &c)) return;
    BOOL cloak = cloaked;
    auto set = DwmSetWindowAttribute_Original ? DwmSetWindowAttribute_Original : DwmSetWindowAttribute;
    if (c.shade) set(c.shade, DWMWA_CLOAK, &cloak, sizeof(cloak));
    if (c.grip) set(c.grip, DWMWA_CLOAK, &cloak, sizeof(cloak));
}
