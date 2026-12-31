// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
// Portions ported from the Windhawk mod "MacOS Minimize Animation" (MIT, Abdullah Masood
// and Potassiumuncher); see THIRD_PARTY_NOTICES.md.

// A single sheet bends into the dock. The window and its soft shadow use
// the same mapping, with extra rows outside the source for shadow falloff.

cbuffer GenieCB : register(b0)
{
    float4 gWin;      // window rect: x, y, width, height (screen px)
    float4 gIcon;     // modern: dock centre x, y, width, 1 for a vertical taskbar
                      // classic: dock x, dock y, neck width, 1 = dock above the window
                      // scale: the rect the window ends in
                      // shatter: columns, rows, seed (the cracks differ every time),
                      // 1 = fragments (a few big pieces, each its own way)
    float4 gCanvas;   // ghost canvas: left, top, width, height (screen px)
    float4 gParams;   // x = progress t, y = corner radius (snapshot px), z = tiles per side,
                      // w = global opacity
    float4 gTex;      // snapshot width, height (px), corner extent (px), corner exponent
    float4 gShadow;   // x = how far the grid reaches past the window (snapshot px; 0 for
                      // the window itself), y, z = broad shadow sigma, offset (snapshot px)
    float4 gShadow2;  // x, y = contact shadow sigma, offset (snapshot px), z, w = opacities
    float4 gEffect;   // modern: tail, lead, bend, reach. Shatter: impact uv.
};

cbuffer PrepCB : register(b1)
{
    int4 gPrep;       // x, y = crop offset in the raw capture (px), z = force opaque alpha
};

Texture2D gSnapshot : register(t0);
Texture2D<float4> gRaw : register(t0);
SamplerState gSampler : register(s0);

static const float PI = 3.14159265;
static const float CLASSIC_SPREAD = 0.65;   // rows nearest the dock lead the morph

struct GenieVSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float4 grad : TEXCOORD1;   // uv per screen px: xy along x, zw along y (UvPerPixel)
};

// No vertex buffer: the (tiles+1)^2 grid vertices are derived from SV_VertexID. The
// shadow pass stretches the grid gShadow.x px past every edge of the window.
float2 GridUV(uint id)
{
    uint tiles = (uint)gParams.z;
    float2 g = float2(id % (tiles + 1), id / (tiles + 1)) / gParams.z;
    float2 margin = gShadow.x / gTex.xy;
    return g * (1.0 + 2.0 * margin) - margin;
}

// How far uv moves per screen pixel at a vertex, from the warp's own derivatives (finite
// differences, `s` warped from uv, `su` / `sv` from uv + h along u / v). The pixel shader
// samples with these instead of ddx / ddy: those are constant per triangle, and the two
// triangles of a bent tile then pick different mip levels, so thin lines (a scrollbar, a
// border) came out dashed. Interpolated from the vertices they change smoothly.
float4 UvPerPixel(float2 s, float2 su, float2 sv, float h)
{
    float2 du = (su - s) / h;   // screen px per unit of u
    float2 dv = (sv - s) / h;   // screen px per unit of v
    float det = du.x * dv.y - du.y * dv.x;
    det = (det < 0.0 ? -1.0 : 1.0) * max(abs(det), 1e-6);   // a collapsed row: top mip
    // The inverse Jacobian's columns: d(uv)/dx and d(uv)/dy.
    return float4(dv.y, -du.y, -dv.x, du.x) / det;
}

static const float GRAD_STEP = 0.002;   // uv; a few screen px on any window

GenieVSOut Output(float2 s, float2 su, float2 sv, float2 uv)
{
    float2 c = (s - gCanvas.xy) / gCanvas.zw;
    GenieVSOut o;
    o.pos = float4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0);
    o.uv = uv;
    o.grad = UvPerPixel(s, su, sv, GRAD_STEP);
    return o;
}

