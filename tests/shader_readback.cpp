// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

// Synthetic textures only. WARP needs neither a window nor a physical display.
#include <windows.h>
#include <d3d11.h>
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

constexpr int width = 200, height = 100;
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
        auto vs = Shader("FullscreenVS.cso"), prep = Shader("PrepPS.cso"), edge = Shader("SwitchPS.cso");
        Check(device_->CreateVertexShader(vs.data(), vs.size(), nullptr, fullscreen_.put()));
        Check(device_->CreatePixelShader(prep.data(), prep.size(), nullptr, prep_.put()));
        Check(device_->CreatePixelShader(edge.data(), edge.size(), nullptr, edge_.put()));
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

    Pixels Highlight(const GenieConstants& constants) {
        return Draw(edge_.get(), 0, constants);
    }

    // At rest every transform must reproduce the original window. A single
    // tile is sufficient for an identity grid. Shards use their full mesh.
    Pixels Rest(const Pixels& source, int style) {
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
        c.win[2] = c.tex[0] = c.canvas[2] = width;
        c.win[3] = c.tex[1] = c.canvas[3] = height;
        c.params[2] = c.params[3] = 1;
        c.icon[0] = width / 2;
        c.icon[1] = height + 12;
        c.icon[2] = 18;
        c.icon[3] = style == kGenieClassic ? 0 : 12;
        ComPtr<ID3D11Buffer> indices;
        if (pieces) {
            c.icon[0] = style == kGenieShatter ? 16 : 6;
            c.icon[1] = style == kGenieShatter ? 8 : 3;
            c.icon[2] = 73;
            c.icon[3] = style == kGenieFragments ? 1 : 0;
            c.pieces[0] = c.pieces[1] = 0.5f;
        } else {
            constexpr uint16_t grid[] = {0, 1, 2, 1, 3, 2};
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = sizeof(grid);
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data = {grid, 0, 0};
            Check(device_->CreateBuffer(&desc, &data, indices.put()));
            ctx_->IASetIndexBuffer(indices.get(), DXGI_FORMAT_R16_UINT, 0);
        }
        return Draw(color.get(), 0, c, transform.get(), pieces ? static_cast<UINT>(c.icon[0] * c.icon[1]) * 6 : 0);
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
                ID3D11VertexShader* transform = nullptr, UINT vertices = 3) {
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
        else ctx_->DrawIndexed(6, 0, 0);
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
    ComPtr<ID3D11PixelShader> prep_, edge_;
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
        const auto pixels = surface.Rest(source, style);
        for (size_t i = 0; i < pixels.size(); ++i) {
            if (source[i] != pixels[i]) {
                std::printf("Style %d at pixel %zu expected %08lx, got %08lx\n", style, i, source[i], pixels[i]);
                throw std::runtime_error("Animation changed an unwarped window");
            }
        }
    }
}

void VerifyHighlight(Surface& surface) {
    for (int scale = 100; scale <= 200; scale += 25) {
        for (int style = -1; style <= 5; ++style) {
            for (float strength : {0.f, 1.f}) {
                GenieConstants c = {};
                c.win[0] = 1;
                c.win[1] = 0.5f;
                c.win[3] = strength;
                c.params[0] = 0.5f;
                c.params[1] = scale * 0.01f;
                c.params[2] = static_cast<float>(style);
                c.tex[0] = width;
                c.tex[1] = height;
                mw::CornerShape(12 * c.params[1], 0.6f, width, height, c.tex + 2, c.tex + 3);
                const auto pixels = surface.Highlight(c);
                if (pixels[0] || pixels[width * height / 2 + width / 2] ||
                    (strength > 0 && !(pixels[width / 2] >> 24)))
                    throw std::runtime_error("Expected a clear corner, clear centre and visible inner rim");
                for (DWORD pixel : pixels) {
                    const DWORD alpha = pixel >> 24;
                    if ((!strength && pixel) || ((pixel >> 16) & 255) != alpha ||
                        ((pixel >> 8) & 255) > alpha || (pixel & 255))
                        throw std::runtime_error("Invalid premultiplied edge colour");
                }
            }
        }
    }
}

}  // namespace

int main() {
    try {
        Surface surface;
        VerifyCrop(surface);
        VerifyHighlight(surface);
        VerifyRest(surface);
        std::puts("WARP: 12 crop/alpha and 70 switch cases passed at five scale factors.");
        std::puts("WARP: six animation styles reproduced the source at rest.");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
