// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Synthetic textures only. WARP needs neither a window nor a physical display.
#include <windows.h>
#include <d3d11.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>
#include "common/corner_shape.h"
#include "host/com.h"
#include "host/render/capture_alpha.h"
#include "host/render/genie_effect.h"
#include "host/render/shader_constants.h"

namespace {

constexpr int width = 200, height = 100, motionTiles = 32;
using Pixels = std::vector<DWORD>;

void Check(HRESULT hr) {
    if (FAILED(hr)) {
        std::printf("D3D11 failure 0x%08lx\n", static_cast<DWORD>(hr));
        throw std::runtime_error("Offscreen rendering failed");
    }
}

std::vector<char> Shader(const char* name) {
    std::ifstream input(name, std::ios::binary);
    if (!input) throw std::runtime_error(name);
    return {std::istreambuf_iterator<char>(input), {}};
}

class Surface {
public:
    Surface() {
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                nullptr, 0, D3D11_SDK_VERSION, device_.put(), nullptr, ctx_.put()));
        auto vs = Shader("FullscreenVS.cso"), prep = Shader("PrepPS.cso");
        Check(device_->CreateVertexShader(vs.data(), vs.size(), nullptr, fullscreen_.put()));
        Check(device_->CreatePixelShader(prep.data(), prep.size(), nullptr, prep_.put()));
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        Check(device_->CreateTexture2D(&desc, nullptr, target_.put()));
        Check(device_->CreateRenderTargetView(target_.get(), nullptr, view_.put()));
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(device_->CreateTexture2D(&desc, nullptr, staging_.put()));
        D3D11_VIEWPORT viewport = {0, 0, width, height, 0, 1};
        ctx_->RSSetViewports(1, &viewport);
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx_->VSSetShader(fullscreen_.get(), nullptr, 0);
    }

    Pixels Crop(const Pixels& raw, int stride, const PrepConstants& constants) {
        BindSource(raw, stride);
        return Draw(prep_.get(), 1, constants);
    }

    // At rest every transform must reproduce the original window. A single
    // tile is sufficient for an identity grid. Shards use their full mesh.
    Pixels Render(const Pixels& source, const GenieParams& g, float t = 0, int tiles = 1,
                  float radius = 0, float smoothing = 0) {
        const int style = g.style;
        BindSource(source, width);
        const bool pieces = IsShatterStyle(style);
        const char* vertex = pieces ? "ShatterVS.cso" : style == kGenieModern ? "GenieVS.cso" :
                             style == kGenieClassic ? "ClassicVS.cso" : "ScaleVS.cso";
        const auto vs = Shader(vertex), ps = Shader(pieces ? "ShatterPS.cso" : "GeniePS.cso");
        ComPtr<ID3D11VertexShader> transform;
        ComPtr<ID3D11PixelShader> color;
        Check(device_->CreateVertexShader(vs.data(), vs.size(), nullptr, transform.put()));
        Check(device_->CreatePixelShader(ps.data(), ps.size(), nullptr, color.put()));
        D3D11_SAMPLER_DESC sampling = {};
        sampling.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampling.AddressU = sampling.AddressV = sampling.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampling.ComparisonFunc = D3D11_COMPARISON_NEVER;
        ComPtr<ID3D11SamplerState> sampler;
        Check(device_->CreateSamplerState(&sampling, sampler.put()));
        ctx_->PSSetSamplers(0, 1, sampler.addr());
        GenieConstants c = {};
        c.SetGeometry(g, t, tiles);
        c.tex[0] = width;
        c.tex[1] = height;
        c.params[1] = radius;
        mw::CornerShape(radius, smoothing, width, height, &c.tex[2], &c.tex[3]);
        ComPtr<ID3D11Buffer> indices;
        if (!pieces) {
            std::vector<uint16_t> grid;
            for (int y = 0; y < tiles; ++y) {
                for (int x = 0; x < tiles; ++x) {
                    const int a = y * (tiles + 1) + x, b = a + tiles + 1;
                    for (int index : {a, a + 1, b, a + 1, b + 1, b}) grid.push_back((uint16_t)index);
                }
            }
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = (UINT)(grid.size() * sizeof(uint16_t));
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data = {grid.data(), 0, 0};
            Check(device_->CreateBuffer(&desc, &data, indices.put()));
            ctx_->IASetIndexBuffer(indices.get(), DXGI_FORMAT_R16_UINT, 0);
        }
        const UINT vertices = pieces ? static_cast<UINT>(c.icon[0] * c.icon[1]) * 6 : 0;
        return Draw(color.get(), 0, c, transform.get(), vertices, 6 * tiles * tiles);
    }

