// Run the controller on a private desktop, with a controllable shell state.
#include <windows.h>
#include <shellapi.h>
namespace {
QUERY_USER_NOTIFICATION_STATE shellState=QUNS_ACCEPTS_NOTIFICATIONS;
HRESULT testNotificationState(QUERY_USER_NOTIFICATION_STATE* state) {
    *state=shellState;
    return S_OK;
}
}
#define SHQueryUserNotificationState testNotificationState
#include "../src/main.cpp"
#undef SHQueryUserNotificationState
#include <cstdio>
#include <thread>

namespace {
enum class PopupChange { Display, RemoveView };
PopupChange popupChange{};
bool notified{}, timedOut{}, inMenu{}, restored{};
HWND overlay;

void CALLBACK changeWhilePopup(HWND hwnd,UINT,UINT_PTR id,DWORD) {
    KillTimer(hwnd,id);
    GUITHREADINFO info{sizeof info};
    inMenu=GetGUIThreadInfo(GetCurrentThreadId(),&info) && (info.flags&GUI_POPUPMENUMODE);
    if (popupChange==PopupChange::Display) {
        SendMessageW(hwnd,WM_DISPLAYCHANGE,32,MAKELPARAM(1280,720));
        restored=spin::views.empty() && !IsWindow(overlay);
    } else {
        spin::removeView(overlay);
        restored=spin::views.size()==1 && !IsWindow(overlay);
    }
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

bool verifyFullScreenRecovery(HWND app) {
    using namespace spin;
    shellState=QUNS_RUNNING_D3D_FULL_SCREEN;
    foreground(app);
    const bool entered=paused && views.empty();
    shellState=QUNS_ACCEPTS_NOTIFICATIONS;

    // Pump the real controller timer without posting a foreground event.
    const auto start=GetTickCount64();
    while (paused && GetTickCount64()-start<2500) {
        MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_TIMER);
        MSG msg{};
        if (PeekMessageW(&msg,controller,WM_TIMER,WM_TIMER,PM_REMOVE)) DispatchMessageW(&msg);
    }
    const bool resumed=!paused;
    const bool timerStopped=!KillTimer(controller,checkTimer);
    // Ending full-screen must not clear a separate exclusion while the guide
    // or an empty foreground temporarily stands in for the excluded app.
    settings.blacklist={L"display_test.exe"};
    shellState=QUNS_RUNNING_D3D_FULL_SCREEN;
    foreground(app);
    shellState=QUNS_ACCEPTS_NOTIFICATIONS;
    foreground(nullptr,false);
    const bool keptExclusion=paused;
    settings.blacklist.clear();
    foreground(app);
    std::printf("Full-screen pause without views=%d, resumed by timer=%d, timer stopped=%d, "
        "kept independent exclusion=%d\n",entered,resumed,timerStopped,keptExclusion);
    return entered && resumed && timerStopped && keptExclusion && !paused;
}

bool verifyPopupChange(PopupChange change) {
    using namespace spin;
    popupChange=change;
    notified=timedOut=inMenu=restored=false;
    overlay=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!overlay) return false;
    // Entries waiting for a first capture frame are sufficient to show
    // the menu's recovery action without requiring GPU capture.
    if (change==PopupChange::RemoveView) {
        HWND other=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
            nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!other) { DestroyWindow(overlay); return false; }
        views.push_back(std::make_unique<Surface>(other));
    }
    views.push_back(std::make_unique<Surface>(overlay));
    const bool armed=SetTimer(controller,10,30,changeWhilePopup) &&
        SetTimer(controller,11,1000,cancelPopup);
    if (armed) menu(MenuOrigin::Guide,{40,80});
    KillTimer(controller,10);
    KillTimer(controller,11);
    if (!views.empty()) restoreAll();
    std::printf("%s received=%d, popup active at delivery=%d, "
        "released expected views=%d, fallback timeout=%d\n",
        change==PopupChange::Display?"Display change":"View removal",notified,inMenu,restored,timedOut);
    return armed && notified && inMenu && restored && !timedOut;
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
    const auto app=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
        nullptr,nullptr,wc.hInstance,nullptr);
    if (!controller || !app) return false;
    const bool recoveryControls=verifyPausedControls(app);
    const bool fullScreenRecovery=verifyFullScreenRecovery(app);
    const bool displayChange=verifyPopupChange(PopupChange::Display);
    const bool viewRemoval=verifyPopupChange(PopupChange::RemoveView);
    DestroyWindow(app);
    DestroyWindow(controller);
    return recoveryControls && fullScreenRecovery && displayChange && viewRemoval;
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
