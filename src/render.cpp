#include "render_gpu.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include "vs.h"
#include "ps.h"

namespace spin {
using Microsoft::WRL::ComPtr;

#define SPIN_CHECK(call) do { const HRESULT result = (call); if (FAILED(result)) return result; } while (false)

namespace detail {
// Give the drag room to grow, and don't shrink when crossing the same bucket
// in the other direction. Small cropped windows need only a small swap chain.
static UINT capacity(UINT requested, UINT current) {
    const UINT step = requested < 384 ? 64 : 128;
    if (current >= requested && current - requested < 2*step) return current;
    const UINT rounded = (requested + step/6 + step - 1) / step * step;
    return std::min(rounded, UINT(D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION));
}

// Same layout as PaintData in plane.hlsl.
struct Parameters {
    std::array<float,4> mapping, limits, selection;
    float width, height, depth, decorated;
    std::array<float,2> fit, pin;
    float opacity,mips,pad[2];
};
static_assert(sizeof(Parameters) == 96);

static Parameters parameters(const Paint& p, float w, float h) {
    const float dx = p.u1-p.u0, dy = p.v1-p.v0;
    const float xPad = 0.5f*std::min(std::abs(dx),1.f/w);
    const float yPad = 0.5f*std::min(std::abs(dy),1.f/h);
    return {
        {p.u0, p.v0, dx, dy},
        {std::min(p.u0,p.u1)+xPad, std::min(p.v0,p.v1)+yPad,
         std::max(p.u0,p.u1)-xPad, std::max(p.v0,p.v1)-yPad},
        p.selection, w, h, std::clamp(p.depth,0.f,1.f),
        (p.selection[2] > p.selection[0] || p.pin[1] > 0) ? 1.f : 0.f,
        {p.fit > 0 && p.fit < 1 ? 1.f/p.fit : 1.f, std::max(1.f,p.fit)}, p.pin,p.opacity,p.mips?1.f:0.f,{}
    };
}

HRESULT Pipeline::init() {
    SPIN_CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
        &device, nullptr, &context));
    ComPtr<ID3D11Multithread> multi;
    SPIN_CHECK(context.As(&multi));
    multi->SetMultithreadProtected(TRUE);

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    SPIN_CHECK(device.As(&dxgi));
    SPIN_CHECK(dxgi->GetAdapter(&adapter));
    SPIN_CHECK(adapter->GetParent(IID_PPV_ARGS(&factory)));
    SPIN_CHECK(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition)));
    SPIN_CHECK(device->CreateVertexShader(g_vs, sizeof(g_vs), nullptr, &vs));
    SPIN_CHECK(device->CreatePixelShader(g_ps, sizeof(g_ps), nullptr, &ps));
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, offsetof(Vertex, light), D3D11_INPUT_PER_VERTEX_DATA, 0}
    };
    SPIN_CHECK(device->CreateInputLayout(elements, ARRAYSIZE(elements), g_vs, sizeof(g_vs), &layout));
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(Parameters);
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    SPIN_CHECK(device->CreateBuffer(&buffer, nullptr, &constants));
    D3D11_SAMPLER_DESC desc{};
    desc.Filter = D3D11_FILTER_ANISOTROPIC;
    desc.MaxLOD=D3D11_FLOAT32_MAX;
    desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    desc.MaxAnisotropy = 8;
    SPIN_CHECK(device->CreateSamplerState(&desc,&anisotropic));
    desc.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    desc.MaxAnisotropy=1;
    SPIN_CHECK(device->CreateSamplerState(&desc,&sampler));
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    return device->CreateRasterizerState(&rs, &raster);
}

HRESULT Pipeline::upload(const Parameters& paint) {
    const UINT bytes = UINT(points.size() * sizeof(Vertex));
    if (bytes > vertexBytes) {
        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth = std::max(bytes, vertexBytes * 2);
        buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Buffer> next;
        SPIN_CHECK(device->CreateBuffer(&buffer, nullptr, &next));
        vertices = std::move(next);
        vertexBytes = buffer.ByteWidth;
    }
    D3D11_MAPPED_SUBRESOURCE dest{};
    SPIN_CHECK(context->Map(vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &dest));
    std::memcpy(dest.pData, points.data(), bytes);
    context->Unmap(vertices.Get(), 0);
    context->UpdateSubresource(constants.Get(), 0, nullptr, &paint, 0, 0);
    return S_OK;
}

