// Optional desktop benchmark. No hooks or global input. Report elapsed time through
// submission, including any DXGI backpressure, not input-to-photon latency.
#include "window/surface.h"
#include "sample.h"
#include <chrono>
#include <dwmapi.h>
#include <roapi.h>

using namespace spin;
using Clock=std::chrono::steady_clock;

static bool run(HWND overlay) {
    Sample sample;
    if (!sample.launch(false)) return false;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int w=std::min(1280L,(work.right-work.left)/2);
    const int h=std::min(800L,(work.bottom-work.top)/2);
    POINT center{(work.right+work.left)/2,(work.bottom+work.top)/2};
    if (!SetWindowPos(sample.hwnd,nullptr,center.x-w/2,center.y-h/2,w,h,SWP_NOACTIVATE|SWP_NOZORDER))
        return false;
    DwmFlush();
    Surface view(overlay,false);
    if (FAILED(view.open(sample.hwnd))) return false;
    auto pump=[&] {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.hwnd==overlay && msg.message==frameReady) {
                if (FAILED(view.refresh(true))) return false;
            } else DispatchMessageW(&msg);
        }
        return true;
    };
    for (int i=0;i<400 && !view.ready();++i) {
        if (!pump()) return false;
        Sleep(10);
    }
    if (!view.ready()) return false;
    printf("%dx%d, 96 updates per path. Elapsed ms through submit, DwmFlush outside timing.\n",w,h);
    auto measure=[&](const char* label,Gesture mode,POINT shift,int range) {
        view.upright();
        view.offset(xy(shift));
        if (view.refresh(false)!=S_OK) return false;
        if (mode!=Gesture::None) view.begin(mode,center);
        std::array<double,96> times{},inputTimes{},submitTimes{};
        int redraws=0;
        for (int i=0;i<int(times.size());++i) {
            if (FAILED(DwmFlush()) || !pump()) return false;
            const int dx=int(std::lround(range*std::sin((i+1)*6.283185307179586/48)));
            const auto start=Clock::now();
            if (mode==Gesture::None) view.zoom((i+12)%48<24?30:-30);
            else view.drag({center.x+dx,center.y},GetTickCount());
            const auto afterInput=Clock::now();
            if (view.dirty()) {
                if (view.refresh(false)!=S_OK) return false;
                ++redraws;
            }
            const auto end=Clock::now();
            inputTimes[i]=std::chrono::duration<double,std::milli>(afterInput-start).count();
            submitTimes[i]=std::chrono::duration<double,std::milli>(end-afterInput).count();
            times[i]=std::chrono::duration<double,std::milli>(end-start).count();
        }
        view.end();
        std::sort(times.begin(),times.end());
        std::sort(inputTimes.begin(),inputTimes.end());
        std::sort(submitTimes.begin(),submitTimes.end());
        printf("%-8s redraws=%2d total p50=%6.3f p95=%6.3f max=%6.3f over8ms=%d\n",
            label,redraws,times[47],times[91],times.back(),
            int(std::count_if(times.begin(),times.end(),[](double ms){return ms>8;})));
        printf("         input p50=%6.3f p95=%6.3f max=%6.3f  submit p50=%6.3f p95=%6.3f max=%6.3f\n",
            inputTimes[47],inputTimes[91],inputTimes.back(),
            submitTimes[47],submitTimes[91],submitTimes.back());
        return view.check()==S_OK;
    };
    return measure("move",Gesture::Move,{},100) &&
           measure("edge",Gesture::Move,{work.right-center.x-w/4,0},100) &&
           measure("roll",Gesture::Roll,{},176) &&
           measure("tilt",Gesture::Tilt,{},206) &&
           measure("zoom",Gesture::None,{},0);
}

int wmain(int argc,wchar_t** argv) {
    if (argc>1 && !wcscmp(argv[1],L"--guard"))
        return guardMain(wcsstr(GetCommandLineW(),L"--guard "));
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    HWND overlay=CreateWindowExW(overlayStyle,L"STATIC",nullptr,WS_POPUP,0,0,4,4,
                                 nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    bool ok=overlay && run(overlay);
    if (overlay) DestroyWindow(overlay);
    RoUninitialize();
    return ok?0:1;
}
