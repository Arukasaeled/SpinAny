#include "app/config.h"
#include "app/system.h"
#include <roapi.h>
#include <cstdio>
using namespace spin;
int wmain(int argc,wchar_t** argv) {
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    Settings candidate;
    candidate.keys=64;
    candidate.hoverMs=1200;
    candidate.edgeWidth=280;
    candidate.zoomPercent=37;
    candidate.blacklist={L"previous.exe"};
    const auto error=readSettings(candidate);
    const bool isolated=settings.keys==3 && settings.hoverMs==150 && settings.collapseMs==300 &&
        settings.edgeWidth==112 && settings.zoomPercent==12 && settings.magnetic &&
        settings.centerMove && settings.zoomAtCursor && settings.blacklist.empty();
    if (argc==2) {
        const bool defaults=candidate.keys==3 && candidate.hoverMs==150 && candidate.collapseMs==300 &&
            candidate.edgeWidth==112 && candidate.zoomPercent==12 && candidate.magnetic &&
            candidate.centerMove && candidate.zoomAtCursor && candidate.blacklist.empty();
        const bool lowZoom=!wcscmp(argv[1],L"zoom-low");
        const bool unchanged=candidate.keys==64 && candidate.hoverMs==1200 && candidate.edgeWidth==280 &&
            candidate.zoomPercent==37 && candidate.blacklist.size()==1 &&
            candidate.blacklist[0]==L"previous.exe";
        const bool valid=!wcscmp(argv[1],L"defaults");
        const bool ok=isolated && (lowZoom ? error.empty() && candidate.zoomPercent==2 :
            valid ? error.empty() && defaults : unchanged && error.find(argv[1])!=std::wstring::npos);
        if (!ok) std::printf("Expected %ls, loaded=%d defaults=%d unchanged=%d\n",
            argv[1],error.empty(),defaults,unchanged);
        RoUninitialize();
        return ok?0:1;
    }
    settings=std::move(candidate);
    const bool ok=isolated && error.empty() && settings.keys==20 && settings.modifier()==L"Win+CapsLock" &&
        settings.modifier(L" + ")==L"Win + CapsLock" && settings.hoverMs==270 &&
        settings.collapseMs==100 && settings.edgeWidth==84 && settings.zoomPercent==50 && !settings.centerMove &&
        !settings.zoomAtCursor && !settings.magnetic && settings.blacklist.size()==1;
    HWND h=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    const bool blacklist=h && excluded(h);
    settings.blacklist.clear();
    const bool allow=h && !excluded(h,true);
    if (h) DestroyWindow(h);
    RoUninitialize();
    std::printf("JSON settings=%d, process exclusion=%d, integrity=%d\n",ok,blacklist,allow);
    return ok && blacklist && allow ? 0 : 1;
}
