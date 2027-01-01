#include "capture.h"

#include <atomic>
#include <chrono>
#include <d3d11.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

namespace spin {
namespace wgc = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

namespace {
constexpr auto format = dx::DirectXPixelFormat::B8G8R8A8UIntNormalized;
constexpr int buffers = 2;

// WGC callbacks may still be in flight during shutdown. They own only this
// mailbox, never the Capture or the D3D context, and queue at most one wakeup.
struct Mailbox {
    std::atomic<HWND> target{};
    UINT message{};
    std::atomic_bool pending{}, closed{};

    void post() {
        // Reserve the wake-up first. A concurrent redirect() may clear the
        // reservation and post to a new owner, but can never lose that post
        // to a callback which is still holding the retiring HWND.
        if (pending.exchange(true)) return;
        HWND hwnd=target.load();
        if (!hwnd || !PostMessageW(hwnd,message,0,0)) pending=false;
    }
};
} // namespace

struct Capture::Impl {
    std::shared_ptr<Mailbox> mail = std::make_shared<Mailbox>();
    dx::Direct3D11::IDirect3DDevice device{nullptr};
    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    wgc::Direct3D11CaptureFrame held{nullptr};
    winrt::com_ptr<ID3D11Texture2D> image;
    winrt::com_ptr<ID3D11Texture2D> fallback, pyramid;
    winrt::com_ptr<ID3D11ShaderResourceView> directView, mipView;
    UINT width{},height{};
    bool mipReady{};
    ID3D11ShaderResourceView* mipmapped();
    winrt::Windows::Graphics::SizeInt32 size{};
    wgc::Direct3D11CaptureFramePool::FrameArrived_revoker arrived;
    wgc::GraphicsCaptureItem::Closed_revoker closed;

    ~Impl() {
        mail->target = nullptr;
        arrived.revoke();
        closed.revoke();
        directView = nullptr;
        image = nullptr;
        held = nullptr;
        // A capture already stopped by Windows may report RO_E_CLOSED.
        try { if (session) session.Close(); } catch (winrt::hresult_error const&) {}
        try { if (pool) pool.Close(); } catch (winrt::hresult_error const&) {}
    }
};

Capture::Capture() = default;
Capture::~Capture() = default;

void Capture::stop() {
    impl_.reset();
}

void Capture::redirect(HWND window) {
    if (!impl_) return;
    auto& mail = *impl_->mail;
    mail.target = window;
    // A queued wake-up might still be addressed to the retiring view.
    mail.pending = false;
    mail.post();
}

HRESULT Capture::start(HWND source, ID3D11Device* device, HWND notifyWindow, UINT frameMessage) {
    stop();
    if (!source || !device || !notifyWindow || !frameMessage) return E_INVALIDARG;
    try {
        if (!wgc::GraphicsCaptureSession::IsSupported()) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        auto state = std::make_unique<Impl>();
        state->mail->target = notifyWindow;
        state->mail->message = frameMessage;

        auto factory = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        winrt::check_hresult(factory->CreateForWindow(
            source, winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(state->item)));
        state->size = state->item.Size();
        if (state->size.Width <= 0 || state->size.Height <= 0) return E_INVALIDARG;

        winrt::com_ptr<IDXGIDevice> dxgi;
        winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
        winrt::com_ptr<::IInspectable> wrapped;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), wrapped.put()));
        state->device = wrapped.as<dx::Direct3D11::IDirect3DDevice>();
        state->pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            state->device, format, buffers, state->size);
        state->session = state->pool.CreateCaptureSession(state->item);
        if (auto cursor = state->session.try_as<wgc::IGraphicsCaptureSession2>())
            cursor.IsCursorCaptureEnabled(false);
        // The capture indicator follows the transparent source, not the projected
        // quad. Windows may keep it enabled when borderless capture is denied.
        if (auto border = state->session.try_as<wgc::IGraphicsCaptureSession3>()) {
            try { border.IsBorderRequired(false); } catch (const winrt::hresult_error&) {}
        }
        if (auto rate = state->session.try_as<wgc::IGraphicsCaptureSession5>())
            rate.MinUpdateInterval(std::chrono::microseconds(16666));

        state->closed = state->item.Closed(winrt::auto_revoke,
            [mail = state->mail](auto const&, auto const&) {
                mail->closed = true;
                mail->post();
            });
        state->arrived = state->pool.FrameArrived(winrt::auto_revoke,
            [mail = state->mail](auto const&, auto const&) { mail->post(); });
        state->session.StartCapture();
        impl_ = std::move(state);
        return S_OK;
    } catch (...) {
        return winrt::to_hresult();
    }
}

