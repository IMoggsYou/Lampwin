// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Exercise the production WinEvents listener and renderer with x86/x64 fixtures.
// No host, injection, settings, log files or user profile.
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>
#include "host/log.h"
#include "host/render/device.h"
#include "host/win_events.h"

namespace {

struct Sample {
    uint64_t sequence;
    DWORD pid;
    std::wstring result;
    int frames;
    LONGLONG tick;
};
std::mutex traceLock;
std::condition_variable changed;
std::vector<Sample> samples;

LONGLONG Clock() {
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    return tick.QuadPart;
}

}  // namespace

// Use the renderer's existing instrumentation in memory. A start is recorded
// only after Present(S_OK) and verified placement above the foreground window.
bool TraceAnimations() { return true; }

void TraceSwitch(uint64_t sequence, DWORD pid, const wchar_t* result, int frames, DWORD) {
    std::lock_guard guard(traceLock);
    samples.push_back({sequence, pid, result, frames, Clock()});
    changed.notify_one();
}

void Log(const wchar_t* format, ...) {
    if (wcsncmp(format, L"render:", 7)) return;
    wchar_t text[1024] = {};
    va_list args;
    va_start(args, format);
    vswprintf(text, ARRAYSIZE(text) - 1, format, args);
    va_end(args);
    std::printf("%ls\n", text);
}

namespace {

struct Input {
    DWORD pid;
    LONGLONG tick;
    uint64_t sequence = 0;
};

int VerifyFrames(const std::vector<Input>& inputs) {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    std::vector<double> latency;
    int frames = 0, reversed = 0;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const auto& input = inputs[i];
        const auto until = i + 1 < inputs.size() ? inputs[i + 1].tick : LLONG_MAX;
        std::vector<const Sample*> group;
        for (const auto& s : samples) {
            if (s.sequence == input.sequence && s.pid == input.pid) group.push_back(&s);
        }
        if (group.size() != 3 || group[0]->result != L"focus" || group[0]->tick < input.tick ||
            group[1]->result != L"start" || group[1]->tick >= until || group[2]->frames < 2 ||
            (group[2]->result != L"done" && (group[2]->tick < until ||
             (group[2]->result != L"reverse" && group[2]->result != L"cancel" && group[2]->result != L"replace")))) {
            std::printf("Round %zu: invalid trace", i + 1);
            for (auto s : group) std::printf(" %ls(%d)", s->result.c_str(), s->frames);
            std::puts("");
            continue;
        }
        frames += group[2]->frames;
        reversed += group[2]->result == L"reverse";
        latency.push_back(1000.0 * (group[1]->tick - input.tick) / freq.QuadPart);
    }
    std::sort(latency.begin(), latency.end());
    std::printf("Renderer: %zu/%zu paired starts and ends, %d submissions, %d reversals\n",
                latency.size(), inputs.size(), frames, reversed);
    if (latency.size() != inputs.size() || samples.size() != 3 * inputs.size()) return 10;
    auto percentile = [&](size_t p) { return latency[(latency.size() * p + 99) / 100 - 1]; };
    std::printf("Request to first Present and placement: p50 %.2f ms, p95 %.2f ms, p99 %.2f ms\n",
                percentile(50), percentile(95), percentile(99));
    return 0;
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

int Exercise(Client& a, Client& b, Renderer& renderer, std::vector<Input>& inputs) {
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
        inputs.push_back({target.pid, Clock()});
        if (!PostMessageW(source.hwnd, WM_APP + 1, target.pid, reinterpret_cast<LPARAM>(target.hwnd))) return 5;
        std::vector<Activation> changes;
        for (;;) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (!msg.hwnd && msg.message == wake) {
                    auto change = events.Consume();
                    if (!change.sequence) continue;
                    changes.push_back(change);
                    if (change.target.hwnd != target.hwnd || change.target.pid != target.pid) continue;
                    SwitchCue cue;
                    cue.change = change;
                    if (!GetWindowRect(target.hwnd, &cue.window) ||
                        FAILED(DwmGetWindowAttribute(target.hwnd, DWMWA_EXTENDED_FRAME_BOUNDS,
                                                     &cue.frame, sizeof(cue.frame)))) return 9;
                    cue.scale = GetDpiForWindow(target.hwnd) / 96.0f;
                    cue.radius = 12 * cue.scale;
                    cue.color = GetSysColor(COLOR_HIGHLIGHT);
                    cue.style = i % (kGenieZoom + 1);
                    renderer.SwitchTo(cue);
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
            inputs.back().sequence = lastSequence;
        } else {
            std::printf("Round %d yielded %zu transitions with missing, duplicate or wrong identity\n",
                        i + 1, changes.size());
        }
    }
    std::printf("WinEvents: %d confirmed switches, %d correctly paired activations at %lu ms\n",
                rounds, observed, interval);
    if (failedPost || observed != rounds) return 8;
    std::unique_lock guard(traceLock);
    changed.wait_for(guard, std::chrono::seconds(3), [&] {
        return !samples.empty() && samples.back().sequence == lastSequence && samples.back().frames >= 0;
    });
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
    Renderer renderer;
    if (!renderer.Start()) return 11;
    std::vector<Input> inputs;
    int result = Exercise(a, b, renderer, inputs);
    renderer.Stop();
    return result ? result : VerifyFrames(inputs);
}
