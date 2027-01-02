// Real WGC/DComp HWNDs, only on the two fixtures created by this process.
#include "scene/layout.h"
#include "app/config.h"
#include "sample.h"
#include <dwmapi.h>
#include <roapi.h>

using namespace spin;
namespace {
#define REQUIRE(x) do { if (!(x)) { std::printf("Sandbox test line %d failed: %s\n",__LINE__,#x); return false; } } while(false)

HWND tracked{};
unsigned placements{};
LRESULT CALLBACK proxyProc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    if (hwnd==tracked && message==WM_WINDOWPOSCHANGING) ++placements;
    return DefWindowProcW(hwnd,message,wp,lp);
}

struct Proxy {
    HWND hwnd=CreateWindowExW(overlayStyle,L"SandboxFixtureView",nullptr,WS_POPUP,
        0,0,4,4,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    Surface view{hwnd,false};
    ~Proxy() { view.close(); DestroyWindow(hwnd); }
};

bool hidden(HWND h) {
    BYTE alpha=255;
    return GetPropW(h,L"SpinAny.Veil") && GetLayeredWindowAttributes(h,nullptr,&alpha,nullptr) && !alpha;
}

// Input coordinates originate in the 400 x 300 fixture. Derive local UVs
// independently, also for mirrored crops and aspect-preserving cube faces.
POINT at(Surface& v,int x,int y,bool cube=false) {
    auto region=v.region();
    double u=(double(x)/400-region.l)/(region.r-region.l);
    double t=(double(y)/300-region.t)/(region.b-region.t);
    if (cube) {
        double aspect=v.motion().size.x/v.motion().size.y;
        if (aspect>1) t=.5+(t-.5)/aspect;
        else u=.5+(u-.5)*aspect;
    }
    auto p=v.plane().project({u,t});
    return {std::lround(p.x),std::lround(p.y)};
}

int sample(Surface& v) {
    POINT p=at(v,30,265);
    if (WindowFromPoint(p)!=v.overlay()) return 0;
    HDC dc=GetDC(nullptr);
    COLORREF color=GetPixel(dc,p.x,p.y);
    ReleaseDC(nullptr,dc);
    if (GetRValue(color)>140 && GetBValue(color)<70) return 1;
    if (GetBValue(color)>140 && GetRValue(color)<70) return 2;
    return 0;
}

bool run(bool boundsOnly=false) {
    Sample a,b;
    // Set topmost at creation. Windows may refuse to raise another process's
    // window from a background test runner, leaving the pixel probes occluded.
    REQUIRE(a.launch(false,true) && b.launch(false,true));
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    const int mx=(area.left+area.right)/2,my=(area.top+area.bottom)/2;
    REQUIRE(SetWindowPos(a.hwnd,nullptr,mx-427,my-312,400,300,SWP_NOACTIVATE|SWP_NOZORDER));
    REQUIRE(SetWindowPos(b.hwnd,nullptr,mx+18,my-312,400,300,SWP_NOACTIVATE|SWP_NOZORDER));
    DwmFlush();
    const auto styleA=GetWindowLongW(a.hwnd,GWL_EXSTYLE),styleB=GetWindowLongW(b.hwnd,GWL_EXSTYLE);
    Proxy panes[6];
    std::vector<Surface*> cards;
    for (auto& p:panes) { REQUIRE(p.hwnd); cards.push_back(&p.view); }
    auto& one=*cards[0]; auto& two=*cards[1]; auto& tile=*cards[2];
    int frames[6]{};
    auto pump=[&](int ms) {
        const auto end=GetTickCount64()+ms;
        do {
            MSG m{};
            while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
                if (m.message==frameReady) {
                    for (int i=0;i<6;i++) if (m.hwnd==panes[i].hwnd) {
                        HRESULT hr=cards[i]->refresh(true);
                        if (FAILED(hr)) { printf("frame failed: 0x%08lx\n",hr); return false; }
                        if (hr==S_OK) ++frames[i];
                    }
                } else DispatchMessageW(&m);
            }
            Sleep(9);
        } while (GetTickCount64()<end);
        return true;
    };
    // Posted input can still be queued in the fixture during WGC startup.
    // Observe the result of the single click without resending it.
    auto title=[&](HWND h,const wchar_t* text) {
        wchar_t label[180]{};
        const auto until=GetTickCount64()+1000;
        for (;;) {
            if (!GetWindowTextW(h,label,180)) return false;
            if (wcsstr(label,text)) return true;
            if (GetTickCount64()>=until) {
                std::printf("Expected %ls, got %ls\n",text,label);
                return false;
            }
            if (!pump(10)) return false;
        }
    };
    auto click=[&](Surface& v,int x,int y,bool cube=false) {
        auto p=at(v,x,y,cube);
        const bool ok=v.mouse(WM_LBUTTONDOWN,0,p,GetTickCount()) && pump(32) &&
                      v.mouse(WM_LBUTTONUP,0,p,GetTickCount()) && pump(80);
        if (!ok) std::printf("Click failed at %ld,%ld, dragging=%d\n",p.x,p.y,v.dragging());
        return ok;
    };
    auto settle=[&](Surface& v) {
        for (int i=0;i<240 && v.animating();++i) v.tick(.016,{},false,false);
        return !v.animating() && SUCCEEDED(v.refresh(false)) && pump(60);
    };