// Shared by every view of this source. WGC owns LOD 0 and does not allow
// GenerateMips on it. Allocate lazily, then reuse on pose-only updates.
ID3D11ShaderResourceView* Capture::Impl::mipmapped() {
    if (mipReady) return mipView.get();
    winrt::com_ptr<ID3D11Device> gpu;
    image->GetDevice(gpu.put());
    if (!pyramid) {
        D3D11_TEXTURE2D_DESC d{};
        image->GetDesc(&d);
        UINT support{};
        if (FAILED(gpu->CheckFormatSupport(d.Format,&support)) ||
            !(support&D3D11_FORMAT_SUPPORT_MIP_AUTOGEN)) return nullptr;
        d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
        d.Usage=D3D11_USAGE_DEFAULT;
        d.CPUAccessFlags=d.MipLevels=0;
        if (FAILED(gpu->CreateTexture2D(&d,nullptr,pyramid.put()))) return nullptr;
        if (FAILED(gpu->CreateShaderResourceView(pyramid.get(),nullptr,mipView.put()))) {
            pyramid=nullptr;
            return nullptr;
        }
    }
    winrt::com_ptr<ID3D11DeviceContext> context;
    gpu->GetImmediateContext(context.put());
    context->CopySubresourceRegion(pyramid.get(),0,0,0,0,image.get(),0,nullptr);
    context->GenerateMips(mipView.get());
    mipReady=true;
    return mipView.get();
}

bool Capture::hasFrame() const { return impl_ && impl_->image; }

HRESULT Capture::sample(bool preferMips, FrameView& frame) {
    frame={};
    if (!hasFrame()) return S_FALSE;
    auto& s=*impl_;
    if (preferMips) {
        if (auto* view=s.mipmapped()) {
            frame={view,s.width,s.height,true};
            return S_OK;
        }
    }
    // Crops and full-resolution mirrors of the same frame share one SRV.
    if (!s.directView) {
        winrt::com_ptr<ID3D11Device> gpu;
        s.image->GetDevice(gpu.put());
        const auto hr=gpu->CreateShaderResourceView(s.image.get(),nullptr,s.directView.put());
        if (FAILED(hr)) return hr;
    }
    frame={s.directView.get(),s.width,s.height,false};
    return S_OK;
}

HRESULT Capture::next(int& width, int& height) {
    if (!impl_) return S_FALSE;
    auto& s = *impl_;
    s.mail->pending = false;
    if (s.mail->closed) return RO_E_CLOSED;
    try {
        auto frame = s.pool.TryGetNextFrame();
        if (!frame) return S_FALSE;
        // Both slots may be queued at startup. Later, held reserves one.
        if (!s.held) {
            if (auto newer = s.pool.TryGetNextFrame()) frame = std::move(newer);
        }
        const auto size = frame.ContentSize();
        if (size.Width <= 0 || size.Height <= 0) return S_FALSE;
        // Release the old WGC view before returning its buffer to the pool.
        s.directView=nullptr;
        s.mipReady=false;
        if (size.Width != s.size.Width || size.Height != s.size.Height) {
            // This frame can be clipped or have stale pixels outside ContentSize.
            frame = nullptr;
            s.image = nullptr;
            s.held = nullptr;
            s.mipView=nullptr;
            s.pyramid=nullptr;
            s.pool.Recreate(s.device, format, buffers, size);
            s.size = size;
            return S_FALSE;
        }
        auto surface = frame.Surface().as<IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> image;
        winrt::check_hresult(surface->GetInterface(IID_PPV_ARGS(image.put())));
        D3D11_TEXTURE2D_DESC desc{};
        image->GetDesc(&desc);
        if (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) {
            s.image = std::move(image);
        } else {
            // A few drivers omit the shader binding. Do the GPU copy once per
            // captured frame, even when several tiles use the same application.
            winrt::com_ptr<ID3D11Device> device;
            image->GetDevice(device.put());
            D3D11_TEXTURE2D_DESC old{};
            if (s.fallback) s.fallback->GetDesc(&old);
            if (old.Width != desc.Width || old.Height != desc.Height || old.Format != desc.Format) {
                s.fallback = nullptr;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                desc.CPUAccessFlags = desc.MiscFlags = 0;
                winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, s.fallback.put()));
            }
            winrt::com_ptr<ID3D11DeviceContext> context;
            device->GetImmediateContext(context.put());
            context->CopyResource(s.fallback.get(), image.get());
            s.image = s.fallback;
        }
        s.width=desc.Width;
        s.height=desc.Height;
        s.held = std::move(frame); // Keep WGC from recycling the sampled buffer.
        width = size.Width;
        height = size.Height;
        return S_OK;
    } catch (...) {
        return winrt::to_hresult();
    }
}

} // namespace spin
