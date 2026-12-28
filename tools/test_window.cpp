// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// MacWinTestWindow.exe - development helper. Shows a plain window and, on request,
// minimizes / restores itself through both paths the hooks cover (the title bar's
// SC_MINIMIZE / SC_RESTORE and ShowWindow):
//   --cycle N   N slow rounds (1.5 s apart)
//   --rapid N   N rounds of clicks faster than the animation itself, so every genie
//               is turned around mid-flight
//   --open-close N   opens a window and closes it again (WM_CLOSE), N times: the open
//                    and close effects
//   --corners [--quiet]   checks the window corners (see corner_test.cpp; its own exit
//                         code and report)
// The exit code reports the final state: 0 = restored and visible, 10 = still
// minimized, 11 = still cloaked (invisible), 12 = both.

#include <windows.h>
#include <dwmapi.h>
#include <stdlib.h>
#include <stdio.h>
#include <vector>
#include "show_timing.h"

int RunCornerTest(HINSTANCE hInst, bool quiet, bool snap);   // corner_test.cpp

namespace {

enum Action { kSysMin, kSysRestore, kShowMin, kShowRestore, kCheck, kClose };
struct Step {
    Action action;
    UINT waitMs;   // until the next step
};

std::vector<Step> g_steps;
size_t g_next = 0;
int g_exitCode = 0;
const UINT_PTR kTimer = 1;
HANDLE g_trace = INVALID_HANDLE_VALUE;
bool g_switchTest = false;
ShowTiming* g_timing = nullptr;

// Only test clients produce input records. The observer correlates the QPC clock
// with the trace from the host, without adding any imports to a hook DLL.
void Record(HWND hwnd, const char* action) {
    if (g_trace == INVALID_HANDLE_VALUE) return;
    UINT cloak = 0;
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloak, sizeof(cloak)))) cloak = UINT_MAX;
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    char line[256];
    int n = snprintf(line, sizeof(line), "input=%s hwnd=%p qpc=%lld visible=%d iconic=%d cloak=%u focus=%d\n",
                     action, (void*)hwnd, tick.QuadPart, !!IsWindowVisible(hwnd), !!IsIconic(hwnd), cloak,
                     GetForegroundWindow() == hwnd);
    DWORD written = 0;
    if (n <= 0 || n >= (int)sizeof(line) || !WriteFile(g_trace, line, n, &written, nullptr) || written != (DWORD)n) {
        g_exitCode = 14;
    }
}

void CheckRestored(HWND hwnd) {
    BOOL iconic = IsIconic(hwnd);
    UINT cloaked = 0;
    HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (!g_exitCode) {
        g_exitCode = FAILED(hr) || !IsWindowVisible(hwnd) ? 13
                   : (iconic && cloaked) ? 12 : iconic ? 10 : cloaked ? 11 : 0;
    }
}