private:
    void BindSource(const Pixels& raw, int stride) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = stride;
        desc.Height = static_cast<UINT>(raw.size() / stride);
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA data = {raw.data(), static_cast<UINT>(stride * sizeof(DWORD)), 0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> source;
        Check(device_->CreateTexture2D(&desc, &data, texture.put()));
        Check(device_->CreateShaderResourceView(texture.get(), nullptr, source.put()));
        ctx_->PSSetShaderResources(0, 1, source.addr());
    }

    template<class T>
    Pixels Draw(ID3D11PixelShader* shader, UINT slot, const T& constants,
                ID3D11VertexShader* transform = nullptr, UINT vertices = 3, UINT indexCount = 0) {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = sizeof(T);
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA init = {&constants, 0, 0};
        ComPtr<ID3D11Buffer> buffer;
        Check(device_->CreateBuffer(&desc, &init, buffer.put()));
        ctx_->VSSetShader(transform ? transform : fullscreen_.get(), nullptr, 0);
        if (transform) ctx_->VSSetConstantBuffers(0, 1, buffer.addr());
        ctx_->PSSetShader(shader, nullptr, 0);
        ctx_->PSSetConstantBuffers(slot, 1, buffer.addr());
        ctx_->OMSetRenderTargets(1, view_.addr(), nullptr);
        const float sentinel[] = {1, 0, 1, 1};
        ctx_->ClearRenderTargetView(view_.get(), sentinel);
        if (vertices) ctx_->Draw(vertices, 0);
        else ctx_->DrawIndexed(indexCount, 0, 0);
        ctx_->OMSetRenderTargets(0, nullptr, nullptr);
        ctx_->CopyResource(staging_.get(), target_.get());
        Pixels result(width * height);
        D3D11_MAPPED_SUBRESOURCE map;
        Check(ctx_->Map(staging_.get(), 0, D3D11_MAP_READ, 0, &map));
        for (int y = 0; y < height; ++y)
            memcpy(&result[y * width], static_cast<const BYTE*>(map.pData) + y * map.RowPitch, width * sizeof(DWORD));
        ctx_->Unmap(staging_.get(), 0);
        return result;
    }

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> ctx_;
    ComPtr<ID3D11Texture2D> target_, staging_;
    ComPtr<ID3D11RenderTargetView> view_;
    ComPtr<ID3D11VertexShader> fullscreen_;
    ComPtr<ID3D11PixelShader> prep_;
};

void VerifyCrop(Surface& surface) {
    constexpr RECT crop{3, 2, width + 3, height + 2};
    constexpr int stride = width + 9;
    for (int transparent : {0, 49, 50, 51, 90, 100}) {
        for (bool composited : {false, true}) {
            Pixels raw(stride * (height + 5), 0xffff00ff), expected(width * height);
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    const bool zero = (x + y) % 100 < transparent;
                    // Include stray colour under zero alpha and a narrow translucent gradient.
                    const DWORD alpha = 1 + (x * 3 + y) % 255;
                    const DWORD color = (alpha << 24) | ((alpha / 2) << 16) | alpha;
                    raw[(y + crop.top) * stride + x + crop.left] = zero ? 0x00102030 : color;
                    expected[y * width + x] = !zero ? color : (!composited && transparent == 100 ? 0xff102030 : 0);
                }
            }
            const bool opaque = mw::MissingGdiAlpha(raw.data(), stride, crop, composited);
            if (surface.Crop(raw, stride, {{crop.left, crop.top, opaque, 0}}) != expected) {
                std::printf("PrepPS mismatch with %d%% zero alpha, composited=%d\n", transparent, composited);
                throw std::runtime_error("Unexpected crop or alpha repair");
            }
        }
    }
}