    REQUIRE(SUCCEEDED(one.open(a.hwnd)) && SUCCEEDED(two.open(b.hwnd)));
    one.begin(Gesture::Tilt,{100,100}); one.drag({166,68}); one.end();
    two.zoom(-120);
    REQUIRE(pump(950));
    REQUIRE(one.visible() && two.visible() && hidden(a.hwnd) && hidden(b.hwnd));
    REQUIRE(frames[0]>1 && frames[1]>1 && two.motion().place.pose.yaw==0);
    REQUIRE(click(one,70,40) && title(a.hwnd,L"click=1") && title(b.hwnd,L"click=0"));
    REQUIRE(click(two,70,40) && title(b.hwnd,L"click=1"));
    // The default HWND rectangle must expand with zoom, exclude the corners
    // after rotation, then accept them again when the polygon is removed.
    auto cornerHits=[&] {
        RECT r{};
        return GetWindowRect(two.overlay(),&r) &&
               WindowFromPoint({r.left+4,r.top+4})==two.overlay();
    };
    two.zoom(120);
    REQUIRE(two.refresh(false)==S_OK && cornerHits());
    const Point viewUv{.34,.63};
    const Point viewFocus=two.plane().project(viewUv);
    REQUIRE(two.zoom(120,viewFocus) && two.refresh(false)==S_OK);
    const Point viewAfterZoom=two.plane().project(viewUv);
    REQUIRE(std::hypot(viewAfterZoom.x-viewFocus.x,viewAfterZoom.y-viewFocus.y)<1e-7);
    REQUIRE(two.zoom(-120,viewFocus) && two.refresh(false)==S_OK);
    const Point viewAfterRestore=two.plane().project(viewUv);
    REQUIRE(std::hypot(viewAfterRestore.x-viewFocus.x,viewAfterRestore.y-viewFocus.y)<1e-7);
    std::puts("A single view kept the pointer position fixed while zooming in and back out.");
    auto center=at(two,200,150);
    two.begin(Gesture::Roll,center);
    two.drag({center.x+64,center.y});
    two.end();
    REQUIRE(two.refresh(false)==S_OK && !cornerHits());
    two.upright();
    two.zoom(-120);
    REQUIRE(two.refresh(false)==S_OK && cornerHits());
    std::puts("Two live windows: independent capture, gestures and clicks passed.");
    two.zoom(-4800);
    REQUIRE(two.refresh(false)==S_OK && two.motion().place.pose.scale==Plane::minScale);
    two.zoom(-120);
    REQUIRE(!two.dirty() && two.refresh(false)==S_FALSE);
    two.upright();
    two.zoom(-120);
    REQUIRE(two.refresh(false)==S_OK);

