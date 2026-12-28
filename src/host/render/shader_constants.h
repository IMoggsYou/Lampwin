// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once

// Keep the constant buffers shared with the offscreen readback test.
struct alignas(16) GenieConstants {
    float win[4];
    float icon[4];
    float canvas[4];
    float params[4];
    float tex[4];
    float shadow[4];
    float shadow2[4];
    float pieces[4];   // shatter / fragments: impact u, v
};

struct alignas(16) PrepConstants {
    int prep[4];
};

static_assert(sizeof(GenieConstants) == 128 && sizeof(PrepConstants) == 16);