GenieVSOut GenieVS(uint id : SV_VertexID)
{
    float2 uv = GridUV(id);
    // Work in dock coordinates. The far edge carries the window while the
    // near edge reaches for the icon. Mirroring the row keeps the UVs upright.
    bool side = gIcon.w > 0.5;
    float2 grid = side ? uv.yx : uv;
    float4 win = side ? gWin.yxwz : gWin;
    float2 dock = side ? gIcon.yx : gIcon.xy;
    float2 source = win.xy + grid * win.zw;
    bool above = dock.y < win.y + win.w * 0.5;
    float row = saturate(above ? 1.0 - grid.y : grid.y);
    float q = row + gEffect.z * row * (1.0 - row);
    float fold = gEffect.x + gEffect.y * q * q * q * (q * (6.0 * q - 15.0) + 10.0);
    float mouth = dock.x + (grid.x - 0.5) * gIcon.z;
    float2 warped = float2(lerp(source.x, mouth, fold), lerp(source.y, dock.y, gEffect.x) + row * gEffect.w);

    // Invert the triangular Jacobian analytically. Differencing positions in
    // screen pixels loses precision near the narrow end on large desktops.
    float edge = q * (1.0 - q);
    float slope = gEffect.y * 30.0 * edge * edge * (1.0 + gEffect.z * (1.0 - 2.0 * row));
    float shear = (mouth - source.x) * (above ? -slope : slope);
    float invW = rcp(max(0.001, lerp(win.z, gIcon.z, fold)));
    float invH = rcp(max(0.001, win.w * (1.0 - gEffect.x) + abs(gEffect.w)));
    float4 grad = float4(invW, 0.0, -shear * invW * invH, invH);
    float2 c = ((side ? warped.yx : warped) - gCanvas.xy) / gCanvas.zw;
    GenieVSOut o;
    o.pos = float4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0);
    o.uv = uv;
    o.grad = side ? grad.wzyx : grad;
    return o;
}

// Scale: the window shrinks into its end rect (gIcon). The size leads and both settle
// together (ScaleVertex in genie_effect.cpp).
float2 ScaleVertex(float2 uv)
{
    float t = gParams.x;
    float size = 1.0 - (1.0 - t) * (1.0 - t);
    float pos = t * t * (3.0 - 2.0 * t);
    float2 from = gWin.xy + gWin.zw * 0.5;
    float2 to = gIcon.xy + gIcon.zw * 0.5;
    float2 dim = gWin.zw + (gIcon.zw - gWin.zw) * size;
    return from + (to - from) * pos + (uv - 0.5) * dim;
}

GenieVSOut ScaleVS(uint id : SV_VertexID)
{
    float2 uv = GridUV(id);
    return Output(ScaleVertex(uv), ScaleVertex(uv + float2(GRAD_STEP, 0.0)),
                  ScaleVertex(uv + float2(0.0, GRAD_STEP)), uv);
}

float ClassicMorph(float v, float tt)
{
    float m = saturate(tt * (1.0 + CLASSIC_SPREAD) - (1.0 - v) * CLASSIC_SPREAD);
    return m * m * (3.0 - 2.0 * m);
}

// Classic: every source row slides towards the dock edge and narrows to the neck.
float2 ClassicVertex(float2 uv)
{
    float e = ClassicMorph(gIcon.w > 0.5 ? 1.0 - uv.y : uv.y, gParams.x);
    float idY = gWin.y + gWin.w * uv.y;
    float y = idY + (gIcon.y - idY) * e;
    float width = gWin.z + (gIcon.z - gWin.z) * e;
    float cx0 = gWin.x + gWin.z * 0.5;
    float cx = cx0 + (gIcon.x - cx0) * e;
    return float2(cx + (uv.x - 0.5) * width, y);
}

GenieVSOut ClassicVS(uint id : SV_VertexID)
{
    float2 uv = GridUV(id);
    return Output(ClassicVertex(uv), ClassicVertex(uv + float2(GRAD_STEP, 0.0)),
                  ClassicVertex(uv + float2(0.0, GRAD_STEP)), uv);
}

// Signed distance (snapshot px, < 0 inside) to the window's shape: a superellipse
// |x|^n + |y|^n = 1 spanning gTex.z px from each corner (see common/corner_shape.h).
// n = 2 is Windows 11's circular corner; larger n gives the smoothed macOS squircle.
float WindowDistance(float2 uv, out float2 normal)
{
    float2 halfSize = gTex.xy * 0.5;
    float2 offset = uv * gTex.xy - halfSize;
    float2 qe = abs(offset) - halfSize;   // <= 0 inside the window
    float p = gTex.z;
    float2 k = max(qe + p, 0.0);                           // depth into a corner box
    if (p > 0.0 && k.x > 0.0 && k.y > 0.0)
    {
        // Distance to the curve, to first order: (m - 1) / |grad m|, m = ||k / p||_n.
        float n = gTex.w;
        float2 kn = k / p;
        float2 kp = pow(kn, n);
        float m = pow(kp.x + kp.y, 1.0 / n);
        float2 grad = (kp / max(kn, 1e-6)) / max(pow(m, n - 1.0), 1e-6);
        float norm = max(length(grad), 1e-3);
        normal = sign(offset) * grad / norm;
        return (m - 1.0) * p / norm;
    }
    normal = qe.x > qe.y ? float2(sign(offset.x), 0.0) : float2(0.0, sign(offset.y));
    return max(qe.x, qe.y);
}

