// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Two real windows, the production renderer and its actual snapshot cache.
// No global hooks, taskbar automation, screen capture or profile changes.
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>
#include "host/log.h"
#include "host/render/device.h"
#include "window_fixture.h"

namespace {
constexpr int pairs = 500;
std::mutex lock;
std::condition_variable retired;
int completions = 0;
std::vector<std::wstring> records;

struct Signals {
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE reveal = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Signals() = default;
    Signals(const Signals&) = delete;
    Signals& operator=(const Signals&) = delete;
    ~Signals() {
        if (done) CloseHandle(done);
        if (reveal) CloseHandle(reveal);
    }

    bool Bind(GenieJob* job) {
        const auto self = GetCurrentProcess();
        if (!done || !reveal || !ResetEvent(done) || !ResetEvent(reveal)) return false;
        if (!DuplicateHandle(self, done, self, &job->hDone, 0, FALSE, DUPLICATE_SAME_ACCESS)) return false;
        if (job->rising && !DuplicateHandle(self, reveal, self, &job->hRevealed, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            CloseHandle(job->hDone);
            return false;
        }
        return true;
    }
};

struct Window {
    Client fixture;
    RECT rect{};
    Signals signals;
    ComPtr<ID3D11Texture2D> texture;

    bool Prepare(const wchar_t* exe, int x, Renderer& renderer) {
        if (!fixture.Start(exe)) return false;
        HWND h = fixture.hwnd;
        if (!SetWindowPos(h, nullptr, x, 80, 320, 220, SWP_NOZORDER | SWP_NOACTIVATE) ||
            !GetWindowRect(h, &rect)) return false;
        D3D11_TEXTURE2D_DESC t = {};
        t.Width = rect.right - rect.left;
        t.Height = rect.bottom - rect.top;
        t.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        t.SampleDesc.Count = t.ArraySize = t.MipLevels = 1;
        t.Usage = D3D11_USAGE_IMMUTABLE;
        t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        std::vector<DWORD> pixels(t.Width * t.Height);
        for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = 0xff307090u + (i % 64);
        D3D11_SUBRESOURCE_DATA data = {pixels.data(), t.Width * 4, 0};
        auto device = renderer.Device();
        return device && SUCCEEDED(device->CreateTexture2D(&t, &data, texture.put()));
    }

    bool Queue(Renderer& renderer, bool rising, int style) {
        auto job = std::make_unique<GenieJob>();
        job->hwnd = fixture.hwnd;
        job->trace.pid = fixture.pid;
        job->trace.kind = rising;
        job->winRect = rect;
        job->cropW = rect.right - rect.left;
        job->cropH = rect.bottom - rect.top;
        job->rising = job->useCache = rising;
        if (!rising) job->raw = texture;
        job->durationMs = 80;
        job->style = style;
        job->hMon = MonitorFromWindow(fixture.hwnd, MONITOR_DEFAULTTONEAREST);
        DockTarget dock = {int(rect.left + 130), int(rect.bottom + 58), 24, true};
        if (!ComputeGenieParams(rect, job->hMon, dock, style, &job->params) || !signals.Bind(job.get())) return false;
        QueryPerformanceCounter(&job->requestedAt);
        renderer.Retain(fixture.hwnd);
        renderer.Submit(job.release());
        return true;
    }

