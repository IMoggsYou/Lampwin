// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include "host/render/genie_effect.h"

// Only the first request can wait for UI Automation. A reversal can need
// that request's texture, so submit it first with the known fallback. Late
// replies can never claim a replacement window's request or revive a job.
template<class Job>
class PendingLookup {
public:
    uint64_t Begin(HWND hwnd, Job* job, DockTarget fallback) {
        std::lock_guard guard(lock_);
        const uint64_t ticket = ++sequence_;
        if (!waiting_.emplace(hwnd, Entry{ticket, job, fallback}).second) return 0;
        return ticket;
    }

    template<class Finish>
    bool Take(HWND hwnd, uint64_t ticket, Finish finish) {
        std::lock_guard guard(lock_);
        auto it = waiting_.find(hwnd);
        if (it == waiting_.end() || (ticket && it->second.ticket != ticket)) return false;
        const Entry entry = it->second;
        waiting_.erase(it);
        // Keep submission ordered even if the locator and IPC finish together.
        // The callback only queues work or releases the waiters. It never waits for UIA.
        finish(entry.job, entry.fallback);
        return true;
    }

private:
    struct Entry { uint64_t ticket; Job* job; DockTarget fallback; };
    std::mutex lock_;
    uint64_t sequence_ = 0;
    std::unordered_map<HWND, Entry> waiting_;
};
