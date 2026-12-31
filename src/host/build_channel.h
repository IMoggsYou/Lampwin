// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include "common/names.h"

namespace channel {

#ifdef MACWIN_DEV_NAMES
inline constexpr bool development = true;
#else
inline constexpr bool development = false;
#endif

enum class Start { Launch, Reuse, Switch, Ignore };

inline Start Decide(bool ours, bool peer, bool background) {
    if (ours) return background ? Start::Ignore : Start::Reuse;
    if (peer) return background ? Start::Ignore : Start::Switch;
    return Start::Launch;
}

// Never signal a recycled HWND. The caller owns the wait handle (a process
// or the instance mutex) and must keep it open until the wait completes.
inline int RequestStop(HWND window, DWORD pid, UINT message, HANDLE finished, bool mutex, DWORD timeout) {
    DWORD current = 0;
    if (!message || !GetWindowThreadProcessId(window, &current) || current != pid ||
        !PostMessageW(window, message, 0, 0) || !finished) return 1;
    const DWORD result = WaitForSingleObject(finished, timeout);
    if (result == WAIT_OBJECT_0 || (mutex && result == WAIT_ABANDONED)) {
        if (mutex) ReleaseMutex(finished);
        return 0;
    }
    return result == WAIT_TIMEOUT ? 2 : 1;
}

// Keep the original release mutex alive in both channels. That also excludes
// older binaries which know nothing about development builds. A dev host
// additionally owns its historical mutex for --quit and older dev tools.
class DesktopOwner {
public:
    DesktopOwner() = default;
    DesktopOwner(const DesktopOwner&) = delete;
    DesktopOwner& operator=(const DesktopOwner&) = delete;
    ~DesktopOwner() {
        Drop(desktop_);
        Drop(channel_);
    }

    bool Take(const wchar_t* name = MACWIN_DESKTOP_OWNER,
              const wchar_t* extra = development ? MACWIN_SINGLE_INSTANCE : nullptr) {
        if (desktop_) return false;
        desktop_ = Claim(name);
        if (!desktop_) return false;
        if (extra && !(channel_ = Claim(extra))) {
            Drop(desktop_);
            return false;
        }
        return true;
    }

private:
    static HANDLE Claim(const wchar_t* name) {
        HANDLE h = CreateMutexW(nullptr, TRUE, name);
        if (h && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(h);
            return nullptr;
        }
        return h;
    }
    static void Drop(HANDLE& h) {
        if (!h) return;
        ReleaseMutex(h);
        CloseHandle(h);
        h = nullptr;
    }
    HANDLE desktop_ = nullptr;
    HANDLE channel_ = nullptr;
};

}  // namespace channel
