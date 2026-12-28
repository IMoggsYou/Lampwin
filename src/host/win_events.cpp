// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#include "host/win_events.h"
#include "host/log.h"
#include <dwmapi.h>
#include <unordered_set>

namespace {

WinEvents::Callbacks g_cb;
ActivationTracker g_tracker;
bool g_posted = false;
bool g_recheck = false;
DWORD g_recheckTime = 0;

void PostForeground() {
    if (g_posted || !g_cb.foreground) return;
    g_posted = true;
    g_cb.foreground();
}

bool Track(HWND h, DWORD pid, DWORD tid, DWORD time) {
    if (h != GetForegroundWindow()) return false;
    const Activation previous = g_tracker.Pending();
    if (!g_tracker.Focus(h, pid, tid, time)) return false;
    if (TraceAnimations()) {
        if (previous.target.hwnd)
            TraceSwitch(previous.sequence, previous.target.pid, L"coalesced");
        const auto& pending = g_tracker.Pending();
        TraceSwitch(pending.sequence, pid, pending.target.hwnd ? L"focus" : L"initial", -1, GetTickCount() - time);
    }
    return true;
}

std::unordered_set<HWND> g_taskbarWindows;   // windows that (probably) have a button

// Roughly the shell's own rule for getting a taskbar button.
bool HasTaskbarButton(HWND hwnd) {
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return false;
    if (ex & WS_EX_APPWINDOW) return true;
    return GetWindow(hwnd, GW_OWNER) == nullptr;
}

}  // namespace

void WinEvents::Reset() {
    g_recheck = false;
    g_tracker.Reset();
    g_taskbarWindows.clear();
    EnumWindows([](HWND h, LPARAM) -> BOOL {
        if (!IsWindowVisible(h) || !HasTaskbarButton(h)) return TRUE;
        g_taskbarWindows.insert(h);
        DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid), cloak = 0;
        if (tid && pid != GetCurrentProcessId() && !IsIconic(h) &&
            SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak)
            g_tracker.Visible(h, pid, tid, true);
        return TRUE;
    }, 0);
    HWND h = GetForegroundWindow();
    DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid);
    if (tid && HasTaskbarButton(h)) g_tracker.Focus(h, pid, tid, 0);
    Consume();
}

Activation WinEvents::Consume() {
    // A desktop reorder is only a hint. Check the actual foreground on dispatch.
    if (g_recheck) {
        g_recheck = false;
        HWND h = GetForegroundWindow();
        DWORD pid = 0, tid = h ? GetWindowThreadProcessId(h, &pid) : 0;
        if (tid && pid != GetCurrentProcessId() && g_tracker.CanReconcile(h, pid, tid) &&
            HasTaskbarButton(h) && IsWindowVisible(h) && !IsIconic(h)) {
            if (Track(h, pid, tid, g_recheckTime) && TraceAnimations())
                Log(L"trace=reconcile seq=%llu", g_tracker.Pending().sequence);
        }
    }
    g_posted = false;
    return g_tracker.Consume();
}

bool WinEvents::Start(Callbacks cb) {
    g_cb = std::move(cb);
    // EVENT_OBJECT_DESTROY (0x8001) .. EVENT_OBJECT_HIDE (0x8003) covers show as well.
    hook_ = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, nullptr, Proc, 0, 0,
                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    foreground_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, Proc, 0, 0, flags);
    reorder_ = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr, Proc, 0, 0, flags);
    if (!reorder_) Log(L"windows: desktop reorder notifications unavailable");
    minimize_ = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, Proc, 0, 0, flags);
    Reset();
    return hook_ && foreground_ && minimize_;
}

void WinEvents::Stop() {
    if (hook_) UnhookWinEvent(hook_);
    if (foreground_) UnhookWinEvent(foreground_);
    if (reorder_) UnhookWinEvent(reorder_);
    reorder_ = nullptr;
    if (minimize_) UnhookWinEvent(minimize_);
    foreground_ = minimize_ = nullptr;
    hook_ = nullptr;
    g_taskbarWindows.clear();
    g_tracker.Reset();
    g_cb = {};
    g_recheck = false;
    g_posted = false;
}

void CALLBACK WinEvents::Proc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD time) {
    if (event == EVENT_OBJECT_REORDER) {
        if (hwnd == GetDesktopWindow() && !g_recheck) {
            g_recheck = true;
            g_recheckTime = time;
            PostForeground();
        }
        return;
    }
    if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (event == EVENT_OBJECT_DESTROY || event == EVENT_OBJECT_HIDE || event == EVENT_SYSTEM_MINIMIZESTART)
        g_tracker.Forget(hwnd);
    if (event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND) return;
    if (event == EVENT_OBJECT_DESTROY) {
        if (g_cb.destroyed) g_cb.destroyed(hwnd);
        if (g_taskbarWindows.erase(hwnd) && g_cb.taskbarChanged) g_cb.taskbarChanged();
        return;
    }
    if (!HasTaskbarButton(hwnd)) return;
    DWORD pid = 0, tid = GetWindowThreadProcessId(hwnd, &pid);
    if (!tid) return;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        if (Track(hwnd, pid, tid, time)) PostForeground();
        return;
    }
    if (event == EVENT_OBJECT_SHOW) {
        g_taskbarWindows.insert(hwnd);
        if (!IsIconic(hwnd)) g_tracker.Visible(hwnd, pid, tid, hwnd != GetForegroundWindow());
    }
    if (g_cb.taskbarChanged) g_cb.taskbarChanged();
}
