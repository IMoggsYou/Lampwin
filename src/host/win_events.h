// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <functional>
#include "host/activation.h"

// Out-of-context WinEvents (no injection; delivered to the host's main thread):
//  - a destroyed window drops its cached snapshot and learned icon position,
//  - taskbar-relevant windows appearing / disappearing mark the taskbar list stale.
class WinEvents {
public:
    struct Callbacks {
        std::function<void(HWND)> destroyed;
        std::function<void()> taskbarChanged;
        std::function<void()> foreground;
    };
    bool Start(Callbacks cb);
    void Stop();
    void Reset();
    Activation Consume();

private:
    static void CALLBACK Proc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD);
    HWINEVENTHOOK hook_ = nullptr;
    HWINEVENTHOOK foreground_ = nullptr, minimize_ = nullptr, reorder_ = nullptr;
};