static HICON windowIcon(HWND window) {
    DWORD_PTR value{};
    for (WPARAM kind : {ICON_BIG, ICON_SMALL2}) {
        if (SendMessageTimeoutW(window, WM_GETICON, kind, 0, SMTO_BLOCK | SMTO_ABORTIFHUNG, 20, &value) && value)
            return reinterpret_cast<HICON>(value);
    }
    for (int field : {GCLP_HICON, GCLP_HICONSM}) {
        if (auto icon = GetClassLongPtrW(window, field)) return reinterpret_cast<HICON>(icon);
    }
    return LoadIconW(nullptr, IDI_APPLICATION);
}

// Only generated artwork enters CPU memory. No capture pixels are read back.
HRESULT Card::prepare(ID3D11Device* device, HWND window, float aspect) {
    const int w = std::clamp(int(800*std::min(1.f,aspect)),100,800);
    const int h = std::clamp(int(800/std::max(1.f,aspect)),100,800);
    const bool same = view && owner == window && width == w && height == h;
    wchar_t caption[256]{};
    if (!GetWindowTextW(window, caption, ARRAYSIZE(caption)))
        GetClassNameW(window, caption, ARRAYSIZE(caption));
    if (same && !std::wcscmp(title,caption)) return S_OK;

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return E_OUTOFMEMORY;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits{};
    HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!image) { DeleteDC(dc); return E_OUTOFMEMORY; }
    auto previous = SelectObject(dc, image);
    auto pixels = static_cast<DWORD*>(bits);
    for (int y=0; y<h; ++y) {
        for (int x=0; x<w; ++x) {
            int glow = (w-x)*(h-y)*64/(w*h);
            pixels[y*w+x] = 0x101b30 + DWORD(glow/3)*0x10000 + DWORD(glow)*0x102;
        }
    }
    const int unit = std::min(w,h);
    const int side = std::clamp(unit/5,24,112);
    const int size = std::clamp(unit/14,14,34);
    const int hint = std::clamp(unit/22,12,22);
    const int gap = unit/16;
    int top = (h-side-gap-size*3/2-hint*2)/2;
    if (!DrawIconEx(dc,(w-side)/2,top,windowIcon(window),side,side,0,nullptr,DI_NORMAL))
        DrawIconEx(dc,(w-side)/2,top,LoadIconW(nullptr,IDI_APPLICATION),side,side,0,nullptr,DI_NORMAL);
    SetBkMode(dc, TRANSPARENT);
    auto line = [&](const wchar_t* text, int y, int px, int weight, COLORREF color) {
        HFONT font = CreateFontW(-px,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        HGDIOBJ old = SelectObject(dc,font);
        SetTextColor(dc,color);
        RECT box{w/16,y,w-w/16,y+px*3/2};
        DrawTextW(dc,text,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc,old);
        DeleteObject(font);
    };
    top += side+gap;
    line(caption,top,size,FW_SEMIBOLD,RGB(247,251,255));
    line(L"单击翻回",top+size*3/2+hint/2,hint,FW_NORMAL,RGB(153,216,255));
    GdiFlush();
    for (int i=0; i<w*h; ++i) pixels[i] |= 0xff000000;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w;
    d.Height = h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels, UINT(w)*4, 0};
    ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = device->CreateTexture2D(&d, &data, &texture);
    SelectObject(dc, previous);
    DeleteObject(image);
    DeleteDC(dc);
    SPIN_CHECK(hr);
    SPIN_CHECK(device->CreateShaderResourceView(texture.Get(), nullptr, view.ReleaseAndGetAddressOf()));
    owner = window;
    wcscpy_s(title,caption);
    width = w;
    height = h;
    return S_OK;
}

