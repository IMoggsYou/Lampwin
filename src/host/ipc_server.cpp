// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include "host/ipc_server.h"
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <math.h>
#include <new>
#include "host/log.h"
#include "host/render/device.h"
#include "host/render/capture_alpha.h"
#include "host/settings_store.h"
#include "host/taskbar_locator.h"
#include "host/window_frame.h"

namespace {

HANDLE DupFrom(HANDLE hProc, uint64_t value) {
    if (!value) return nullptr;
    HANDLE out = nullptr;
    if (!DuplicateHandle(hProc, (HANDLE)(uintptr_t)value, GetCurrentProcess(), &out, 0, FALSE,
                         DUPLICATE_SAME_ACCESS)) {
        return nullptr;
    }
    return out;
}

void CloseJobHandles(GenieJob* job) {
    if (job->hFirst) CloseHandle(job->hFirst);
    if (job->hDone) CloseHandle(job->hDone);
    if (job->hRevealed) CloseHandle(job->hRevealed);
    job->hFirst = job->hDone = job->hRevealed = nullptr;
}


// Where the window is on screen (its region's box, else DWM's extended frame). A window
// already minimized when its request is read sits at Windows' parking spot (-32000,
// -32000), and that rect would stretch the genie's canvas over 30000 px: its normal - or
// maximized - place is used then.
bool WindowScreenRect(HWND hwnd, RECT* out) {
    if (!RegionScreenRect(hwnd, out) &&
        FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out, sizeof(*out))) &&
        !GetWindowRect(hwnd, out)) {
        return false;
    }
    if (MonitorFromRect(out, MONITOR_DEFAULTTONULL)) return true;
    WINDOWPLACEMENT wp = {sizeof(wp)};
    MONITORINFO mi = {sizeof(mi)};
    if (!GetWindowPlacement(hwnd, &wp) ||
        !GetMonitorInfoW(MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONEAREST), &mi)) {
        return false;
    }
    if (wp.flags & WPF_RESTORETOMAXIMIZED) {
        *out = mi.rcWork;
        return true;
    }
    // The normal place is in work-area coordinates (screen ones for tool windows).
    *out = wp.rcNormalPosition;
    if (!(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
        OffsetRect(out, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
    }
    return MonitorFromRect(out, MONITOR_DEFAULTTONULL) != nullptr;
}

}  // namespace

LRESULT IpcServer::Handle(const COPYDATASTRUCT* cds) {
    if (!cds || cds->dwData != MW_IPC_ANIM || cds->cbData != sizeof(AnimRequest) || !cds->lpData) {
        return MW_REPLY_FAIL;
    }
    AnimRequest req;
    memcpy(&req, cds->lpData, sizeof(req));
    return HandleAnim(req);
}

