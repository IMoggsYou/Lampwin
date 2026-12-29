// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <objbase.h>
#include <memory>
#include <system_error>
#include <thread>
#include "host/log.h"

// The owner handles these two requests on the host's normal message queue. No
// window, COM object or network operation is waited on by the IPC thread.
inline constexpr WPARAM kWorkerReady = 0x100;
inline constexpr WPARAM kWorkerDone = 0x101;
inline constexpr UINT kWorkerStop = WM_APP + 100;

template <typename Update>
class WindowWorker {
public:
    using Run = void (*)(HWND, UINT, std::unique_ptr<Update>);

    void Init(HWND notify, UINT message, UINT update, Run run) {
        notify_ = notify;
        message_ = message;
        update_ = update;
        run_ = run;
    }

    void Apply(Update value) {
        wanted_ = true;
        pending_ = std::make_unique<Update>(std::move(value));
        Dispatch();
    }

    void Stop() {
        wanted_ = false;
        pending_.reset();
        Dispatch();
    }

    bool Busy() const { return state_ != State::Idle; }
    bool Notify(UINT message) const {
        return state_ == State::Running && wanted_ && PostMessageW(control_, message, 0, 0);
    }

    void OnMessage(WPARAM request, LPARAM value) {
        if (request == kWorkerReady && state_ == State::Starting) {
            control_ = (HWND)value;
            state_ = State::Running;
            Dispatch();
        } else if (request == kWorkerDone && Busy()) {
            const bool restart = state_ == State::Stopping && wanted_;
            control_ = nullptr;
            state_ = State::Idle;
            if (restart) Dispatch();
            else pending_.reset();   // a failed Create retries only on a new Apply
        }
    }

private:
    enum class State { Idle, Starting, Running, Stopping };
    State state_ = State::Idle;
    HWND notify_ = nullptr, control_ = nullptr;
    UINT message_ = 0, update_ = 0;
    Run run_ = nullptr;
    bool wanted_ = false;
    std::unique_ptr<Update> pending_;

    void Dispatch() {
        if (state_ == State::Idle && pending_) {
            // The thread owns all of its arguments and never references this
            // object. The owner keeps the notification window until Done.
            try {
                std::thread([notify = notify_, msg = message_, run = run_, initial = std::move(pending_)]() mutable {
                    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                    if (SUCCEEDED(hr)) {
                        try {
                            run(notify, msg, std::move(initial));
                        } catch (const std::exception& e) {
                            Log(L"window worker: %hs", e.what());
                        }
                        CoUninitialize();
                    } else Log(L"window worker: COM startup failed (%08lX)", (unsigned long)hr);
                    if (!PostMessageW(notify, msg, kWorkerDone, 0))
                        Log(L"window worker: completion failed (%lu)", GetLastError());
                }).detach();
                state_ = State::Starting;
            } catch (const std::system_error& e) {
                Log(L"window worker: thread startup failed (%hs)", e.what());
            }
        } else if (state_ == State::Running && !wanted_) {
            if (!PostMessageW(control_, kWorkerStop, 0, 0))
                Log(L"window worker: stop failed (%lu)", GetLastError());
            else state_ = State::Stopping;
        } else if (state_ == State::Running && pending_) {
            Update* update = pending_.release();
            if (!PostMessageW(control_, update_, 0, (LPARAM)update)) {
                pending_.reset(update);
                Log(L"window worker: update failed (%lu)", GetLastError());
            }
        }
    }
};