HRESULT Pipeline::draw(ID3D11RenderTargetView* output, ID3D11Texture2D* source,
                       const Plane& plane, Bounds viewport, Paint paint, Card& card) {
    const int w = viewport.right - viewport.left;
    const int h = viewport.bottom - viewport.top;
    plane.triangles(viewport, points);
    if (points.empty()) return S_FALSE;
    ComPtr<ID3D11ShaderResourceView> view;
    D3D11_TEXTURE2D_DESC desc{};
    if (source) source->GetDesc(&desc);
    if (paint.back) {
        float aspect = paint.aspect;
        if (aspect <= 0)
            aspect = std::max(1.f, desc.Width*std::abs(paint.u1-paint.u0)) /
                     std::max(1.f, desc.Height*std::abs(paint.v1-paint.v0));
        SPIN_CHECK(card.prepare(device.Get(), paint.back, aspect));
        view = card.view;
        desc.Width = card.width;
        desc.Height = card.height;
        float alpha=paint.opacity;
        paint = {1,0,0,1,paint.depth};
        paint.opacity=alpha; // Unmirror the back and suppress front-only marks.
    } else {
        card.view.Reset();
        SPIN_CHECK(device->CreateShaderResourceView(source, nullptr, &view));
    }
    SPIN_CHECK(upload(parameters(paint,float(desc.Width),float(desc.Height))));
    auto* ctx = context.Get();
    const UINT stride = sizeof(Vertex), offset = 0;
    ctx->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
    ctx->IASetInputLayout(layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.Get(), nullptr, 0);
    ctx->PSSetShader(ps.Get(), nullptr, 0);
    ctx->PSSetSamplers(0, 1, (paint.mips?anisotropic:sampler).GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
    ctx->PSSetShaderResources(0, 1, view.GetAddressOf());
    ctx->RSSetState(raster.Get());
    const D3D11_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    ctx->RSSetViewports(1, &vp);
    constexpr float clear[4]{};
    ctx->ClearRenderTargetView(output, clear);
    ctx->OMSetRenderTargets(1, &output, nullptr);
    ctx->Draw(UINT(points.size()), 0);
    ID3D11ShaderResourceView* empty = nullptr;
    ctx->PSSetShaderResources(0, 1, &empty);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    return S_OK;
}
} // namespace detail

struct Renderer::Impl {
    std::shared_ptr<detail::Pipeline> gpu;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11RenderTargetView> output;
    UINT width{}, height{};
    detail::Card card;

    HRESULT init(HWND overlay) {
        static thread_local std::weak_ptr<detail::Pipeline> shared;
        gpu = shared.lock();
        if (!gpu || FAILED(gpu->device->GetDeviceRemovedReason())) {
            gpu = std::make_shared<detail::Pipeline>();
            SPIN_CHECK(gpu->init());
            shared = gpu;
        }
        SPIN_CHECK(gpu->composition->CreateTargetForHwnd(overlay, TRUE, &target));
        SPIN_CHECK(gpu->composition->CreateVisual(&visual));
        return target->SetRoot(visual.Get());
    }

    ~Impl() {
        if (target) {
            target->SetRoot(nullptr);
            gpu->composition->Commit();
        }
    }

    HRESULT ensureTarget(UINT w, UINT h) {
        w = detail::capacity(w, width);
        h = detail::capacity(h, height);
        if (output && w == width && h == height) return S_OK;
        if (!chain) {
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = w;
            desc.Height = h;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
            SPIN_CHECK(gpu->factory->CreateSwapChainForComposition(gpu->device.Get(), &desc, nullptr, &chain));
            SPIN_CHECK(visual->SetContent(chain.Get()));
            SPIN_CHECK(gpu->composition->Commit());
        } else {
            output.Reset();
            SPIN_CHECK(chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0));
        }
        ComPtr<ID3D11Texture2D> back;
        SPIN_CHECK(chain->GetBuffer(0, IID_PPV_ARGS(&back)));
        SPIN_CHECK(gpu->device->CreateRenderTargetView(back.Get(), nullptr, &output));
        width = w;
        height = h;
        return S_OK;
    }
};

Renderer::Renderer() = default;
Renderer::~Renderer() = default;

HRESULT Renderer::start(HWND overlay) {
    stop();
    auto state = std::make_unique<Impl>();
    SPIN_CHECK(state->init(overlay));
    impl_ = std::move(state);
    return S_OK;
}

ID3D11Device* Renderer::device() const {
    return impl_ ? impl_->gpu->device.Get() : nullptr;
}

void Renderer::stop() {
    impl_.reset();
}

HRESULT Renderer::draw(ID3D11Texture2D* source, const Plane& plane, Bounds viewport, Paint paint) {
    if (!impl_ || (!source && !paint.back)) return E_INVALIDARG;
    const int w = viewport.right - viewport.left;
    const int h = viewport.bottom - viewport.top;
    if (w <= 0 || h <= 0) return S_FALSE;
    if (w > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || h > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return E_INVALIDARG;

    auto& s = *impl_;
    SPIN_CHECK(s.ensureTarget(w,h));
    const HRESULT hr = s.gpu->draw(s.output.Get(),source,plane,viewport,paint,s.card);
    return hr == S_OK ? s.chain->Present(0,0) : hr;
}

} // namespace spin