uint32_t IpcServer::HandleAnim(const AnimRequest& r) {
    LARGE_INTEGER requestedAt;
    QueryPerformanceCounter(&requestedAt);
    const HostSettings& s = settings_.Get();
    HWND hwnd = (HWND)(uintptr_t)r.hwnd;
    static const wchar_t* const kSources[] = {L"?", L"ShowWindow", L"DefWindowProc", L"SetWindowPlacement",
                                              L"CloseWindow", L"HCBT_MINMAX", L"launch", L"close"};
    static const wchar_t* const kKinds[] = {L"minimize", L"restore", L"open", L"close"};
    uint32_t source = (r.flags & MW_REQ_SOURCE_MASK) >> MW_REQ_SOURCE_SHIFT;
    wchar_t snap[40] = L"";
    if (r.flags & MW_REQ_HAS_SNAPSHOT) swprintf(snap, 40, L", snapshot in %u ms", r.flags >> MW_REQ_CAPTURE_MS_SHIFT);
    Log(L"ipc: %ls request for %p (pid %u, %d x %d%ls, via %ls%ls)", r.kind < 4 ? kKinds[r.kind] : L"?",
        (void*)hwnd, r.pid, r.rawW, r.rawH, snap, source < 8 ? kSources[source] : L"?",
        (r.flags & MW_REQ_SENT) ? L", sent by another thread" : L"");
    if (r.version != MW_IPC_VERSION || !s.enabled || !IsWindow(hwnd) || r.kind > MW_ANIM_CLOSE) {
        Log(L"ipc: rejected (version %u, enabled %d, window %d)", r.version, (int)s.enabled, (int)IsWindow(hwnd));
        return MW_REPLY_FAIL;
    }
    // Windows' animation effects off: an older DLL (which doesn't read reduceMotion) still asks.
    if (settings_.ReduceMotion()) return MW_REPLY_FAIL;
    // Opening / closing: only with an effect of MacWin chosen for it (the DLL only asks then).
    const bool opening = r.kind == MW_ANIM_LAUNCH, closing = r.kind == MW_ANIM_CLOSE;
    if ((opening && s.genie.openEffect == MW_EFFECT_SYSTEM) || (closing && s.genie.closeEffect == MW_EFFECT_SYSTEM)) {
        return MW_REPLY_FAIL;
    }
    // Shatter and fragments: the window breaks apart (closing) or its pieces fly together
    // (opening); zoom: it grows out of the click or shrinks into the pointer - wherever its
    // taskbar button is.
    const int effect = opening ? s.genie.openEffect : closing ? s.genie.closeEffect : MW_EFFECT_GENIE;
    const bool shatter = effect == MW_EFFECT_SHATTER || effect == MW_EFFECT_FRAGMENTS;
    const bool zoom = effect == MW_EFFECT_ZOOM;
    if (r.rawW <= 0 || r.rawH <= 0 || r.rawW > 16384 || r.rawH > 16384 ||
        !(r.cropU0 >= 0 && r.cropV0 >= 0 && r.cropU1 <= 1.0f && r.cropV1 <= 1.0f && r.cropU1 > r.cropU0 &&
          r.cropV1 > r.cropV0)) {
        Log(L"ipc: rejected (bad size / crop %.3f %.3f %.3f %.3f)", r.cropU0, r.cropV0, r.cropU1, r.cropV1);
        return MW_REPLY_FAIL;
    }

    const bool rising = r.kind == MW_ANIM_RESTORE || r.kind == MW_ANIM_LAUNCH;
    const bool hasSnapshot = (r.flags & MW_REQ_HAS_SNAPSHOT) && r.hSection;
    // Crop of the extended frame in snapshot pixels.
    int cropX = (int)lroundf(r.cropU0 * r.rawW);
    int cropY = (int)lroundf(r.cropV0 * r.rawH);
    int cropW = (int)lroundf(r.cropU1 * r.rawW) - cropX;
    int cropH = (int)lroundf(r.cropV1 * r.rawH) - cropY;
    if (cropW < 1 || cropH < 1) return MW_REPLY_FAIL;

    // A window whose genie is still in flight needs no snapshot: the running genie keeps
    // its own and simply turns around (see Renderer::Retarget).
    // An opening window is always captured fresh: a cached minimize snapshot of the same
    // handle would be an old picture.
    const bool active = renderer_.IsActive(hwnd);
    if (rising && !hasSnapshot && !active && (opening || !renderer_.HasSnapshot(hwnd, cropW, cropH))) {
        return MW_REPLY_NEED_SNAPSHOT;
    }

    GenieJob* job = new GenieJob();
    job->hwnd = hwnd;
    job->rising = rising;
    job->cropX = cropX;
    job->cropY = cropY;
    job->cropW = cropW;
    job->cropH = cropH;
    job->requestedAt = requestedAt;
    if (TraceAnimations()) {
        job->trace.pid = r.pid;
        job->trace.kind = r.kind;
        if (hasSnapshot) job->trace.captureMs = (int)(r.flags >> MW_REQ_CAPTURE_MS_SHIFT);
    }
    job->durationMs = opening ? s.genie.openDurationMs : (closing ? s.genie.closeDurationMs : s.genie.durationMs);
    job->tiles = s.genie.meshQuality;
    job->style = effect == MW_EFFECT_SHATTER     ? kGenieShatter
                 : effect == MW_EFFECT_FRAGMENTS ? kGenieFragments
                 : effect == MW_EFFECT_ZOOM      ? kGenieZoom
                                                 : s.genie.style;
    if (shatter) job->durationMs = (int)lroundf(job->durationMs * kPiecesPace);
    job->params.closing = closing;
    renderer_.Retain(hwnd);   // from here on every exit goes through FailJob / the renderer

    HANDLE hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, r.pid);
    HANDLE hSection = nullptr;
    if (hProc) {
        job->hDone = DupFrom(hProc, r.hDone);
        job->hFirst = DupFrom(hProc, r.hFirstFrame);
        job->hRevealed = DupFrom(hProc, r.hRevealed);
        if (hasSnapshot) hSection = DupFrom(hProc, r.hSection);
        CloseHandle(hProc);
    }
    bool ok = job->hDone && (!rising || job->hRevealed) && (rising || job->hFirst);
    // Uploaded even for an active window: its genie may end before this job is picked up.
    if (ok && hasSnapshot) ok = hSection && UploadSnapshot(hSection, job, r.rawW, r.rawH);
    if (hSection) CloseHandle(hSection);
    if (!ok) {
        Log(L"ipc: request for %p (pid %u) rejected: handles/snapshot unavailable", (void*)hwnd, r.pid);
        CloseJobHandles(job);
        renderer_.FailJob(job);   // nothing left to signal; just releases the window
        return MW_REPLY_FAIL;
    }

    // Geometry in physical pixels (this process is per-monitor DPI aware).
    RECT rect;
    if (!WindowScreenRect(hwnd, &rect)) {
        Log(L"ipc: %p has no place on any monitor, left to Windows", (void*)hwnd);
        renderer_.FailJob(job);
        return MW_REPLY_FAIL;
    }
    job->winRect = rect;
    // Multi-monitor support targets the window's monitor; otherwise the primary. Pieces and
    // zoom stay on the window's own monitor.
    job->hMon = s.genie.multiMonitor || shatter || zoom ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)
                                                        : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (!IsZoomed(hwnd))
        job->params.shadowScale = WindowCorners(hwnd, job->cornerRadiusPx, job->cornerSmoothing);

    // A previous lookup must never overtake a new request that hits the cache.
    pending_.Take(hwnd, 0, [this](GenieJob* prior, DockTarget fallback) { Dispatch(prior, fallback); });

    // Pieces and zoom go nowhere in particular: no taskbar button to look for (no UIA scan
    // delay). A window closed with the pointer on it (its close button, mostly) breaks from
    // there or shrinks into it; a zooming window opens out of the click that launched it
    // (the pointer, when it is on the window's monitor).
    if (shatter || zoom) {
        POINT cursor;
        const bool onWindow = closing && GetCursorPos(&cursor) && PtInRect(&rect, cursor);
        const bool onMonitor = zoom && opening && GetCursorPos(&cursor) &&
                               MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL) == job->hMon;
        if (onWindow || onMonitor) {
            job->params.impactU = (float)(cursor.x - rect.left) / (float)(rect.right - rect.left);
            job->params.impactV = (float)(cursor.y - rect.top) / (float)(rect.bottom - rect.top);
        }
        Dispatch(job, DockTarget{});
        return MW_REPLY_OK;
    }

    // Dock target. Cursor over the taskbar = the user clicked THIS window's button, the
    // only fully reliable per-window signal when windows share a process (the mod's
    // rule). Otherwise the cached taskbar-button match, or a background UIA scan.
    POINT pt;
    GetCursorPos(&pt);
    MONITORINFO cmi = {sizeof(cmi)};
    RECT work;
    if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &cmi)) {
        work = cmi.rcWork;
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    // Pointer outside the work area = on the taskbar: most likely a press on this
    // window's own button.
    const bool onTaskbar = !PtInRect(&work, pt);
    DockTarget dock;
    if (!locator_.TryResolve(hwnd, job->hMon, onTaskbar ? &pt : nullptr, &dock)) {
        DockTarget fallback = locator_.Fallback(hwnd, job->hMon, DefaultDockX(job->hMon));
        if (active) {
            // Joins / reverses a running genie, which keeps its own dock target.
            dock = fallback;
        } else {
            const auto ticket = pending_.Begin(hwnd, job, fallback);
            if (!ticket) {
                renderer_.FailJob(job);
                return MW_REPLY_FAIL;
            }
            locator_.ResolveAsync(hwnd, job->hMon, fallback, [this, hwnd, ticket](DockTarget t) {
                pending_.Take(hwnd, ticket, [this, t](GenieJob* prior, DockTarget) { Dispatch(prior, t); });
            });
            return MW_REPLY_OK;
        }
    }
    Dispatch(job, dock);
    return MW_REPLY_OK;
}