void VerifyRest(Surface& surface) {
    Pixels source(width * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if ((x + y) % 17) source[y * width + x] = 0xe0000000U | (x << 16) | (y << 8) | ((x ^ y) % 224);
        }
    }
    for (int style : {kGenieModern, kGenieClassic, kGenieScale, kGenieZoom, kGenieShatter, kGenieFragments}) {
        GenieParams g = {};
        g.style = style;
        g.win = {0, 0, width, height};
        g.canvasWidth = width;
        g.canvasHeight = height;
        g.icon = {width / 2, height + 12, 18, 0};
        if (style == kGenieShatter) g.icon = {16, 8, 73, 0};
        if (style == kGenieFragments) g.icon = {6, 3, 73, 1};
        const auto pixels = surface.Render(source, g);
        for (size_t i = 0; i < pixels.size(); ++i) {
            if (source[i] != pixels[i]) {
                std::printf("Style %d at pixel %zu expected %08lx, got %08lx\n", style, i, source[i], pixels[i]);
                throw std::runtime_error("Animation changed an unwarped window");
            }
        }
    }
}

// Integrate the area inside the real superellipse by sampling 256 horizontal
// slices per pixel. This reference uses no distance approximation or GPU math.
void VerifyCornerCoverage(Surface& surface) {
    GenieParams g = {};
    g.style = kGenieModern;
    g.win = {0, 0, width, height};
    g.canvasWidth = width;
    g.canvasHeight = height;
    g.icon = {100, 120, 24, 0};
    const Pixels source(width * height, 0xffffffffU);
    double error = 0, worst = 0;
    int samples = 0;
    for (float radius : {4.0f, 8.0f, 15.0f, 19.0f, 30.0f, 40.0f}) {
        for (float smoothing : {0.0f, 0.5f, 1.0f}) {
            float p, n;
            mw::CornerShape(radius, smoothing, width, height, &p, &n);
            const auto frame = surface.Render(source, g, 0, 1, radius, smoothing);
            for (int y = 0; y < p; ++y) {
                double edges[256];
                for (int i = 0; i < 256; ++i) {
                    const double v = fmax(0.0, 1 - (y + (i + 0.5) / 256) / p);
                    edges[i] = p * (1 - pow(1 - pow(v, n), 1.0 / n));
                }
                for (int x = 0; x < p; ++x) {
                    double covered = 0;
                    for (double edge : edges) covered += fmin(1.0, fmax(0.0, x + 1 - edge));
                    const double expected = covered * 255 / 256;
                    for (int col : {x, width - x - 1}) {
                        for (int row : {y, height - y - 1}) {
                            const DWORD pixel = frame[row * width + col];
                            const DWORD alpha = pixel >> 24;
                            if (pixel != alpha * 0x01010101U)
                                throw std::runtime_error("Corner is not premultiplied");
                            const double delta = fabs(alpha - expected);
                            worst = fmax(worst, delta);
                            if (expected > 0 && expected < 255) {
                                error += delta;
                                ++samples;
                            }
                        }
                    }
                }
            }
        }
    }
    if (!samples) throw std::runtime_error("No partial coverage");
    std::printf("WARP: %d edge pixels, mean absolute alpha error %.3f/255, peak %.3f/255.\n",
                samples, error / samples, worst);
    if (error / samples > 2.0 || worst > 8.0) throw std::runtime_error("Inaccurate corner coverage");
}

