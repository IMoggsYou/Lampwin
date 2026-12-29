// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>

// Only armed after device loss. Message traffic never resets the deadline.
class DeviceRetry {
public:
    void Lost(ULONGLONG now) { due_ = now; delay_ = 250; pending_ = true; }
    void Failed(ULONGLONG now) {
        due_ = now + delay_;
        delay_ = delay_ >= 15000 ? 30000 : delay_ * 2;
    }
    void Ready() { pending_ = false; }
    bool Pending() const { return pending_; }
    DWORD Timeout(ULONGLONG now) const {
        if (!pending_) return INFINITE;
        return now >= due_ ? 0 : (DWORD)(due_ - now);
    }

private:
    ULONGLONG due_ = 0;
    DWORD delay_ = 250;
    bool pending_ = false;
};
