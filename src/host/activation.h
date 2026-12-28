// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <cstdint>
#include <unordered_map>

struct WindowIdentity {
    HWND hwnd = nullptr;
    DWORD pid = 0, tid = 0;
    uint64_t generation = 0;
    bool operator==(const WindowIdentity&) const = default;
    bool Current() const {
        DWORD owner = 0;
        return hwnd && tid && GetWindowThreadProcessId(hwnd, &owner) == tid && owner == pid;
    }
};

struct Activation {
    WindowIdentity source, target;
    uint64_t sequence = 0;
    DWORD eventTime = 0;
};

// Only the host's WinEvent thread writes this model. A first foreground after a
// show or restore belongs to that lifecycle event, even when no effect is selected.
class ActivationTracker {
public:
    void Visible(HWND h, DWORD pid, DWORD tid, bool baseline = false) {
        const auto it = windows_.find(h);
        if (it == windows_.end() || it->second.id.pid != pid || it->second.id.tid != tid) {
            Forget(h);
            windows_.emplace(h, Entry{{h, pid, tid, ++generation_}, baseline});
        }
    }
    void Forget(HWND h) {
        windows_.erase(h);
        if (active_.hwnd == h) active_ = {};
        if (pending_.target.hwnd == h || pending_.source.hwnd == h) pending_ = {};
    }
    void Reset() {
        windows_.clear();
        pending_ = {};
        active_ = {};
    }
    bool Focus(HWND h, DWORD pid, DWORD tid, DWORD time) {
        Visible(h, pid, tid);
        Entry& e = windows_.at(h);
        if (active_ == e.id) return false;
        const auto previous = active_;
        active_ = e.id;
        pending_ = {previous, e.stable && previous.hwnd ? e.id : WindowIdentity{}, ++sequence_, time};
        e.stable = true;
        return true;
    }
    const Activation& Pending() const { return pending_; }
    bool CanReconcile(HWND h, DWORD pid, DWORD tid) const {
        const auto it = windows_.find(h);
        if (it == windows_.end() || !it->second.stable) return false;
        const auto& id = it->second.id;
        return id.pid == pid && id.tid == tid && id != active_;
    }
    Activation Consume() {
        Activation result = pending_;
        pending_ = {};
        return result;
    }

private:
    struct Entry { WindowIdentity id; bool stable = false; };
    std::unordered_map<HWND, Entry> windows_;
    WindowIdentity active_;
    Activation pending_;
    uint64_t generation_ = 0, sequence_ = 0;
};
