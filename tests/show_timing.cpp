// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Measure when an out-of-context observer can learn about a new window.
// Only the two test programs run. No host, helper, DLLs or user input.
#include "../tools/show_timing.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

struct Observation {
    DWORD window;
    LONGLONG received;
};
DWORD fixturePid = 0;
std::vector<Observation> shown;

void CALLBACK OnShow(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    const auto tick = ShowTick();
    if (!fixturePid || !hwnd || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    DWORD pid = 0;
    wchar_t name[64] = {};
    if (!GetWindowThreadProcessId(hwnd, &pid) || pid != fixturePid ||
        !GetClassNameW(hwnd, name, ARRAYSIZE(name)) || wcscmp(name, L"MacWinTestWindow")) return;
    shown.push_back({HandleToULong(hwnd), tick});
    // The test window completes UpdateWindow synchronously before pumping this message.
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool RunPair(const wchar_t* exe, ShowTiming (&times)[2]) {
    shown.clear();
    Handle reader, writer, sink;
    SECURITY_ATTRIBUTES security = {sizeof(security), nullptr, TRUE};
    if (!CreatePipe(&reader.value, &writer.value, &security, 0) ||
        !SetHandleInformation(reader.value, HANDLE_FLAG_INHERIT, 0)) return false;
    sink.value = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &security, OPEN_EXISTING, 0, nullptr);
    if (sink.value == INVALID_HANDLE_VALUE) return false;
    STARTUPINFOW startup = {sizeof(startup)};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = startup.hStdError = sink.value;
    startup.hStdOutput = writer.value;
    PROCESS_INFORMATION process = {};
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --show-timing";
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process))
        return false;
    Handle client;
    client.value = process.hProcess;
    CloseHandle(process.hThread);
    fixturePid = process.dwProcessId;
    const auto deadline = GetTickCount64() + 10000;
    for (;;) {
        const auto now = GetTickCount64();
        if (now >= deadline) break;
        DWORD wait = MsgWaitForMultipleObjectsEx(1, &client.value, static_cast<DWORD>(deadline - now),
                                                  QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (wait != WAIT_OBJECT_0 + 1) break;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    fixturePid = 0;
    DWORD code = 0, bytes = 0;
    if (WaitForSingleObject(client.value, 0) != WAIT_OBJECT_0) {
        TerminateProcess(client.value, 1);
        return false;
    }
    if (!GetExitCodeProcess(client.value, &code) || code || shown.size() != 2 ||
        !PeekNamedPipe(reader.value, nullptr, 0, nullptr, &bytes, nullptr) || bytes != sizeof(times)) {
        std::printf("Client exit %lu, SHOW events %zu, bytes %lu\n", code, shown.size(), bytes);
        return false;
    }
    return ReadFile(reader.value, times, sizeof(times), &bytes, nullptr) && bytes == sizeof(times);
}

struct Stats {
    int returned = 0, painting = 0, painted = 0;
    std::vector<double> delay;
};

bool Measure(const wchar_t* exe, const char* arch) {
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return false;
    std::printf("QPC %s frequency=%lld\n", arch, frequency.QuadPart);
    Stats stats[2];
    for (int pair = 1; pair <= 30; ++pair) {
        ShowTiming times[2] = {};
        if (!RunPair(exe, times)) {
            std::printf("Missing window pair %s %d\n", arch, pair);
            return false;
        }
        for (DWORD i = 0; i < 2; ++i) {
            const auto& t = times[i];
            const auto when = shown[i].received;
            if (t.ordinal != i || t.window != shown[i].window || !t.show || t.show > t.returned ||
                t.show > t.paint || t.paint > t.painted || t.show > when ||
                (i && (t.show <= times[0].painted || t.show <= shown[0].received))) return false;
            auto& s = stats[i];
            s.delay.push_back(1000.0 * (when - t.show) / frequency.QuadPart);
            s.returned += when >= t.returned;
            s.painting += when >= t.paint;
            s.painted += when >= t.painted;
            std::printf("QPC %s %d.%lu show=%lld return=%lld paint=%lld end=%lld observed=%lld\n",
                        arch, pair, i + 1, t.show, t.returned, t.paint, t.painted, when);
        }
    }
    for (int i = 0; i < 2; ++i) {
        auto& s = stats[i];
        std::sort(s.delay.begin(), s.delay.end());
        auto percentile = [&](size_t p) { return s.delay[(s.delay.size() * p + 99) / 100 - 1]; };
        std::printf("SHOW %s window %d: %zu pairs, after return %d, after paint start %d, after paint end %d, "
                    "p50 %.3f ms, p95 %.3f ms\n", arch, i + 1, s.delay.size(), s.returned, s.painting, s.painted,
                    percentile(50), percentile(95));
    }
    return true;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const wchar_t* environment = _wgetenv(L"LAMPWIN_RUNNER_ENVIRONMENT");
    if (argc != 3 || !environment || wcscmp(environment, L"github-hosted") || !_wgetenv(L"GITHUB_ACTIONS")) return 1;
    auto events = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, OnShow, 0, 0,
                                  WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!events) return 2;
    bool ok = Measure(argv[1], "x64") && Measure(argv[2], "x86");
    UnhookWinEvent(events);
    return ok ? 0 : 3;
}
