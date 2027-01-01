#include "window/surface.h"
#include "sample.h"
#include <roapi.h>
#include <dwmapi.h>
#include <cwchar>

using namespace spin;
static DWORD now() { return GetTickCount(); }

static bool run(bool web, HWND proxy) {
    Sample sample;
    if (!sample.launch(web,true)) { puts("Fixture not ready"); return false; }
    HWND source=sample.hwnd;
    // Keep the sample clear of the notification area and system flyouts.
    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0) ||
        !SetWindowPos(source,nullptr,(work.left+work.right)/2-200,(work.top+work.bottom)/2-150,
                      0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE)) return false;
    DwmFlush();
    DWORD previousStyle=GetWindowLongW(source,GWL_EXSTYLE);
    if (!web) {
        // Exercise the real title bar and invisible resize margins, too.
        DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
        RECT box{0,0,400,300},before{};
        GetWindowRect(source,&before);
        AdjustWindowRectExForDpi(&box,style,FALSE,previousStyle,GetDpiForWindow(source));
        SetWindowLongW(source,GWL_STYLE,style|WS_VISIBLE);
        SetWindowPos(source,nullptr,before.left+box.left,before.top+box.top,
            box.right-box.left,box.bottom-box.top,SWP_NOZORDER|SWP_FRAMECHANGED|SWP_NOACTIVATE);
        DwmFlush();
        previousStyle=GetWindowLongW(source,GWL_EXSTYLE);
    }
    DWORD tid=GetWindowThreadProcessId(source,nullptr);
    Surface view(proxy,false);
    HRESULT hr=view.open(source);
    printf("\n%s open=0x%08lx\n",web?"Chromium":"Win32",hr);
    if (FAILED(hr)) return false;
    POINT client{};
    ClientToScreen(source,&client);
    POINT center{client.x+200,client.y+150};
    view.begin(Gesture::Roll, {center.x+100,center.y});
    view.drag({center.x+95,center.y-24});
    view.begin(Gesture::Tilt,center);
    view.drag({center.x+104,center.y-52});
    view.begin(Gesture::Move,center);
    view.drag({center.x-52,center.y-25});
    view.zoom(-120);
    view.end();
    auto at=[&](int x,int y) -> POINT {
        RECT frame{};
        DwmGetWindowAttribute(source,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof frame);
        Point p=view.plane().project({double(client.x+x-frame.left)/(frame.right-frame.left),
                                      double(client.y+y-frame.top)/(frame.bottom-frame.top)});
        return {std::lround(p.x),std::lround(p.y)};
    };
    int frames=0;
    bool red=false, blue=false, checkPixel=true;
    auto pump=[&](int ms) {
        const ULONGLONG until=GetTickCount64()+ms;
        while (GetTickCount64()<until && SUCCEEDED(hr)) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                if (msg.hwnd==proxy && msg.message==frameReady) {
                    hr=view.refresh(true);
                    if (hr==S_OK) ++frames;
                    if (FAILED(hr)) { printf("render 0x%08lx\n",hr); return; }
                } else {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
            if (checkPixel && view.visible()) {
                POINT p=at(30,265);
                if (WindowFromPoint(p)==proxy) {
                    HDC dc=GetDC(nullptr);
                    COLORREF c=GetPixel(dc,p.x,p.y);
                    ReleaseDC(nullptr,dc);
                    red |= GetRValue(c)>160 && GetBValue(c)<70;
                    blue |= GetBValue(c)>160 && GetRValue(c)<70;
                }
            }
            Sleep(checkPixel?37:13);
        }
    };
    pump(1600);
    BYTE alpha=255;
    bool hidden=GetLayeredWindowAttributes(source,nullptr,&alpha,nullptr)&&!alpha;
    printf("frames=%d visible=%d red=%d blue=%d transparent=%d check=0x%08lx\n",
        frames,view.visible(),red,blue,hidden,view.check());
    checkPixel=false;
    if (FAILED(hr) || !view.visible()) return false;
    if (!(GetWindowLongW(proxy,GWL_EXSTYLE)&WS_EX_TOPMOST)) {
        puts("Projection lost its source's topmost status");
        return false;
    }
    auto mouse=[&](UINT msg,int x,int y,WPARAM keys=0) {
        if (!view.mouse(msg,keys,at(x,y),now())) printf("unhandled 0x%x\n",msg);
        pump(65);
    };
    if (!web) {
        auto part=[&](int x) { return Input::captionHit(source,{client.x+x,client.y+9}); };
        const bool hits=part(80)==HTCAPTION && part(230)==HTMINBUTTON &&
                        part(290)==HTMAXBUTTON && part(350)==HTCLOSE;
        mouse(WM_LBUTTONDOWN,350,9);
        mouse(WM_LBUTTONUP,230,9); // Released over a different button, so cancel.
        const bool cancelled=IsWindow(source) && !IsIconic(source) && !view.dragging();
        POINT p=at(80,9);
        RECT before{},after{};
        GetWindowRect(proxy,&before);
        // Slight movement on a caption click must not move the projected HWND.
        POINT jitter{p.x+GetSystemMetrics(SM_CXDRAG)-1,p.y};
        const bool steady=view.mouse(WM_LBUTTONDOWN,0,p,now()) &&
            view.mouse(WM_MOUSEMOVE,MK_LBUTTON,jitter,now()) &&
            GetWindowRect(proxy,&after) && EqualRect(&before,&after) &&
            view.mouse(WM_LBUTTONUP,0,jitter,now()) && !view.dragging() &&
            GetWindowRect(proxy,&after) && EqualRect(&before,&after);
        if (!steady) { puts("Caption moved below the drag threshold"); return false; }
        // Returning to the press point after a drag is not a second click.
        POINT away{jitter.x-GetSystemMetrics(SM_CXDRAG),jitter.y};
        const DWORD press=now();
        const bool returned=view.mouse(WM_LBUTTONDOWN,0,jitter,press) &&
            view.mouse(WM_MOUSEMOVE,MK_LBUTTON,away,press+10) &&
            GetWindowRect(proxy,&after) && after.left==before.left-GetSystemMetrics(SM_CXDRAG) &&
            view.mouse(WM_LBUTTONUP,0,jitter,press+20) && !view.dragging() &&
            GetWindowRect(proxy,&after) && EqualRect(&before,&after);
        pump(80);
        if (!returned || IsZoomed(source)) { puts("Caption drag mistaken for double-click"); return false; }
        const bool moved=view.mouse(WM_LBUTTONDOWN,0,p,now()) &&
            view.mouse(WM_LBUTTONUP,0,{p.x-19,p.y-12},now()) && !view.dirty() &&
            GetWindowRect(proxy,&after) && after.left==before.left-19 && after.top==before.top-12 &&
            at(80,9).x==p.x-19 && at(80,9).y==p.y-12 && !view.dragging();
        printf("child caption hits=%d cancel=%d drag=%d\n",hits,cancelled,moved);
        if (!hits || !cancelled || !moved) return false;
    }
    mouse(WM_MOUSEMOVE,70,40);
    mouse(WM_LBUTTONDOWN,70,40);
    mouse(WM_LBUTTONUP,70,40);
    mouse(WM_LBUTTONDOWN,200,180);
    mouse(WM_MOUSEMOVE,255,165,MK_LBUTTON);
    mouse(WM_LBUTTONUP,260,155);
    mouse(WM_MOUSEMOVE,200,180);
    pump(120);
    mouse(WM_MOUSEWHEEL,200,180,MAKEWPARAM(0,WHEEL_DELTA));
    pump(150);
    mouse(WM_LBUTTONDOWN,220,40);
    mouse(WM_LBUTTONUP,220,40);
    pump(160);
    GUITHREADINFO gui{sizeof gui};
    GetGUIThreadInfo(tid,&gui);
    if (gui.hwndFocus && GetAncestor(gui.hwndFocus,GA_ROOT)==source) {
        wchar_t type[128]{}; GetClassNameW(gui.hwndFocus,type,128);
        printf("focus=%ls\n",type);
        PostMessageW(gui.hwndFocus,WM_CHAR,'z',1);
    } else puts("No focus on fixture");
    pump(330);
    wchar_t title[256]{};
    GetWindowTextW(source,title,256);
    printf("%ls\n",title);
    const int initial=frames;
    view.zoom(240);
    const bool cached=view.refresh(false)==S_OK && frames==initial;
    const bool intact=view.check()==S_OK;
    printf("cached redraw=%d intact=%d\n",cached,intact);
    bool resized=true;
    if (!web) {
        // Switch between direct and mipmapped sampling on one held frame,
        // then resize while the scaled view is active.
        for (int delta : {-600,600,-600}) {
            view.zoom(delta);
            if (view.refresh(false)!=S_OK || frames!=initial) return false;
        }
        RECT old{}; GetWindowRect(source,&old);
        const int count=frames;
        const auto corner=view.plane().project({0,0});
        SetWindowPos(source,nullptr,0,0,old.right-old.left-42,old.bottom-old.top,
                     SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
        pump(660);
        resized=frames>count && std::abs(view.plane().project({0,0}).x-corner.x)>1. && view.check()==S_OK;
        view.zoom(600);
        const bool detail=view.refresh(false)==S_OK && view.check()==S_OK;
        printf("live resize=%d, full-resolution redraw after resize=%d\n",resized,detail);
        if (!detail) return false;
        for (HWND band:{HWND_NOTOPMOST,HWND_TOPMOST}) {
            if (!SetWindowPos(source,band,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE) ||
                view.check()!=S_OK || ((GetWindowLongW(proxy,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0)
                                     !=(band==HWND_TOPMOST)) {
                puts("Topmost toggle did not propagate");
                return false;
            }
        }
    }
    view.close();
    bool restored=DWORD(GetWindowLongW(source,GWL_EXSTYLE))==previousStyle &&
        !GetPropW(source,L"SpinAny.Veil") && IsWindowVisible(source) && !IsWindowVisible(proxy);
    printf("restore=%d style %08lx -> %08lx\n",restored,previousStyle,GetWindowLongW(source,GWL_EXSTYLE));
    return red && blue && hidden && restored && cached && intact && resized && wcsstr(title,L"click=1 drag=1 wheel=1 text=z");
}

static bool recovery() {
    Sample sample;
    if (!sample.launch(false)) return false;
    HWND source=sample.hwnd;
    LONG style=GetWindowLongW(source,GWL_EXSTYLE);
    wchar_t command[128];
    swprintf_s(command,L"build\\tests\\integration.exe --drop %p",source);
    STARTUPINFOW info{sizeof info}; PROCESS_INFORMATION proc{};
    if (!CreateProcessW(nullptr,command,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&info,&proc)) return false;
    WaitForSingleObject(proc.hProcess,6500);
    DWORD code=0;
    GetExitCodeProcess(proc.hProcess,&code);
    CloseHandle(proc.hThread);
    CloseHandle(proc.hProcess);
    for (int i=0;i<40 && GetPropW(source,L"SpinAny.Veil");++i) Sleep(40);
    bool ok=code==43 && GetWindowLongW(source,GWL_EXSTYLE)==style && !GetPropW(source,L"SpinAny.Veil");
    printf("Crash recovery=%d\n",ok);
    return ok;
}

int wmain(int argc,wchar_t** argv) {
    if (argc>1 && !wcscmp(argv[1],L"--guard"))
        return guardMain(wcsstr(GetCommandLineW(),L"--guard "));
    if (argc==3 && !wcscmp(argv[1],L"--drop")) {
        HWND w{}; swscanf_s(argv[2],L"%p",&w);
        wchar_t type[64]{};
        GetClassNameW(w,type,64);
        Veil v;
        if (wcscmp(type,L"SpinAnyFixture") || !v.hide(w)) return 2;
        ExitProcess(43); // Skip the destructor to exercise the separate guard.
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandle(nullptr);
    wc.lpszClassName=L"SpinAnyProbe";
    wc.lpfnWndProc=DefWindowProcW;
    RegisterClassW(&wc);
    HWND proxy=CreateWindowExW(overlayStyle,wc.lpszClassName,nullptr,WS_POPUP,0,0,4,4,nullptr,nullptr,wc.hInstance,nullptr);
    if (!proxy) return 1;
    bool ok=true;
    if (argc==1 || !wcscmp(argv[1],L"native")) ok &= run(false,proxy);
    if (argc==1 || !wcscmp(argv[1],L"web")) ok &= run(true,proxy);
    if (argc==1 || !wcscmp(argv[1],L"guard")) ok &= recovery();
    DestroyWindow(proxy);
    RoUninitialize();
    return ok?0:1;
}