    REQUIRE(SUCCEEDED(tile.share(one)));
    tile.crop({0,0,.5,1});
    tile.mirror();
    tile.offset({0,334});
    REQUIRE(tile.refresh(false)==S_OK && !tile.primary());
    tracked=tile.overlay();
    RECT initial{},moved{};
    REQUIRE(GetWindowRect(tracked,&initial));
    tile.opacity(70);
    REQUIRE(tile.refresh(false)==S_OK);
    tile.opacity(70);
    REQUIRE(!tile.dirty() && tile.refresh(false)==S_FALSE);
    tile.mirror();
    REQUIRE(tile.refresh(false)==S_OK);
    tile.selectCrop(true);
    REQUIRE(tile.refresh(false)==S_OK);
    tile.selectCrop(false);
    REQUIRE(tile.refresh(false)==S_OK);
    std::printf("Window placements for opacity, mirror and crop controls: %u\n",placements);
    REQUIRE(!placements);
    // Repainting must not downgrade an already pending geometry change.
    tile.offset({6,3});
    tile.opacity(100);
    REQUIRE(tile.refresh(false)==S_OK && placements && GetWindowRect(tracked,&moved));
    REQUIRE(moved.left==initial.left+6 && moved.top==initial.top+3);
    tile.offset({-6,-3});
    tile.mirror();
    REQUIRE(tile.refresh(false)==S_OK && GetWindowRect(tracked,&moved) && EqualRect(&initial,&moved));
    tile.offset({.5,.5});
    REQUIRE(tile.refresh(false)==S_OK && GetWindowRect(tracked,&initial));
    placements=0;
    const auto centerBefore=tile.motion().place.center;
    const Bounds boundsBefore=tile.plane().bounds();
    tile.offset({.01,.01});
    const auto centerAfter=tile.motion().place.center;
    const Bounds boundsAfter=tile.plane().bounds();
    REQUIRE(centerBefore.x!=centerAfter.x && centerBefore.y!=centerAfter.y &&
            boundsBefore.left==boundsAfter.left && boundsBefore.top==boundsAfter.top &&
            boundsBefore.right==boundsAfter.right && boundsBefore.bottom==boundsAfter.bottom);
    const auto unchangedBoundsResult=tile.refresh(false);
    const bool gotMovedBounds=GetWindowRect(tracked,&moved)!=FALSE;
    REQUIRE(unchangedBoundsResult==S_OK && !placements && gotMovedBounds && EqualRect(&initial,&moved));
    std::puts("A subpixel move reused the unchanged region and window rectangle.");
    tile.offset({-.51,-.51});
    REQUIRE(tile.refresh(false)==S_OK);
    const auto hasWindowRegion=[](HWND window) {
        HRGN shape=CreateRectRgn(0,0,0,0);
        if (!shape) return true;
        const int result=GetWindowRgn(window,shape);
        DeleteObject(shape);
        return result!=ERROR;
    };
    tile.upright();
    REQUIRE(tile.refresh(false)==S_OK);
    const auto pivot=tile.motion().place.center;
    const DWORD started=GetTickCount();
    tile.begin(Gesture::Roll,{int(pivot.x)+100,int(pivot.y)},started);
    tile.drag({int(pivot.x),int(pivot.y)+100},started+16);
    tile.end(started+32);
    REQUIRE(tile.refresh(false)==S_OK && tile.plane().rectangular() && !hasWindowRegion(tile.overlay()));
    std::puts("An exact quarter-turn kept the default rectangular input region.");
    tile.upright();
    REQUIRE(tile.refresh(false)==S_OK);
    tile.flip();
    REQUIRE(settle(tile) && tile.motion().back());
    REQUIRE(tile.plane().rectangular() && !hasWindowRegion(tile.overlay()));
    std::puts("An exact 180-degree flip kept the default rectangular input region.");
    tile.flip();
    REQUIRE(settle(tile) && !tile.motion().back());
    tile.offset({0,334});
    REQUIRE(tile.refresh(false)==S_OK);
    for (int i=3;i<6;++i) REQUIRE(SUCCEEDED(cards[i]->share(*cards[i%2])));
    Layout zoomGroup;
    zoomGroup.start(Arrangement::Cube,cards);
    const auto width=[](Surface& view) {
        const auto box=view.plane().bounds();
        return box.right-box.left;
    };
    const int unzoomed=width(one),previousZoom=settings.zoomPercent;
    const bool previousFocus=settings.zoomAtCursor;
    settings.zoomPercent=20;
    const Point cubeUv{.32,.61};
    const Point cubeFocus=one.plane().project(cubeUv);
    REQUIRE(zoomGroup.zoom(120,cubeFocus));
    const int increased=width(one);
    const Point cubeAfterZoom=one.plane().project(cubeUv);
    REQUIRE(std::hypot(cubeAfterZoom.x-cubeFocus.x,cubeAfterZoom.y-cubeFocus.y)<1e-7);
    REQUIRE(zoomGroup.zoom(-120,cubeFocus));
    const int restored=width(one);
    const Point cubeAfterRestore=one.plane().project(cubeUv);
    REQUIRE(std::hypot(cubeAfterRestore.x-cubeFocus.x,cubeAfterRestore.y-cubeFocus.y)<1e-7);
    settings.zoomAtCursor=false;
    const Point cubePoint=one.plane().project(cubeUv);
    const Bounds work=workArea(one.motion().place.center);
    const Point layoutCenter{(work.left+work.right)*.5,(work.top+work.bottom)*.5};
    const Point expectedCenter{layoutCenter.x+(cubePoint.x-layoutCenter.x)*1.2,
                               layoutCenter.y+(cubePoint.y-layoutCenter.y)*1.2};
    REQUIRE(zoomGroup.zoom(120,cubePoint));
    const Point centeredZoom=one.plane().project(cubeUv);
    REQUIRE(std::hypot(centeredZoom.x-expectedCenter.x,centeredZoom.y-expectedCenter.y)<1e-6);
    REQUIRE(zoomGroup.zoom(-120,cubePoint));
    settings.zoomPercent=previousZoom;
    settings.zoomAtCursor=previousFocus;
    const double ratio=double(increased)/unzoomed;
    REQUIRE(std::abs(ratio-1.2)<.025 && std::abs(restored-unzoomed)<=1);
    zoomGroup.clear();
    for (int i=3;i<6;++i) cards[i]->close();
    for (Surface* view:{&one,&two,&tile})
        if (view->dirty()) REQUIRE(SUCCEEDED(view->refresh(false)));
    REQUIRE(pump(80));
    std::puts("Cube zoom tested pointer and center anchors, followed sensitivity and restored its original scale.");
    if (boundsOnly) return true;
    tracked=nullptr;
    int both=0;
    for (Surface* test:{&one,&tile}) {
        auto p=at(*test,30,265);
        RECT r{}; GetWindowRect(test->overlay(),&r);
        printf("test=%p sample %ld,%ld hits=%p overlay=(%ld,%ld %ld,%ld)\n",
            test->overlay(),p.x,p.y,WindowFromPoint(p),r.left,r.top,r.right,r.bottom);
    }
    for (int i=0;i<22 && both!=3;++i) {
        REQUIRE(pump(55));
        int aColor=sample(one),tileColor=sample(tile);
        printf("%d/%d ",aColor,tileColor);
        if (aColor==tileColor) both|=aColor;
    }
    printf("frames=%d\n",frames[0]);
    REQUIRE(both==3);
    REQUIRE(click(tile,70,40) && title(a.hwnd,L"click=2"));
    auto before=at(tile,70,40);
    REQUIRE(tile.native(true)==S_OK && !hidden(a.hwnd) && hidden(b.hwnd));
    REQUIRE(!one.visible() && !tile.visible() && two.visible() && GetWindowLongW(a.hwnd,GWL_EXSTYLE)==styleA);
    REQUIRE(pump(100) && tile.native(false)==S_OK && hidden(a.hwnd));
    auto after=at(tile,70,40);
    REQUIRE(before.x==after.x && before.y==after.y && one.visible() && tile.visible());
    std::puts("Both mirrored and source markers changed red/blue, crop click and native peek passed.");

