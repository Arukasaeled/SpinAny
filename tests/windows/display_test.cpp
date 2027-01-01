// Run the controller on a private desktop, with a controllable shell state.
#include <windows.h>
#include <shellapi.h>
namespace {
QUERY_USER_NOTIFICATION_STATE shellState=QUNS_ACCEPTS_NOTIFICATIONS;
unsigned registrations{},failures{};
BOOL testTrayIcon(DWORD message,PNOTIFYICONDATAW) {
    if (message==NIM_ADD) return ++registrations>failures;
    return TRUE;
}
HRESULT testNotificationState(QUERY_USER_NOTIFICATION_STATE* state) {
    *state=shellState;
    return S_OK;
}
}
#define SHQueryUserNotificationState testNotificationState
#define Shell_NotifyIconW testTrayIcon
#include "app/main.cpp"
#undef Shell_NotifyIconW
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

bool verifyTrayStartup() {
    using namespace spin;
    // Only Shell_NotifyIconW is simulated. The controller waits on its real
    // message queue and must stop the timer once registration succeeds.
    failures=1;
    const bool retried=waitForTray() && registrations==2 && !KillTimer(controller,trayTimer);
    registrations=0;
    explorerRestart=WM_APP+101;
    const bool restarted=PostMessageW(controller,explorerRestart,0,0) && waitForTray() &&
        registrations==2 && !KillTimer(controller,trayTimer);
    explorerRestart=0;
    registrations=0;
    failures=20;
    for (int i=0;i<10;++i) PostMessageW(controller,WM_TIMER,trayTimer,0);
    const bool expired=!waitForTray() && registrations==11 && !KillTimer(controller,trayTimer);
    std::printf("Tray startup timer=%d, taskbar announcement=%d, bounded failure=%d\n",retried,restarted,expired);
    return retried && restarted && expired;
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
    const bool trayStartup=verifyTrayStartup();
    const bool recoveryControls=verifyPausedControls(app);
    const bool fullScreenRecovery=verifyFullScreenRecovery(app);
    const bool displayChange=verifyPopupChange(PopupChange::Display);
    const bool viewRemoval=verifyPopupChange(PopupChange::RemoveView);
    DestroyWindow(app);
    DestroyWindow(controller);
    return trayStartup && recoveryControls && fullScreenRecovery && displayChange && viewRemoval;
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
