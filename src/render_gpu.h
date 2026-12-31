#pragma once
#include "render.h"
#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <vector>

namespace spin::detail {
using Microsoft::WRL::ComPtr;

struct Card {
    ComPtr<ID3D11ShaderResourceView> view;
    HWND owner{};
    wchar_t title[256]{};
    int width{}, height{};

    HRESULT prepare(ID3D11Device* device, HWND window, float aspect);
};

struct Parameters;

// One immediate context and one set of upload buffers per rendering thread.
// Capture callbacks only post a message. All draws, including mirrors, are serial.
struct Pipeline {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIFactory2> factory;
    ComPtr<IDCompositionDevice> composition;

    HRESULT init();
    HRESULT draw(ID3D11RenderTargetView* output, ID3D11Texture2D* source,
                 const Plane& plane, Bounds viewport, Paint paint, Card& card);

private:
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices, constants;
    ComPtr<ID3D11SamplerState> sampler,anisotropic;
    ComPtr<ID3D11RasterizerState> raster;
    std::vector<Vertex> points;
    UINT vertexBytes{};

    HRESULT upload(const Parameters& paint);
};
} // namespace spin::detail