    tile.selectCrop(true);
    REQUIRE(tile.mouse(WM_LBUTTONDOWN,0,at(tile,150,25),GetTickCount()));
    REQUIRE(tile.mouse(WM_MOUSEMOVE,MK_LBUTTON,at(tile,25,175),GetTickCount()));
    REQUIRE(tile.refresh(false)==S_OK);
    REQUIRE(tile.mouse(WM_LBUTTONUP,0,at(tile,25,175),GetTickCount()));
    REQUIRE(!tile.cropping() && std::abs(tile.motion().size.x-125)<3 && std::abs(tile.motion().size.y-150)<3);
    REQUIRE(tile.refresh(false)==S_OK && click(tile,70,40) && title(a.hwnd,L"click=3"));
    tile.resetCrop();
    tile.experiment(Effect::Fold);
    REQUIRE(settle(tile) && click(tile,70,40) && title(a.hwnd,L"click=4"));
    tile.experiment(Effect::Cloth);
    REQUIRE(settle(tile) && click(tile,70,40) && title(a.hwnd,L"click=5"));
    tile.experiment(Effect::None);
    tile.flip();
    REQUIRE(settle(tile) && tile.motion().back());
    REQUIRE(click(tile,70,40) && settle(tile) && !tile.motion().back() && title(a.hwnd,L"click=5"));
    std::puts("Interactive crop, accordion, cloth, back-side input isolation and click-to-flip passed.");

