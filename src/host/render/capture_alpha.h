// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include <windows.h>

namespace mw {

// PrintWindow can return BGRX for an ordinary GDI surface. A transparent
// premultiplied pixel is black. Its frequency is never evidence of missing alpha.
// Check every pixel until we have enough evidence, including narrow gradients.
inline bool MissingGdiAlpha(const DWORD* pixels, int stride, const RECT& crop, bool composited) {
    if (composited) return false;
    bool color = false;
    for (int y = crop.top; y < crop.bottom; ++y) {
        const DWORD* row = pixels + (size_t)y * stride;
        for (int x = crop.left; x < crop.right; ++x) {
            if (row[x] >> 24) return false;
            color |= row[x] != 0;
        }
    }
    return color;
}

}  // namespace mw