void IpcServer::Forget(HWND hwnd) {
    pending_.Take(hwnd, 0, [this](GenieJob* job, DockTarget fallback) {
        // A close owns the last captured frame and remains valid after destruction.
        if (job->params.closing) Dispatch(job, fallback);
        else renderer_.FailJob(job);
    });
}

// Called on the IPC thread, or on the locator thread after a UIA scan.
void IpcServer::Dispatch(GenieJob* job, const DockTarget& dock) {
    if (IsPointStyle(job->style)) {
        Log(L"ipc: %p %ls from %.2f, %.2f", (void*)job->hwnd,
            job->style == kGenieZoom ? L"zooms" : job->style == kGenieFragments ? L"in fragments" : L"shatters",
            job->params.impactU, job->params.impactV);
    } else if (dock.hasRect) {
        Log(L"ipc: %p docks into its taskbar icon at %d,%d (icon %d px)", (void*)job->hwnd, dock.x, dock.y, dock.size);
    } else {
        Log(L"ipc: %p docks at x %d on the taskbar edge (button unknown)", (void*)job->hwnd, dock.x);
    }
    if (!ComputeGenieParams(job->winRect, job->hMon, dock, job->style, &job->params)) {
        renderer_.FailJob(job);
        return;
    }
    renderer_.Submit(job);
}