    Layout group;
    for (int i=3;i<6;++i) REQUIRE(SUCCEEDED(cards[i]->share(*cards[i%2])));
    auto draw=[&] {
        for (auto* v:cards) if (v->dirty()) REQUIRE(SUCCEEDED(v->refresh(false)));
        group.order();
        return pump(80);
    };
    auto count=[&] {return std::count_if(cards.begin(),cards.end(),[](auto* v){return v->visible();});};
    group.start(Arrangement::Cube,cards);
    REQUIRE(draw() && count()==3 && one.visible() && two.visible() && tile.visible());
    auto moveGroup=[&](Surface& face,bool cube) {
        auto start=at(face,70,40,cube);
        RECT b{};
        auto original=face.plane().bounds(), desk=desktop();
        const bool clipped=original.left<desk.left || original.top-8<desk.top ||
                           original.right+15>desk.right || original.bottom>desk.bottom;
        group.begin(Gesture::Move,{0,0});
        group.drag({15,-8});
        group.end();
        REQUIRE(face.dirty()==clipped && draw());
        REQUIRE(GetWindowRect(face.overlay(),&b));
        REQUIRE(b.left==std::max(desk.left,original.left+15) &&
                b.top==std::max(desk.top,original.top-8));
        auto end=at(face,70,40,cube);
        REQUIRE(end.x==start.x+15 && end.y==start.y-8);
        return true;
    };
    REQUIRE(moveGroup(one,true));
    const auto beforePause=at(one,70,40,true);
    REQUIRE(one.native(true,false)==S_OK && two.native(true,false)==S_OK);
    REQUIRE(pump(90) && !hidden(a.hwnd) && !hidden(b.hwnd) && count()==0);
    REQUIRE(one.native(false,false)==S_OK && two.native(false,false)==S_OK);
    group.order();
    REQUIRE(pump(80) && hidden(a.hwnd) && hidden(b.hwnd) && count()==3);
    REQUIRE(one.visible() && two.visible() && tile.visible());
    const auto afterPause=at(one,70,40,true);
    REQUIRE(afterPause.x==beforePause.x && afterPause.y==beforePause.y);
    REQUIRE(click(one,70,40,true) && title(a.hwnd,L"click=6"));
    std::puts("Pausing both sources preserved cube visibility, placement and input.");
    REQUIRE(one.native(true)==S_OK && pump(60) && one.native(false)==S_OK);
    for (auto* v:cards) REQUIRE(!v->dirty());
    group.begin(Gesture::Tilt,{0,0});
    group.drag({449,0}); group.end();
    REQUIRE(draw() && count()==3 && !one.visible() && cards[3]->visible());
    REQUIRE(click(*cards[3],70,40,true) && title(b.hwnd,L"click=2"));
    group.start(Arrangement::Fan,{&one,&two,&tile});
    for (int i=3;i<6;++i) cards[i]->close();
    REQUIRE(draw() && count()==3);
    const Point fanUv{.32,.61};
    const Point fanFocus=two.plane().project(fanUv);
    REQUIRE(group.zoom(120,fanFocus));
    const Point fanAfterZoom=two.plane().project(fanUv);
    REQUIRE(std::hypot(fanAfterZoom.x-fanFocus.x,fanAfterZoom.y-fanFocus.y)<1e-7);
    REQUIRE(group.zoom(-120,fanFocus));
    const Point fanAfterRestore=two.plane().project(fanUv);
    REQUIRE(std::hypot(fanAfterRestore.x-fanFocus.x,fanAfterRestore.y-fanFocus.y)<1e-7);
    REQUIRE(draw());
    group.lift(&two);
    group.order();
    REQUIRE(moveGroup(two,false));
    group.zoom(-360);
    REQUIRE(draw() && moveGroup(two,false));
    REQUIRE(click(two,70,40) && title(b.hwnd,L"click=3"));
    auto first=at(two,70,40);
    group.begin(Gesture::Roll,{0,0}); group.drag({52,-50}); group.end();
    REQUIRE(draw() && first.x!=at(two,70,40).x);
    group.zoom(-4800);
    REQUIRE(draw());
    group.zoom(-120);
    REQUIRE(!one.dirty() && !two.dirty() && !tile.dirty());
    group.zoom(30);
    REQUIRE(one.dirty() && two.dirty() && tile.dirty());
    std::puts("Repeated wheel input at the single-view and fan limits needed no redraw.");
    group.clear();
    REQUIRE(draw() && std::abs(one.motion().place.pose.yaw-.396)<1e-5);
    std::puts("Cube culling, front/back input, rotation, fan lift and independent pose restoration passed.");

