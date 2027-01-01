#include "app/config.h"
#include "app/system.h"
#include <roapi.h>
#include <cstdio>
using namespace spin;
int main() {
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    const bool ok=loadSettings() && settings.keys==20 && settings.modifier()==L"Win+CapsLock" &&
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