    bool Change(bool restore) {
        DWORD owner = 0;
        HWND h = fixture.hwnd;
        if (!GetWindowThreadProcessId(h, &owner) || owner != fixture.pid ||
            WaitForSingleObject(fixture.process, 0) != WAIT_TIMEOUT || !!IsIconic(h) != restore) return false;
        DWORD_PTR reply;
        if (!SendMessageTimeoutW(h, WM_SYSCOMMAND, restore ? SC_RESTORE : SC_MINIMIZE, 0,
                                 SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 5000, &reply)) return false;
        if (!restore) return IsIconic(h);
        DWORD cloak = 1;
        return SetEvent(signals.reveal) && fixture.Visible() &&
               SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak;
    }
};

long long Value(const std::wstring& row, const std::wstring& key) {
    auto offset = row.find(key);
    return offset == std::wstring::npos ? -1 : _wtoi64(row.c_str() + offset + key.size());
}

int Exercise(Renderer& renderer, const wchar_t* a, const wchar_t* b) {
    Window windows[2];
    if (!windows[0].Prepare(a, 50, renderer) || !windows[1].Prepare(b, 405, renderer)) return 3;
    HANDLE waits[] = {windows[0].signals.done, windows[1].signals.done};
    int total = 0;
    long long frames = 0;
    std::vector<double> latency;
    for (int round = 0; round < pairs; ++round) {
        for (bool restore : {false, true}) {
            if (!windows[0].Queue(renderer, restore, round % 3) ||
                !windows[1].Queue(renderer, restore, (round + 1) % 3)) return 4;
            if (WaitForMultipleObjects(2, waits, TRUE, 10000) != WAIT_OBJECT_0) return 5;
            for (auto& window : windows) {
                if (!window.Change(restore)) {
                    std::printf("Window state failed, pair %d, restore=%d, error %lu\n", round, restore, GetLastError());
                    return 6;
                }
            }
            total += 2;
            std::unique_lock guard(lock);
            if (!retired.wait_for(guard, std::chrono::seconds(5), [total] { return completions >= total; }) ||
                records.size() != 2 || completions != total) return 7;
            for (auto& window : windows) {
                auto& client = window.fixture;
                auto it = std::find_if(records.begin(), records.end(), [&](const auto& line) {
                    return Value(line, L" pid=") == client.pid;
                });
                if (it == records.end() || Value(*it, L" kind=") != restore ||
                    it->find(L" decision=new ") == std::wstring::npos || Value(*it, L" count=") < 1 ||
                    Value(*it, L" other=") != 0 || Value(*it, L" freq=") <= 0 ||
                    Value(*it, L" present=") < Value(*it, L" ipc=") ||
                    renderer.IsActive(client.hwnd) ||
                    renderer.HasSnapshot(client.hwnd, window.rect.right - window.rect.left,
                                        window.rect.bottom - window.rect.top) == restore) {
                    if (it != records.end()) std::printf("%ls\n", it->c_str());
                    return 8;
                }
                frames += Value(*it, L" count=");
                latency.push_back(1000. * (Value(*it, L" present=") - Value(*it, L" ipc=")) / Value(*it, L" freq="));
            }
            records.clear();
        }
        if (round == 9 || (round + 1) % 100 == 0) {
            DWORD handles = 0;
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            std::printf("Cycles %d, handles %lu, USER %lu, GDI %lu\n", (round + 1) * 2, handles,
                        GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS),
                        GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
        }
    }
    std::sort(latency.begin(), latency.end());
    auto p = [&](size_t pct) { return latency[(latency.size() * pct + 99) / 100 - 1]; };
    std::printf("Verified %d minimize/restore cycles, %d render jobs, %lld submissions. "
                "Queue to first Present p50 %.2f ms p95 %.2f ms p99 %.2f ms\n",
                pairs * 2, total, frames, p(50), p(95), p(99));
    return 0;
}
}  // namespace

bool TraceAnimations() { return true; }

void Log(const wchar_t* format, ...) {
    if (!wcsncmp(format, L"trace=pacing ", 13)) {
        std::lock_guard guard(lock);
        ++completions;
        retired.notify_one();
        return;
    }
    if (wcsncmp(format, L"trace=anim ", 11)) return;
    wchar_t text[1024] = {};
    va_list args;
    va_start(args, format);
    vswprintf(text, ARRAYSIZE(text) - 1, format, args);
    va_end(args);
    std::lock_guard guard(lock);
    records.emplace_back(text);
}

int wmain(int argc, wchar_t** argv) {
    const wchar_t* environment = _wgetenv(L"LAMPWIN_RUNNER_ENVIRONMENT");
    if (argc != 3 || !environment || wcscmp(environment, L"github-hosted") || !_wgetenv(L"GITHUB_ACTIONS")) return 1;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Renderer renderer;
    if (!renderer.Start()) return 2;
    const auto rc = Exercise(renderer, argv[1], argv[2]);
    renderer.Stop();
    if (rc) std::printf("Cycle test failed at check %d\n", rc);
    return rc;
}
