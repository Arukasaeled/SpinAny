// Exercise the production shaders on a small synthetic texture, never a desktop image.
#include "graphics/render_gpu.h"
#include <roapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>

using namespace spin;
using Microsoft::WRL::ComPtr;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Filter test line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)

static void verify() {
    constexpr int w=384, h=256;
    constexpr Point center{w/2,h/2};
    constexpr DWORD red=0xffff0000, blue=0xff0000ff;
    std::vector<DWORD> pixels(w*h);
    for (int y=0; y<h; ++y)
        for (int x=0; x<w; ++x)
            pixels[y*w+x]=y<h/2 ? (x&1 ? 0xffffffff : 0xff000000) : (x<w/2 ? red : blue);

    detail::Pipeline gpu;
    detail::Card card;
    CHECK(gpu.init()==S_OK);
    D3D11_TEXTURE2D_DESC d{};
    d.Width=w; d.Height=h;
    d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    ComPtr<ID3D11Texture2D> source, output, readback;
    ComPtr<ID3D11RenderTargetView> target;
    D3D11_SUBRESOURCE_DATA data{pixels.data(),w*4,0};
    d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    CHECK(gpu.device->CreateTexture2D(&d,&data,&source)==S_OK);
    ComPtr<ID3D11ShaderResourceView> view;
    CHECK(gpu.device->CreateShaderResourceView(source.Get(),nullptr,&view)==S_OK);
    d.BindFlags=D3D11_BIND_RENDER_TARGET;
    CHECK(gpu.device->CreateTexture2D(&d,nullptr,&output)==S_OK);
    CHECK(gpu.device->CreateRenderTargetView(output.Get(),nullptr,&target)==S_OK);
    d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    CHECK(gpu.device->CreateTexture2D(&d,nullptr,&readback)==S_OK);
    auto draw=[&](const Plane& plane,Paint paint={}) {
        CHECK(gpu.draw(target.Get(),{view.Get(),w,h},plane,{0,0,w,h},paint,card)==S_OK);
        gpu.context->CopyResource(readback.Get(),output.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        CHECK(gpu.context->Map(readback.Get(),0,D3D11_MAP_READ,0,&map)==S_OK);
        for (int y=0; y<h; ++y)
            std::memcpy(pixels.data()+w*y,static_cast<BYTE*>(map.pData)+map.RowPitch*y,w*4);
        gpu.context->Unmap(readback.Get(),0);
    };
    auto pixel=[&](int x,int y) { return pixels[y*w+x]; };
    Plane flat(w,h,center,{});
    draw(flat);
    int maxError=0;
    constexpr int row=h/4;
    for (int x=8; x<w-8; ++x)
        maxError=std::max(maxError,std::abs(int(pixel(x,row)&255)-(x&1)*255));
    CHECK(maxError<=1);

    // The stripes vary only along x. Integrate the actual pick ray over the
    // pixel width and compare both point bilinear and our rendered luminance.
    Plane tilt(w,h,center,{0,Plane::maxTilt});
    draw(tilt);
    double before=0,after=0;
    int n=0;
    auto bilinear=[](double u) { return std::abs(std::remainder(u*w-0.5,2.)); };
    for (int x=0; x<w; ++x) {
        Point uv{};
        if (!tilt.pick({x+.5,row+.5},uv) || uv.x<.08 || uv.x>.92) continue;
        const double single=bilinear(uv.x);
        double reference=0;
        for (int i=0; i<64; ++i) {
            CHECK(tilt.pick({x+(i+.5)/64,row+.5},uv));
            reference+=bilinear(uv.x)/64;
        }
        before+=std::pow(single-reference,2);
        after+=std::pow(double(pixel(x,row)&255)/255-reference,2);
        ++n;
    }
    CHECK(n>80);
    std::printf("D3D11 1x max error %d/255, 72 deg stripe RMSE %.4f -> %.4f (%d pixels)\n",
                maxError,std::sqrt(before/n),std::sqrt(after/n),n);
    CHECK(after<before*0.16);

    draw(flat,{0,.5f,.5f,1});
    CHECK(pixel(30,30)==red && pixel(w-30,30)==red);
    draw(flat,{1,.5f,0,1});
    CHECK(pixel(30,30)==blue && pixel(w-30,30)==red);
    Paint alpha{0,.5f,.5f,1};
    alpha.opacity=.3f;
    draw(flat,alpha);
    CHECK(std::abs(int(pixel(30,30)>>24)-77)<=1);
    Paint fit{0,.5f,1,1};
    fit.fit=2;
    draw(flat,fit);
    CHECK(pixel(30,30)==0xff111a29 && pixel(w-30,h/2)==blue);
    fit.fit=.5f;
    draw(flat,fit);
    CHECK(pixel(30,30)==0xff111a29 && pixel(w/3,30)==red);
    Paint marks{0,.5f,1,1};
    marks.selection={.2f,.2f,.8f,.8f};
    marks.pin={.75f,.25f};
    draw(flat,marks);
    CHECK(((pixel(3*w/4,h/4)>>16)&255)>220 && pixel(w/4,h/4)==red);
    CHECK(((pixel(30,30)>>16)&255)<170); // Only the unselected area is dimmed.

    HWND window=CreateWindowW(L"STATIC",L"SpinAny",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(window && !IsWindowVisible(window));
    Paint back{};
    back.back=window;
    Plane flipped(w,h,center,{0,0,0,1,std::numbers::pi});
    draw(flipped,back);
    CHECK((pixel(30,30)&255)>(pixel(w-30,30)&255)); // Bright gradient belongs at the left.
    auto first=pixels;
    CHECK(SetWindowTextW(window,L"New card title"));
    draw(flipped,back);
    CHECK(first!=pixels && !std::wcscmp(card.title,L"New card title"));
    DestroyWindow(window);
    std::puts("Shader crop, mirror, cube fit, selection, pin, back and title refresh passed.");
}

int main() {
    CHECK(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    verify();
    RoUninitialize();
}