// Project the screen pixel onto the local edge normal. A compressed
// or sheared row should soften across the edge, never along it.
float EdgeCoverage(float d, float2 slope)
{
    float2 span = abs(slope);
    float a = max(max(span.x, span.y), 1e-5);
    float b = min(span.x, span.y);
    float reach = 0.5 * (a + b);
    if (d >= reach) return 0.0;
    if (d <= -reach) return 1.0;
    if (abs(d) <= 0.5 * (a - b)) return 0.5 - d / a;
    float tail = reach - abs(d);
    float area = tail * tail / max(2.0 * a * b, 1e-12);
    return d < 0.0 ? 1.0 - area : area;
}

float WarpedCoverage(GenieVSOut i)
{
    float2 normal;
    float d = WindowDistance(i.uv, normal);
    float2 n = normal * gTex.xy;
    return EdgeCoverage(d, float2(dot(n, i.grad.xy), dot(n, i.grad.zw)));
}

// Premultiplied snapshot (mipmapped, anisotropic) cut to the window's shape.
float4 WindowColor(float2 uv)
{
    float4 c = gSnapshot.Sample(gSampler, uv);
    if (gTex.z > 0.0)
    {
        float2 normal;
        float d = WindowDistance(uv, normal);
        c *= EdgeCoverage(d, float2(ddx(d), ddy(d)));
    }
    return c;
}

// WindowColor for the warped grid, with the vertices' smooth gradients (UvPerPixel).
float4 GeniePS(GenieVSOut i) : SV_Target
{
    float4 c = gSnapshot.SampleGrad(gSampler, i.uv, i.grad.xy, i.grad.zw);
    if (gTex.z > 0.0) c *= WarpedCoverage(i);
    return c * gParams.w;
}

// ---- Shatter and fragments (MacWin's own) ----------------------------------------------
// The window cracks along a jittered grid into triangular pieces of glass. The crack runs
// out from the impact (where the pointer was, else the middle): the cracks flash, then the
// pieces burst away from it, tumbling in 3D (in perspective, catching the light), falling
// in an arc and fading as they slow down. Shatter: many shards in four streams (left,
// right, up, down). Fragments: a few big pieces, each flying its own way. Opening runs it
// backwards (t from 1 to 0): the pieces fly together into the window. Mirrored in
// GenieMath.ShatterTriangle (settings-app), which draws the live preview.

uint ShatterHash(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// 0..1, the same for the same (item, salt) during one close.
float ShatterRand(uint item, uint salt)
{
    return (ShatterHash(item * 0x9E3779B1u + salt * 0x85EBCA77u + (uint)gIcon.z) & 0xFFFFFFu) / 16777216.0;
}

// Grid points stay in their own half-cell. A quad may be concave, but opposite
// edges cannot intersect. At least one diagonal must therefore be internal.
float2 ShatterPoint(uint2 p, uint2 n)
{
    uint id = p.y * (n.x + 1) + p.x;
    float2 j = float2(ShatterRand(id, 1), ShatterRand(id, 2)) - 0.5;
    if (p.x == 0 || p.x == n.x) j.x = 0.0;
    if (p.y == 0 || p.y == n.y) j.y = 0.0;
    return (float2(p) + j * 0.72) / float2(n);
}

float SignedArea(float2 a, float2 b, float2 c)
{
    float2 u = b - a, v = c - a;
    return u.x * v.y - u.y * v.x;
}

struct ShardVSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float4 look : TEXCOORD1;   // x = opacity, y = light, z = glint, w = crack glow
    float3 bary : TEXCOORD2;   // barycentric: 0 on the piece's edges
};

// v turned about the unit axis a by `angle` (Rodrigues' formula).
float3 Turn(float3 v, float3 a, float angle)
{
    float s = sin(angle), c = cos(angle);
    return v * c + cross(a, v) * s + a * dot(a, v) * (1.0 - c);
}