// Compare each rasterized strip to the CPU projection. A translucent ramp
// along the direction of travel also catches flipped textures and bad fades.
void VerifyLamp(Surface& surface) {
    GenieParams g = {};
    g.style = kGenieModern;
    g.win = {42, 18, 110, 58};
    g.canvasWidth = width;
    g.canvasHeight = height;
    const Geometry docks[] = {{174, 95, 16, 0}, {24, 6, 16, 0}, {8, 78, 16, 1}, {192, 22, 16, 1}};
    for (const auto& dock : docks) {
        g.icon = dock;
        const bool side = dock.height > 0;
        const int along = side ? width : height, across = side ? height : width;
        Pixels source(width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                source[y * width + x] = 0xc0408000U | ((side ? x : y) * 180 / (along - 1));

        for (float t : {0.16f, 0.38f, 0.50f, 0.66f, 0.82f, 0.92f}) {
            const auto image = surface.Render(source, g, t, motionTiles);
            const float fade = GenieFade(g, t);
            struct Row { float lo, hi, pos; };
            Row rows[motionTiles + 1];
            for (int k = 0; k <= motionTiles; ++k) {
                const float v = (float)k / motionTiles;
                Row& r = rows[k];
                if (side) {
                    GenieVertex(g, v, 0, t, &r.pos, &r.lo);
                    GenieVertex(g, v, 1, t, &r.pos, &r.hi);
                } else {
                    GenieVertex(g, 0, v, t, &r.lo, &r.pos);
                    GenieVertex(g, 1, v, t, &r.hi, &r.pos);
                }
            }
            int checked = 0;
            for (int j = 0; j < along; ++j) {
                const float y = j + 0.5f;
                int k = 0;
                while (k + 1 < motionTiles && rows[k + 1].pos < y) ++k;
                const Row& a = rows[k];
                const Row& b = rows[k + 1];
                const float f = (y - a.pos) / (b.pos - a.pos);
                const float lo = a.lo + (b.lo - a.lo) * f;
                const float hi = a.hi + (b.hi - a.hi) * f;
                const float v = (k + f) / motionTiles;
                for (int i = 0; i < across; ++i) {
                    const float x = i + 0.5f;
                    const DWORD pixel = image[side ? i * width + j : j * width + i];
                    const bool out = y < rows[0].pos - 0.1f || y > rows[motionTiles].pos + 0.1f;
                    const bool in = y > rows[0].pos + 0.1f && y < rows[motionTiles].pos - 0.1f;
                    // Ignore subpixel differences at rasterized boundaries.
                    if (out || (in && (x < lo - 0.5f || x > hi + 0.5f))) {
                        if (pixel != 0xffff00ffU) throw std::runtime_error("Lamp escaped its outline");
                    } else if (in && x > lo + 0.5f && x < hi - 0.5f) {
                        ++checked;
                        if (fabsf((pixel >> 24) - 192 * fade) > 1 || fabsf((pixel & 255) - 180 * v * fade) > 3) {
                            std::printf("Dock %.0f,%.0f t=%.2f at %d,%d: %08lx\n", dock.x, dock.y, t, i, j, pixel);
                            throw std::runtime_error("Lamp coverage, alpha or orientation mismatch");
                        }
                    }
                }
            }
            if (!checked) throw std::runtime_error("No lamp interior was checked");
        }
    }
}

}  // namespace

int main() {
    try {
        Surface surface;
        VerifyCrop(surface);
        VerifyRest(surface);
        VerifyCornerCoverage(surface);
        VerifyLamp(surface);
        std::puts("WARP: modern genie matched the CPU in 24 frames across four dock directions.");
        std::puts("WARP: 12 crop and alpha cases passed.");
        std::puts("WARP: six animation styles reproduced the source at rest.");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