// A custom region supplied by an app can be asymmetric or have holes.
// Copy just its covered spans into the upload. The original section stays read-only.
std::unique_ptr<DWORD[]> MaskedCapture(HWND window, const DWORD* pixels, int width, int height, bool repair) {
    HRGN shape = CreateRectRgn(0, 0, 0, 0);
    if (!shape) return {};
    const DWORD size = GetWindowRgn(window, shape) == ERROR ? 0 : GetRegionData(shape, 0, nullptr);
    std::unique_ptr<BYTE[]> buffer(size ? new (std::nothrow) BYTE[size] : nullptr);
    auto* data = reinterpret_cast<RGNDATA*>(buffer.get());
    bool ok = data && GetRegionData(shape, size, data) == size;
    DeleteObject(shape);
    if (!ok) return {};
    std::unique_ptr<DWORD[]> out(new (std::nothrow) DWORD[(size_t)width * height]());
    if (!out) return {};
    auto* spans = reinterpret_cast<const RECT*>(data->Buffer);
    const RECT bounds = {0, 0, width, height};
    for (DWORD i = 0; i < data->rdh.nCount; ++i) {
        RECT r;
        if (!IntersectRect(&r, &bounds, &spans[i])) continue;
        for (int y = r.top; y < r.bottom; ++y) {
            size_t start = (size_t)y * width + r.left;
            size_t count = (size_t)(r.right - r.left);
            if (repair) {
                for (size_t x = start; x < start + count; ++x) out[x] = pixels[x] | 0xff000000u;
            } else memcpy(out.get() + start, pixels + start, count * sizeof(DWORD));
        }
    }
    return out;
}

// Maps the DLL's capture, decides the alpha fallback and uploads it. PrintWindow wrote
// straight into this section, so this is the only copy on its way to the GPU.
bool IpcServer::UploadSnapshot(HANDLE hSection, GenieJob* job, int rawW, int rawH) {
    const size_t bytes = (size_t)rawW * rawH * 4;
    const DWORD* px = (const DWORD*)MapViewOfFile(hSection, FILE_MAP_READ, 0, 0, bytes);
    if (!px) return false;

    const RECT crop = {job->cropX, job->cropY, job->cropX + job->cropW, job->cropY + job->cropH};
    DWORD material = DWMSBT_AUTO;
    DwmGetWindowAttribute(job->hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &material, sizeof(material));
    const bool composited = (GetWindowLongPtrW(job->hwnd, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP)) ||
                            (material != DWMSBT_AUTO && material != DWMSBT_NONE);
    job->forceOpaque = mw::MissingGdiAlpha(px, rawW, crop, composited);
    RECT box;
    std::unique_ptr<DWORD[]> masked;
    if (GetWindowRgnBox(job->hwnd, &box) != ERROR && !GetPropW(job->hwnd, MACWIN_REGION_PROP)) {
        masked = MaskedCapture(job->hwnd, px, rawW, rawH, job->forceOpaque);
        if (!masked) {
            UnmapViewOfFile(px);
            return false;
        }
        job->forceOpaque = false;
    }

    ComPtr<ID3D11Device> device = renderer_.Device();
    bool ok = false;
    if (device) {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = (UINT)rawW;
        td.Height = (UINT)rawH;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init = {masked ? masked.get() : px, (UINT)(rawW * 4), 0};
        HRESULT hr = device->CreateTexture2D(&td, &init, job->raw.put());
        ok = SUCCEEDED(hr);
        if (!ok) {
            Log(L"ipc: snapshot upload %d x %d failed: 0x%08lX", rawW, rawH, (unsigned long)hr);
            renderer_.CheckDevice();
        }
    }
    UnmapViewOfFile(px);
    return ok;
}