// Two triangles per grid cell, three vertices each, no vertex or index buffer.
ShardVSOut ShatterVS(uint id : SV_VertexID)
{
    uint2 n = uint2(gIcon.xy);
    uint tri = id / 3;
    uint corner = id % 3;
    uint cell = tri / 2;
    uint2 c = uint2(cell % n.x, cell / n.x);
    // The cell's corners: 0 top left, 1 top right, 2 bottom left, 3 bottom right; the
    // diagonal that splits it goes either way.
    float2 q[4] = {ShatterPoint(c, n), ShatterPoint(c + uint2(1, 0), n), ShatterPoint(c + uint2(0, 1), n),
                   ShatterPoint(c + uint2(1, 1), n)};
    float mainArea = min(SignedArea(q[0], q[1], q[3]), SignedArea(q[0], q[3], q[2]));
    float otherArea = min(SignedArea(q[0], q[1], q[2]), SignedArea(q[1], q[3], q[2]));
    bool flip = otherArea <= 0.0 || (mainArea > 0.0 && ShatterRand(cell, 3) > 0.5);
    uint3 k = (tri % 2 == 0) ? (flip ? uint3(0, 1, 3) : uint3(0, 1, 2))
                             : (flip ? uint3(0, 3, 2) : uint3(1, 3, 2));
    float2 a = q[k.x], b = q[k.y], d = q[k.z];
    float2 uv = corner == 0 ? a : (corner == 1 ? b : d);
    float2 centre = (a + b + d) / 3.0;

    float2 impact = gEffect.xy;
    float2 rel = (centre - impact) * gWin.zw;                     // px from where it broke
    float2 far = max(impact, 1.0 - impact) * gWin.zw;             // to the farthest corner
    float reach = saturate(length(rel) / max(length(far), 1.0));  // 0 impact .. 1 far corner
    bool big = gIcon.w > 0.5;
    // Away from the impact. Shatter: pulled most of the way towards the nearest of left,
    // right, up and down - four streams of shards. Fragments: every piece its own way.
    float angle = atan2(rel.y, rel.x);
    float axis = round(angle / (PI * 0.5)) * (PI * 0.5);
    angle = big ? angle + (ShatterRand(tri, 4) - 0.5) * 1.1
                : lerp(angle, axis, 0.7) + (ShatterRand(tri, 4) - 0.5) * 0.35;
    float2 dir = float2(cos(angle), sin(angle));

    // The crack runs out from the impact: the pieces there come loose first and, hit
    // hardest, fly farthest. Before that they only part a little (the cracks open).
    float delay = 0.04 + (big ? 0.1 : 0.13) * reach + 0.05 * ShatterRand(tri, 5);
    float t = gParams.x;
    float crack = smoothstep(0.0, delay, t);
    float u = saturate((t - delay) / (1.0 - delay));
    float move = 1.0 - pow(1.0 - u, 2.4);
    float diag = length(gWin.zw);
    float fly = ((big ? 0.24 : 0.17) + 0.12 * (1.0 - reach)) * (0.7 + 0.6 * ShatterRand(tri, 6));
    float dist = diag * (0.01 * crack + fly * move);

    // Tumbling in 3D about an axis of its own, mostly in the screen's plane (so pieces flip
    // over and show their edge); big pieces turn slower and keep more of their size.
    float3 ax = normalize(float3(ShatterRand(tri, 9) - 0.5, ShatterRand(tri, 10) - 0.5,
                                 0.35 * (ShatterRand(tri, 11) - 0.5)) + float3(0.0, 0.0, 1e-4));
    float tumble = (ShatterRand(tri, 7) * 2.0 - 1.0) * (0.02 * crack + (big ? 2.4 : 3.4) * move);
    float shrink = 1.0 - (big ? 0.15 : 0.3) * move;
    float3 v = Turn(float3((uv - centre) * gWin.zw * shrink, 0.0), ax, tumble);
    float3 normal = Turn(float3(0.0, 0.0, 1.0), ax, tumble);

    // In perspective, seen from in front of the window: some pieces come towards you,
    // others go away. Gravity bends every flight into an arc.
    float depth = (ShatterRand(tri, 12) * 2.0 - 1.0) * diag * (big ? 0.35 : 0.25) * move + v.z;
    float focal = 1.6 * diag;
    float persp = focal / max(focal - depth, focal * 0.3);
    float2 fall = float2(0.0, diag * (big ? 0.2 : 0.14) * u * u);
    float2 mid = gWin.xy + 0.5 * gWin.zw;
    float2 piece = gWin.xy + centre * gWin.zw + dir * dist + fall;
    float2 s = mid + (piece + v.xy - mid) * persp;

    // Light from the upper left: a piece turned towards it brightens, away from it darkens,
    // and it glints as it faces it. At rest the window looks exactly as it was.
    const float3 L = normalize(float3(-0.35, -0.55, 0.76));
    const float3 Hv = normalize(L + float3(0.0, 0.0, 1.0));
    float light = (0.7 + 0.3 * abs(dot(normal, L))) / (0.7 + 0.3 * L.z);
    float glint = pow(saturate(abs(dot(normal, Hv))), 48.0) * 0.5 * smoothstep(0.0, 0.25, u) * (1.0 - u);
    // The cracks flash as they open and fade as the pieces fly.
    float glow = crack * (1.0 - smoothstep(0.0, 0.4, u));

    float2 cpos = (s - gCanvas.xy) / gCanvas.zw;
    ShardVSOut o;
    o.pos = float4(cpos.x * 2.0 - 1.0, 1.0 - cpos.y * 2.0, 0.0, 1.0);
    o.uv = uv;
    o.look = float4(1.0 - smoothstep(0.3, 1.0, u), light, glint, glow);
    o.bary = corner == 0 ? float3(1, 0, 0) : (corner == 1 ? float3(0, 1, 0) : float3(0, 0, 1));
    return o;
}

