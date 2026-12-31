// Exercise the controller's real popup loop on a private desktop.
#include "../src/main.cpp"
#include <cstdio>
#include <thread>

namespace {
bool notified{}, timedOut{}, inMenu{}, restored{};
HWND overlay;

void CALLBACK changeDisplay(HWND hwnd,UINT,UINT_PTR id,DWORD) {
    KillTimer(hwnd,id);
    GUITHREADINFO info{sizeof info};
    inMenu=GetGUIThreadInfo(GetCurrentThreadId(),&info) && (info.flags&GUI_POPUPMENUMODE);
    SendMessageW(hwnd,WM_DISPLAYCHANGE,32,MAKELPARAM(1280,720));
    restored=spin::views.empty() && !IsWindow(overlay);
    notified=true;
}

void CALLBACK cancelPopup(HWND hwnd,UINT,UINT_PTR id,DWORD) {
    KillTimer(hwnd,id);
    timedOut=true;
    EndMenu();
}

bool verifyPausedControls(HWND app) {
    using namespace spin;
    const auto keepsPause=[app](HWND temporaryForeground,bool switched) {
        settings.blacklist={L"display_test.exe"};
        foreground(app);
        const bool entered=paused;
        settings.blacklist.clear();
        foreground(temporaryForeground,switched);
        return entered && paused;
    };
    // Resolve the actual guide's root owner, as Windows does after activation.
    showHelp(controller,nullptr,false);
    const auto guide=GetWindow(controller,GW_ENABLEDPOPUP);
    const bool stayedInGuide=guide && guide!=controller && keepsPause(guide,true);
    const bool stayedInPopup=keepsPause(controller,false);
    const bool stayedBetweenWindows=keepsPause(nullptr,true);
    hideHelp();
    foreground(app);
    std::printf("Pause kept with guide=%d, popup owner=%d, no foreground=%d, resumed=%d\n",
        stayedInGuide,stayedInPopup,stayedBetweenWindows,!paused);
    return stayedInGuide && stayedInPopup && stayedBetweenWindows && !paused;
}

bool verify() {
    using namespace spin;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=controlProc;
    wc.lpszClassName=controlClass;
    if (!RegisterClassW(&wc)) return false;
    controller=CreateWindowW(controlClass,L"SpinAny",WS_POPUP,0,0,1,1,
        nullptr,nullptr,wc.hInstance,nullptr);
    overlay=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
        nullptr,nullptr,wc.hInstance,nullptr);
    if (!controller || !overlay) return false;
    const bool recoveryControls=verifyPausedControls(overlay);
    // An entry waiting for a first capture frame is sufficient to show
    // the menu's recovery action without requiring GPU capture.
    views.push_back(std::make_unique<Surface>(overlay));
    const bool armed=SetTimer(controller,10,30,changeDisplay) &&
        SetTimer(controller,11,1000,cancelPopup);
    if (armed) menu(MenuOrigin::Guide,{40,80});
    KillTimer(controller,10);
    KillTimer(controller,11);
    if (!views.empty()) restoreAll();
    DestroyWindow(controller);
    std::printf("Display change received=%d, popup active at delivery=%d, "
        "view released=%d, fallback timeout=%d\n",notified,inMenu,restored,timedOut);
    return recoveryControls && armed && notified && inMenu && restored && !timedOut;
}
}

int main() {
    wchar_t name[64]{};
    swprintf_s(name,L"SpinAny.DisplayTest.%lu",GetCurrentProcessId());
    HDESK desktop{};
    bool passed{};
    std::thread driver([&] {
        desktop=CreateDesktopW(name,nullptr,nullptr,0,
            DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS,nullptr);
        if (desktop) passed=verify();
        else std::printf("Could not create private test desktop (%lu).\n",GetLastError());
    });
    driver.join();
    if (desktop) CloseDesktop(desktop);
    return passed?0:1;
}
