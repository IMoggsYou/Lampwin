// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

#pragma once
#include "host/render/genie_effect.h"

// Keep the constant buffers shared with the offscreen readback test.
struct alignas(16) GenieConstants {
    float win[4];
    float icon[4];
    float canvas[4];
    float params[4];
    float tex[4];
    float shadow[4];
    float shadow2[4];
    float effect[4];   // Modern: LampFrame. Shatter / fragments: impact u, v.

    void SetGeometry(const GenieParams& g, float t, int tiles) {
        win[0] = g.win.x;
        win[1] = g.win.y;
        win[2] = g.win.width;
        win[3] = g.win.height;
        icon[0] = g.icon.x;
        icon[1] = g.icon.y;
        icon[2] = g.icon.width;
        icon[3] = g.icon.height;
        canvas[0] = (float)g.canvasLeft;
        canvas[1] = (float)g.canvasTop;
        canvas[2] = (float)g.canvasWidth;
        canvas[3] = (float)g.canvasHeight;
        params[0] = t;
        params[2] = (float)tiles;
        params[3] = GenieFade(g, t);
        if (g.style == kGenieModern) {
            const LampFrame f = LampFrame::At(g.win, g.icon, t);
            effect[0] = f.tail;
            effect[1] = f.lead;
            effect[2] = f.bend;
            effect[3] = f.reach;
        } else if (IsShatterStyle(g.style)) {
            effect[0] = g.impactU;
            effect[1] = g.impactV;
        }
    }
};

struct alignas(16) PrepConstants {
    int prep[4];
};

static_assert(sizeof(GenieConstants) == 128 && sizeof(PrepConstants) == 16);