float4 ShatterPS(ShardVSOut i) : SV_Target
{
    float4 c = WindowColor(i.uv);
    c.rgb *= i.look.y;
    // The piece's edges: a thin bright line with a soft halo inside it.
    float e = min(i.bary.x, min(i.bary.y, i.bary.z));
    float w = max(fwidth(e), 1e-5);
    float edge = max(1.0 - smoothstep(0.0, 1.6 * w, e), 0.35 * (1.0 - smoothstep(0.0, 6.0 * w, e)));
    c.rgb += float3(0.86, 0.93, 1.0) * c.a * (i.look.z + edge * i.look.w);
    c.rgb = min(c.rgb, c.aaa);   // still premultiplied
    return c * (i.look.x * gParams.w);
}

// Exact distance to a plain rounded rectangle around 0: the shadow's shape (blurred,
// the squircle's difference does not show).
float RoundRectDistance(float2 p, float2 halfSize, float r)
{
    float2 q = abs(p) - halfSize + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// erfc to ~1e-4 (Winitzki's approximation of erf).
float Erfc(float x)
{
    float x2 = x * x;
    float a = 0.147;
    float erfAbs = sqrt(1.0 - exp(-x2 * (1.27323954 + a * x2) / (1.0 + a * x2)));
    return 1.0 - sign(x) * erfAbs;
}

// The window's shadow (mw::WindowShadow, as the shade of a window cut to its corners
// draws it): a broad and a contact layer, nothing under the window itself.
float4 ShadowPS(GenieVSOut i) : SV_Target
{
    float2 halfSize = gTex.xy * 0.5;
    float2 p = i.uv * gTex.xy - halfSize;
    float r = min(gParams.y, min(halfSize.x, halfSize.y));
    float cover = WarpedCoverage(i);
    float s1 = gShadow2.z * 0.5 * Erfc(RoundRectDistance(p - float2(0.0, gShadow.z), halfSize, r) / (gShadow.y * 1.41421356));
    float s2 = gShadow2.w * 0.5 * Erfc(RoundRectDistance(p - float2(0.0, gShadow2.y), halfSize, r) / (gShadow2.x * 1.41421356));
    float a = (1.0 - (1.0 - s1) * (1.0 - s2)) * (1.0 - cover);
    return float4(0.0, 0.0, 0.0, a * gParams.w);
}

// One-off pass per snapshot: crop the raw capture to the extended frame and fix its
// alpha, then mipmaps are generated from the result.
float4 FullscreenVS(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float4 PrepPS(float4 pos : SV_Position) : SV_Target
{
    float4 c = gRaw.Load(int3(int2(pos.xy) + gPrep.xy, 0));
    // Only ordinary BGRX captures with no alpha channel need this repair.
    if (gPrep.z != 0 && c.a == 0.0) c.a = 1.0;
    // Keep the premultiplied invariant: PrintWindow leaves stray colour under alpha 0.
    c.rgb = min(c.rgb, c.aaa);
    return c;
}