    one.close();
    REQUIRE(tile.primary() && hidden(a.hwnd));
    for (int i=0;i<10;++i) {
        REQUIRE(SUCCEEDED(one.share(tile)));
        one.raise(); tile.raise();
        one.close();
    }
    REQUIRE(pump(700) && frames[2]>1 && tile.check()==S_OK);
    REQUIRE(click(tile,70,40) && title(a.hwnd,L"click=7"));
    two.close();
    REQUIRE(!GetPropW(b.hwnd,L"SpinAny.Veil") && GetWindowLongW(b.hwnd,GWL_EXSTYLE)==styleB && hidden(a.hwnd));
    tile.close();
    REQUIRE(!GetPropW(a.hwnd,L"SpinAny.Veil") && GetWindowLongW(a.hwnd,GWL_EXSTYLE)==styleA);
    std::puts("Capture handoff, repeated view teardown, single-source and final restore passed.");
    return true;
}
} // namespace

int wmain(int argc,wchar_t** argv) {
    if (argc>1 && !wcscmp(argv[1],L"--guard"))
        return guardMain(wcsstr(GetCommandLineW(),L"--guard "));
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=proxyProc;
    wc.lpszClassName=L"SandboxFixtureView";
    if (!RegisterClassW(&wc)) return 1;
    bool ok=run(argc==2 && !wcscmp(argv[1],L"--bounds-only"));
    RoUninitialize();
    return ok?0:1;
}
