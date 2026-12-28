// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Successful submissions, not scans of the display. Record only for --trace-animations.
struct PresentStats {
    std::vector<int64_t> intervals;
    int64_t previous = 0;
    unsigned overflow = 0;

    void Record(int64_t qpc) {
        if (previous && qpc >= previous) {
            if (intervals.size() < 4096) intervals.push_back(qpc - previous);
            else ++overflow;
        }
        previous = qpc;
    }

    void Sort() { std::sort(intervals.begin(), intervals.end()); }

    int64_t Percentile(unsigned p) const {
        if (intervals.empty() || !p || p > 100) return 0;
        return intervals[(intervals.size() * p + 99) / 100 - 1];
    }

    // Intervals longer than 1.5 compositor periods. VRR and mixed refresh rates
    // require a separate display trace before inferring any dropped frames.
    int LongIntervals(int64_t period) const {
        if (period <= 0) return -1;
        return (int)std::count_if(intervals.begin(), intervals.end(),
                                  [=](int64_t dt) { return dt > period + period / 2; });
    }
};
