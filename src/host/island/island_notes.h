// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <algorithm>
#include <deque>

namespace island {

enum class View {
    None,
    Music,
    Call,
    Mirroring,
    Charging,
    LowBattery,
    Silent,
    Sound,
    AirplaneOn,
    AirplaneOff,
    MobileData,
    Output,   // another sound output (headphones connected)
};

// Activities (music, microphone, mirroring) stay live in the host. A short
// notification owns only its slot, never a copy of the previous activity.
class Notes {
public:
    void Push(View view, ULONGLONG duration, ULONGLONG now) {
        const auto group = Group(view);
        if (!group || !duration) return;
        RemoveExpired(now);
        if (group == Group(current_.view)) {
            current_ = {view, now + duration, duration};
            return;
        }
        auto it = std::find_if(waiting_.begin(), waiting_.end(), [group](const Item& i) {
            return Group(i.view) == group;
        });
        Item fresh{view, now + 2 * duration, duration};
        if (it != waiting_.end()) *it = fresh;
        else waiting_.push_back(fresh);
        if (view == View::LowBattery && current_.view != View::None) {
            if (current_.until > now) waiting_.push_front(current_);
            current_ = {};
        }
    }

    View Next(ULONGLONG now, bool hover) {
        RemoveExpired(now);
        if (current_.until <= now && !hover) current_ = {};
        if (current_.view == View::None && !waiting_.empty()) {
            auto it = std::find_if(waiting_.begin(), waiting_.end(), [](const Item& i) {
                return i.view == View::LowBattery;
            });
            if (it == waiting_.end()) it = waiting_.begin();
            current_ = *it;
            waiting_.erase(it);
            current_.until = std::min(current_.until, now + current_.duration);
        }
        return current_.view;
    }
    void Dismiss() { current_ = {}; }

    template<class Allowed>
    void Filter(Allowed allowed) {
        if (!allowed(current_.view)) Dismiss();
        std::erase_if(waiting_, [&](const Item& item) { return !allowed(item.view); });
    }

private:
    struct Item { View view = View::None; ULONGLONG until = 0, duration = 0; };
    Item current_;
    std::deque<Item> waiting_;   // one entry at most per source
    static int Group(View v) {
        switch (v) {
            case View::LowBattery: case View::Charging: return 1;
            case View::AirplaneOn: case View::AirplaneOff: return 2;
            case View::Silent: case View::Sound: return 3;
            case View::Output: return 4;
            case View::MobileData: return 5;
            default: return 0;
        }
    }
    void RemoveExpired(ULONGLONG now) {
        std::erase_if(waiting_, [now](const Item& i) { return i.until <= now; });
    }
};

}  // namespace island