void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    for (int y = 0; y < rc.bottom; y += 4) {
        RECT band = {0, y, rc.right, y + 4};
        int k = rc.bottom ? y * 255 / rc.bottom : 0;
        HBRUSH b = CreateSolidBrush(RGB(40 + k / 3, 90 + k / 4, 200 - k / 3));
        FillRect(dc, &band, b);
        DeleteObject(b);
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT font = CreateFontW(-36, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                             L"Segoe UI");
    HGDIOBJ old = SelectObject(dc, font);
    DrawTextW(dc, L"MacWin – okno testowe", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
    DeleteObject(font);
    EndPaint(hwnd, &ps);
}

void Run(HWND hwnd) {
    KillTimer(hwnd, kTimer);
    if (g_next >= g_steps.size()) {
        DestroyWindow(hwnd);
        return;
    }
    const Step& s = g_steps[g_next++];
    static const char* const names[] = {"minimize", "restore", "minimize", "restore", "check", "close"};
    Record(hwnd, names[s.action]);
    switch (s.action) {
        case kSysMin: PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0); break;
        case kSysRestore: PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0); break;
        case kShowMin: ShowWindow(hwnd, SW_MINIMIZE); break;
        case kShowRestore: ShowWindow(hwnd, SW_RESTORE); break;
        case kClose: CheckRestored(hwnd); PostMessageW(hwnd, WM_CLOSE, 0, 0); return;
        case kCheck: CheckRestored(hwnd); break;
    }
    if (!SetTimer(hwnd, kTimer, s.waitMs, nullptr)) {
        g_exitCode = 15;
        DestroyWindow(hwnd);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_APP + 1: {
            // Only the foreground fixture may hand focus to its visible partner.
            if (!g_switchTest || GetForegroundWindow() != hwnd) return 0;
            HWND peer = (HWND)lp;
            DWORD pid = 0;
            wchar_t name[64] = {};
            GetWindowThreadProcessId(peer, &pid);
            if (pid != wp || !GetClassNameW(peer, name, 64) || wcscmp(name, L"MacWinTestWindow") != 0 ||
                !IsWindowVisible(peer) || IsIconic(peer)) return 0;
            Record(hwnd, "switch");
            return SetForegroundWindow(peer);
        }
        case WM_PAINT:
            if (g_timing && !g_timing->paint) {
                g_timing->paint = ShowTick();
                Paint(hwnd);
                g_timing->painted = ShowTick();
            } else {
                Paint(hwnd);
            }
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_TIMER:
            if (wp == kTimer) Run(hwnd);
            return 0;
        case WM_DESTROY: Record(hwnd, "destroy"); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int Count(const wchar_t* cmdLine, const wchar_t* flag) {
    const wchar_t* c = wcsstr(cmdLine, flag);
    if (!c) return 0;
    int n = _wtoi(c + wcslen(flag));
    return n > 0 ? n : 1;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (wcsstr(cmdLine, L"--corners"))
        return RunCornerTest(hInst, wcsstr(cmdLine, L"--quiet") != nullptr, !wcsstr(cmdLine, L"--no-snap"));
    g_switchTest = wcsstr(cmdLine, L"--switch-test") != nullptr;
    const bool timing = wcscmp(cmdLine, L"--show-timing") == 0;
    if (timing && (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_PIPE ||
                   !_wgetenv(L"GITHUB_ACTIONS"))) return 17;
    if (const wchar_t* path = _wgetenv(L"MACWIN_TEST_TRACE")) {
        g_trace = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_trace == INVALID_HANDLE_VALUE) return 14;
    }
    if (!!Count(cmdLine, L"--cycle") + !!Count(cmdLine, L"--rapid") + !!Count(cmdLine, L"--open-close") > 1)
        return 16;
    for (int i = Count(cmdLine, L"--cycle"); i > 0; --i) {
        g_steps.insert(g_steps.end(),
                       {{kSysMin, 1500}, {kSysRestore, 1500}, {kShowMin, 1500}, {kShowRestore, 1500}});
    }
    for (int i = Count(cmdLine, L"--rapid"); i > 0; --i) {
        // Every wait is shorter than the 450 ms genie: each click lands mid-flight.
        g_steps.insert(g_steps.end(), {{kSysMin, 200},
                                       {kSysRestore, 150},
                                       {kSysMin, 100},
                                       {kSysRestore, 250},
                                       {kShowMin, 120},
                                       {kShowRestore, 90},
                                       {kShowMin, 60},
                                       {kShowRestore, 1200}});
    }
    if (!g_steps.empty()) g_steps.push_back({kCheck, 300});
    // One window per round, closed again after a moment; the window ends the round.
    int openClose = Count(cmdLine, L"--open-close");
    if (openClose) g_steps = {{kClose, 0}};

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"MacWinTestWindow";
    RegisterClassExW(&wc);
    const int rounds = timing ? 2 : (openClose ? openClose : 1);
    for (int round = 0; round < rounds; ++round) {
        if (round > 0 && !timing) Sleep(700);
        g_next = 0;
        HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"MacWin – okno testowe", WS_OVERLAPPEDWINDOW,
                                    CW_USEDEFAULT, CW_USEDEFAULT, 900, 600, nullptr, nullptr, hInst, nullptr);
        if (!hwnd) return 15;
        Record(hwnd, "open");
        ShowTiming times = {HandleToULong(hwnd), static_cast<DWORD>(round)};
        if (timing) {
            g_timing = &times;
            times.show = ShowTick();
        }
        ShowWindow(hwnd, SW_SHOWNORMAL);
        if (timing) times.returned = ShowTick();
        UpdateWindow(hwnd);
        if (timing) {
            g_timing = nullptr;
            DWORD written = 0;
            if (!times.painted || !WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &times, sizeof(times),
                                              &written, nullptr) || written != sizeof(times)) return 18;
        }
        if (g_switchTest) {
            SetForegroundWindow(hwnd);
            Record(hwnd, "ready");
        }
        if (!g_steps.empty() && !SetTimer(hwnd, kTimer, 1500, nullptr)) return 15;

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (g_trace != INVALID_HANDLE_VALUE) CloseHandle(g_trace);
    return g_exitCode;
}
