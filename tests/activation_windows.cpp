// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Exercise the production WinEvents listener with x86/x64 fixtures.
// No host, injection, settings, log files or user profile.
#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include <string>
#include <vector>
#include "common/names.h"
#include "host/log.h"
#include "host/win_events.h"

namespace {
int focusEvents = 0;
bool unexpected = false;
}

bool TraceAnimations() { return true; }
void TraceSwitch(uint64_t, DWORD, const wchar_t* result, DWORD) {
    if (wcscmp(result, L"focus") == 0) ++focusEvents;
    else unexpected = true;
}

void Log(const wchar_t* format, ...) { std::printf("%ls\n", format); }

namespace {

bool HasOverlay() {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, MACWIN_GHOST_WNDCLASS, nullptr))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h)) return true;
    }
    return false;
}

struct Client {
    HWND hwnd = nullptr;
    HANDLE process = nullptr;
    DWORD pid = 0;
    Client() = default;
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    bool Start(const wchar_t* exe) {
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --switch-test";
        STARTUPINFOW info = {sizeof(info)};
        PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info, &pi)) return false;
        process = pi.hProcess;
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread);
        if (WaitForInputIdle(process, 10000) != 0) return false;
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            auto& client = *reinterpret_cast<Client*>(data);
            DWORD owner = 0;
            wchar_t name[64] = {};
            if (GetWindowThreadProcessId(window, &owner) && owner == client.pid &&
                GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, L"MacWinTestWindow") == 0) {
                client.hwnd = window;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(this));
        return Visible();
    }

    bool Visible() const {
        DWORD owner = 0;
        return hwnd && GetWindowThreadProcessId(hwnd, &owner) && owner == pid && IsWindowVisible(hwnd) &&
               !IsIconic(hwnd) && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }

    ~Client() {
        if (!process) return;
        DWORD owner = 0;
        if (hwnd && GetWindowThreadProcessId(hwnd, &owner) && owner == pid) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(process, 3000) == WAIT_TIMEOUT) TerminateProcess(process, 1);
        CloseHandle(process);
    }
};

int Exercise(Client& a, Client& b) {
    constexpr UINT wake = WM_APP + 9;
    constexpr int rounds = 100;
    constexpr DWORD interval = 72;
    MSG msg;
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    const DWORD observer = GetCurrentThreadId();
    bool failedPost = false;
    struct Listener : WinEvents {
        ~Listener() { Stop(); }
    } events;
    if (!events.Start({{}, {}, [&] {
        if (!PostThreadMessageW(observer, wake, 0, 0)) failedPost = true;
    }})) return 3;
    unsigned long long lastSequence = 0;
    int observed = 0;
    for (int i = 0; i < rounds; ++i) {
        const Client& source = a.hwnd == GetForegroundWindow() ? a : b;
        const Client& target = &source == &a ? b : a;
        if (!source.Visible() || !target.Visible() || source.hwnd != GetForegroundWindow()) return 4;
        const auto deadline = GetTickCount64() + interval;
        if (!PostMessageW(source.hwnd, WM_APP + 1, target.pid, reinterpret_cast<LPARAM>(target.hwnd))) return 5;
        std::vector<Activation> changes;
        for (;;) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (!msg.hwnd && msg.message == wake) {
                    auto change = events.Consume();
                    if (!change.sequence) continue;
                    changes.push_back(change);
                    if (HasOverlay()) return 9;
                } else {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
            const auto now = GetTickCount64();
            if (now >= deadline) break;
            if (MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now), QS_ALLINPUT,
                                            MWMO_INPUTAVAILABLE) == WAIT_FAILED) return 6;
        }
        if (GetForegroundWindow() != target.hwnd || !source.Visible() || !target.Visible()) {
            std::printf("Foreground transfer failed in round %d\n", i + 1);
            return 7;
        }
        if (changes.size() == 1 && changes[0].sequence > lastSequence && changes[0].source.hwnd == source.hwnd &&
            changes[0].source.pid == source.pid && changes[0].target.hwnd == target.hwnd &&
            changes[0].target.pid == target.pid && changes[0].target.Current()) {
            ++observed;
            lastSequence = changes[0].sequence;
        } else {
            std::printf("Round %d yielded %zu transitions with missing, duplicate or wrong identity\n",
                        i + 1, changes.size());
        }
    }
    std::printf("WinEvents: %d confirmed switches, %d correctly paired activations at %lu ms\n",
                rounds, observed, interval);
    if (failedPost || observed != rounds || focusEvents != rounds || unexpected || HasOverlay()) return 8;
    std::puts("WinEvents: no switch overlays or additional focus events in the observer.");
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const wchar_t* environment = _wgetenv(L"LAMPWIN_RUNNER_ENVIRONMENT");
    if (argc != 3 || !environment || wcscmp(environment, L"github-hosted") || !_wgetenv(L"GITHUB_ACTIONS")) return 1;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Client a, b;
    if (!a.Start(argv[1]) || !b.Start(argv[2])) return 2;
    DWORD cloak = 0;
    if ((GetForegroundWindow() != a.hwnd && GetForegroundWindow() != b.hwnd) ||
        FAILED(DwmGetWindowAttribute(a.hwnd, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || cloak ||
        FAILED(DwmGetWindowAttribute(b.hwnd, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || cloak) {
        std::puts("No usable foreground desktop or DWM on this worker.");
        return 77;
    }
    return Exercise(a, b);
}
