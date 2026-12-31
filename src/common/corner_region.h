// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <new>
#include "common/corner_shape.h"

namespace mw {

// A frame that fills the visible bounds can still rely on a system material.
// Unrecognized surfaces must explicitly opt out of backdrops. A direct surface
// without a redirection bitmap also needs evidence that DWM does not draw its frame.
inline bool CanShapeFrame(bool known, bool resizable, bool owned, bool direct, bool nativeFrame, int backdrop) {
    if (backdrop != DWMSBT_NONE && backdrop != DWMSBT_AUTO) return false;
    if (known) return backdrop == DWMSBT_NONE || !direct || !nativeFrame;
    return resizable && !owned && backdrop == DWMSBT_NONE && (!direct || !nativeFrame);
}

// DWM can preserve a native title bar and materials, but can only approximate
// a custom radius. Prefer the smaller preset up to the midpoint between 4 and 8.
inline int NativeCorner(int radius) {
    return radius <= 0 ? DWMWCP_DONOTROUND : radius < 6 ? DWMWCP_ROUNDSMALL : DWMWCP_ROUND;
}

// A scanline is inside the curve when its pixel centre is inside. Build only
// the top bands, skip the straight section and mirror the bands in reverse
// order. Work depends on the corner extent, even on a very tall display.
struct CornerBands {
    float extent = 0, exponent = 2;

    CornerBands(int width, int height, int radius, int smoothing) {
        CornerShape((float)radius, (float)smoothing / 100.0f, (float)width, (float)height, &extent, &exponent);
    }

    int Capacity() const { return 2 * (int)ceilf(extent) + 1; }

    int Write(const RECT& frame, RECT* bands) const {
        const int half = (frame.bottom - frame.top) / 2;
        int y = 0, count = 0;
        for (; y < half && y + 0.5f < extent; ++y) {
            const float v = (extent - (y + 0.5f)) / extent;
            const float u = powf(1.0f - powf(v, exponent), 1.0f / exponent);
            const int d = (int)ceilf(extent * (1.0f - u) - 0.5f);
            if (d <= 0) break;
            if (count && bands[count - 1].left == frame.left + d) {
                ++bands[count - 1].bottom;
            } else {
                bands[count++] = {frame.left + d, frame.top + y, frame.right - d, frame.top + y + 1};
            }
        }
        const int topCount = count;
        if (frame.top + y < frame.bottom - y)
            bands[count++] = {frame.left, frame.top + y, frame.right, frame.bottom - y};
        for (int i = topCount - 1; i >= 0; --i) {
            const RECT& r = bands[i];
            bands[count++] = {r.left, frame.bottom - (r.bottom - frame.top),
                              r.right, frame.bottom - (r.top - frame.top)};
        }
        return count;
    }
};

// The corner as whole pixels: a pixel belongs to the window when its centre is inside
// the curve (mw::CornerShape). Rows with the same inset are merged into one rectangle.
inline HRGN MakeCornerRegion(const RECT& frame, int radius, int smoothing) {
    const CornerBands shape(frame.right - frame.left, frame.bottom - frame.top, radius, smoothing);
    const size_t bytes = sizeof(RGNDATAHEADER) + shape.Capacity() * sizeof(RECT);
    auto* data = (RGNDATA*)new (std::nothrow) unsigned char[bytes];
    if (!data) return nullptr;
    const DWORD count = shape.Write(frame, (RECT*)data->Buffer);
    data->rdh.dwSize = sizeof(RGNDATAHEADER);
    data->rdh.iType = RDH_RECTANGLES;
    data->rdh.nCount = count;
    data->rdh.nRgnSize = count * sizeof(RECT);
    data->rdh.rcBound = frame;
    HRGN result = count ? ExtCreateRegion(nullptr, sizeof(RGNDATAHEADER) + count * sizeof(RECT), data) : nullptr;
    delete[] (unsigned char*)data;
    return result;
}

}  // namespace mw
