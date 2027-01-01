#include "app/config.h"
#include "app/system.h"
#include <roapi.h>
#include <cstdio>
using namespace spin;
int wmain(int argc,wchar_t** argv) {
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    const auto error=loadSettings();
    if (argc==2) {
        const bool defaults=settings.keys==3 && settings.hoverMs==150 && settings.collapseMs==300 &&
            settings.edgeWidth==112 && settings.magnetic && settings.centerMove && settings.blacklist.empty();
        const bool valid=!wcscmp(argv[1],L"defaults");
        const bool ok=defaults && (valid?error.empty():error.find(argv[1])!=std::wstring::npos);
        if (!ok) std::printf("Expected %ls, loaded=%d defaults=%d\n",argv[1],error.empty(),defaults);
        RoUninitialize();
        return ok?0:1;
    }
    const bool ok=error.empty() && settings.keys==20 && settings.modifier()==L"Win+CapsLock" &&
        settings.modifier(L" + ")==L"Win + CapsLock" && settings.hoverMs==270 &&
        settings.collapseMs==100 && settings.edgeWidth==84 && !settings.centerMove &&
        !settings.magnetic && settings.blacklist.size()==1;
    HWND h=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    const bool blacklist=h && excluded(h);
    settings.blacklist.clear();
    const bool allow=h && !excluded(h,true);
    if (h) DestroyWindow(h);
    RoUninitialize();
    std::printf("JSON settings=%d, process exclusion=%d, integrity=%d\n",ok,blacklist,allow);
    return ok && blacklist && allow ? 0 : 1;
}
