// Run the controller on a private desktop, with a controllable shell state.
#include <windows.h>
#include <shellapi.h>
#include "ui/menu.h"
#include "../integration/sample.h"
namespace {
QUERY_USER_NOTIFICATION_STATE shellState=QUNS_ACCEPTS_NOTIFICATIONS;
unsigned registrations{},failures{};
ULONGLONG hintTime=1000;
unsigned hintPositions{};
HWND hintWindow{};
BOOL positionHint(HWND window,HWND after,int x,int y,int width,int height,UINT flags) {
    hintWindow=window;
    ++hintPositions;
    return SetWindowPos(window,after,x,y,width,height,flags);
}
std::wstring notification;
BOOL testTrayIcon(DWORD message,PNOTIFYICONDATAW data) {
    if (message==NIM_ADD) return ++registrations>failures;
    if (message==NIM_MODIFY && (data->uFlags&NIF_INFO)) notification=data->szInfo;
    return TRUE;
}
UINT inspectCommand{};
bool sawMenu{},hasCommand{};
BOOL testTrackPopup(HMENU menu,UINT flags,int x,int y,HWND owner,LPTPMPARAMS params) {
    if (!inspectCommand) return TrackPopupMenuEx(menu,flags,x,y,owner,params);
    // TPM_NONOTIFY suppresses WM_INITMENUPOPUP. Inspect the real HMENU at
    // presentation time and choose the requested command without global input.
    sawMenu=true;
    const auto state=GetMenuState(menu,inspectCommand,MF_BYCOMMAND);
    hasCommand=state!=UINT(-1) && !(state&(MF_DISABLED|MF_GRAYED));
    return hasCommand?inspectCommand:0;
}
HRESULT testNotificationState(QUERY_USER_NOTIFICATION_STATE* state) {
    *state=shellState;
    return S_OK;
}
}
#define GetTickCount64() hintTime
#define SetWindowPos positionHint
#include "ui/hint.h"
#undef SetWindowPos
#undef GetTickCount64
#define TrackPopupMenuEx testTrackPopup
#include "ui/menu.cpp"
#undef TrackPopupMenuEx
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

bool verifyHints(HWND app) {
    using namespace spin;
    Hint preview;
    Surface panel(app);
    preview.angle(panel,Gesture::Roll);
    BYTE initial{},released{};
    const bool started=hintWindow && GetLayeredWindowAttributes(hintWindow,nullptr,&initial,nullptr);
    hintTime+=16;
    preview.release();
    hintTime+=16;
    preview.fade();
    const bool smooth=started && GetLayeredWindowAttributes(hintWindow,nullptr,&released,nullptr) &&
        released>0 && released<initial;
    hintTime+=120;
    preview.fade();
    const bool hidden=!IsWindowVisible(hintWindow);

    constexpr Bounds area{0,0,300,200};
    hintPositions=0;
    for (int i=0;i<100;++i) {
        preview.preview(area,0,112);
        hintTime+=4;
    }
    const unsigned stationary=hintPositions;
    preview.preview(area,1,96);
    RECT r{};
    const bool moved=GetWindowRect(hintWindow,&r) && r.left==204 && r.right==300;
    preview.hide();
    preview.preview(area,1,96);
    const bool visible=IsWindowVisible(hintWindow)!=FALSE;
    preview.close();
    std::printf("Angle fade %u -> %u, stationary preview placements=%u, moved=%d, shown again=%d\n",
        unsigned(initial),unsigned(released),stationary,moved,visible);
    return smooth && hidden && stationary==1 && moved && visible;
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

bool choose(spin::MenuOrigin origin,UINT id,bool expected=true) {
    sawMenu=hasCommand=false;
    inspectCommand=id;
    spin::menu(origin,{40,80});
    inspectCommand=0;
    return sawMenu && hasCommand==expected;
}

bool verifyManualPause(HWND app) {
    using namespace spin;
    const auto toggle=[] { SendMessageW(controller,WM_COMMAND,pauseId,0); };
    const bool available=choose(MenuOrigin::Tray,pauseId);
    foreground(app);
    const bool held=manualPause && paused && wcsstr(icon.szTip,productLabel) && wcsstr(icon.szTip,L"暂停");
    shellState=QUNS_RUNNING_D3D_FULL_SCREEN;
    foreground(app);
    const bool blocked=choose(MenuOrigin::Guide,pauseId) && !manualPause && paused &&
        choose(MenuOrigin::Tray,pauseId,false);
    shellState=QUNS_ACCEPTS_NOTIFICATIONS;
    foreground(app);
    const bool resumed=!paused && wcsstr(icon.szTip,productLabel) && !wcsstr(icon.szTip,L"暂停");
    toggle();
    settings.blacklist={L"display_test.exe"};
    foreground(app);
    // A manual pause must survive switching back to an allowed app.
    settings.blacklist.clear();
    foreground(app);
    const bool independent=manualPause && paused;
    toggle();
    std::printf("Manual pause menu=%d held=%d, full-screen respected=%d, resumed=%d, independent=%d\n",
        available,held,blocked,resumed,independent);
    return available && held && blocked && resumed && independent && !paused && !manualPause;
}

bool verifyReload(HWND app) {
    using namespace spin;
    // display.ps1 runs this executable beside a private config.json.
    settings.blacklist={L"display_test.exe"};
    foreground(app);
    const bool excludedBefore=paused;
    showHelp(controller,nullptr,false);
    const HWND guide=GetWindow(controller,GW_ENABLEDPOPUP);
    if (!guide || guide==controller) return false;
    UpdateWindow(guide);
    notification.clear();
    const bool reloaded=choose(MenuOrigin::Guide,reloadId);
    const bool updated=!paused && settings.keys==12 && settings.edgeWidth==160 && settings.zoomPercent==20 &&
        !settings.zoomAtCursor && !settings.magnetic &&
        wcsstr(icon.szTip,L"Win+Shift") && notification.find(L"Win + Shift")!=std::wstring::npos;
    const bool keptGuide=IsWindowVisible(guide) && GetUpdateRect(guide,nullptr,FALSE);
    hideHelp();
    command(pauseId,nullptr);
    const bool manual=choose(MenuOrigin::Tray,reloadId) && manualPause && paused;
    command(pauseId,nullptr);
    settings=Settings{};
    setMouseModifiers(settings.keys);
    foreground(app);
    std::printf("Reload after exclusion=%d, menu=%d, new binding and tip=%d, guide=%d, manual pause kept=%d\n",
        excludedBefore,reloaded,updated,keptGuide,manual);
    return excludedBefore && reloaded && updated && keptGuide && manual;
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

bool verifyGravityWorkArea() {
    using namespace spin;
    const HWND panel=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!panel) return false;
    // No capture or system settings changes. Use the real notification
    // handler to wake a view after it has stopped at its monitor's floor.
    views.push_back(std::make_unique<Surface>(panel));
    auto& card=*views.back();
    card.experiment(Effect::Gravity);
    for (int i=0;i<600 && card.motion().awake();++i) card.tick(.016,{},false,false);
    const bool asleep=!card.motion().awake();
    SendMessageW(controller,WM_SETTINGCHANGE,SPI_SETWORKAREA,0);
    const bool awake=card.motion().awake();
    restoreAll();
    std::printf("Gravity settled=%d, woke on work-area change=%d\n",asleep,awake);
    return asleep && awake;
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

bool verifyLiveReload() {
    using namespace spin;
    Sample sample;
    if (!sample.launch(false)) return false;
    Sample second;
    const auto style=GetWindowLongW(sample.hwnd,GWL_EXSTYLE);
    auto* first=add(sample.hwnd);
    const auto until=GetTickCount64()+4000;
    while (first && bySource(sample.hwnd)==first && !first->ready() && GetTickCount64()<until) {
        MsgWaitForMultipleObjects(0,nullptr,FALSE,40,QS_ALLINPUT);
        MSG message{};
        while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
    }
    auto verifyWheel=[&](Surface& view,double factor,std::optional<Point> center={}) {
        const auto plane=view.plane();
        const auto screen=plane.project({.31,.62});
        const POINT pointer{std::lround(screen.x),std::lround(screen.y)};
        const Point origin=xy(pointer);
        Point uv{};
        if (!plane.pick(origin,uv)) return false;
        const Point marker{.67,.45};
        const Point anchor=center.value_or(origin);
        auto matches=[&](const Plane& result,double scale) {
            for (Point probe:{uv,marker}) {
                const auto before=plane.project(probe);
                const Point expected{std::lerp(anchor.x,before.x,scale),
                                     std::lerp(anchor.y,before.y,scale)};
                const auto actual=result.project(probe);
                if (std::hypot(actual.x-expected.x,actual.y-expected.y)>=1e-6) return false;
            }
            return true;
        };
        auto send=[&](short delta) {
            SendMessageW(controller,wheelZoom,reinterpret_cast<WPARAM>(view.overlay()),
                         wheelZoomParams(pointer,delta));
        };
        send(120);
        const bool grew=matches(view.plane(),factor);
        send(-120);
        return grew && matches(view.plane(),1);
    };
    bool orbitMenu=false,railMenu=false,single=false,fan=false,centered=false,kept=false,originalVisible=false;
    if (first && bySource(sample.hwnd)==first && first->ready()) {
        const UINT orbitId=effectBase+UINT(Effect::Orbit);
        const bool listed=choose(MenuOrigin::View,orbitId);
        const bool activated=first->motion().effect()==Effect::Orbit;
        const bool stopped=choose(MenuOrigin::View,orbitId) && first->motion().effect()==Effect::None;
        orbitMenu=listed && activated && stopped;
        auto* secondView=second.launch(false)?add(second.hwnd):nullptr;
        const auto secondUntil=GetTickCount64()+4000;
        while (secondView && bySource(second.hwnd)==secondView && !secondView->ready() &&
               GetTickCount64()<secondUntil) {
            MsgWaitForMultipleObjects(0,nullptr,FALSE,40,QS_ALLINPUT);
            MSG message{};
            while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
        }
        const bool twoReady=secondView && secondView->ready() && first->ready();
        if (twoReady) { select(first); showPending(); }
        const bool listedSoloRail=choose(MenuOrigin::View,arcRailId);
        const bool soloEnabled=twoReady && layout.kind()==Arrangement::Free && arcRail.enabled() &&
            railCards.size()==2 && first->visible() && !first->stageHidden() &&
            secondView->stageHidden() && !secondView->visible();
        const bool soloClosed=choose(MenuOrigin::View,arcRailId);
        showPending();
        const bool soloDisable=soloClosed && layout.kind()==Arrangement::Free && !arcRail.enabled() &&
            first->visible() && secondView->visible() && !first->stageHidden() && !secondView->stageHidden();
        if (twoReady) {
            arrange(Arrangement::Fan,*first);
            showPending();
        }
        const bool activeGroup=twoReady && layout.kind()==Arrangement::Fan &&
            layout.cards().size()==2 && first->visible() && secondView->visible();
        const bool listedRail=choose(MenuOrigin::View,arcRailId);
        const bool enabled=twoReady && arcRail.enabled() && railCards.size()==2 &&
            railCards[0].source==sample.hwnd && railCards[1].source==second.hwnd &&
            activeGroup && first->visible() && secondView->visible();
        auto* proxy=enabled?find(railCards.front().view):nullptr;
        auto* otherProxy=enabled?find(railCards.back().view):nullptr;
        const bool shared=proxy && otherProxy && proxy->ready() && otherProxy->ready() &&
            proxy->grouped() && proxy->visible() && proxy->source()==sample.hwnd &&
            otherProxy->source()==second.hwnd &&
            (GetWindowLongW(proxy->overlay(),GWL_EXSTYLE)&WS_EX_TOPMOST);
        for (int i=0;i<9;++i) {
            arcRail.pointer(true,false,.02);
            if (arcRail.tick(.016).changed) applyArcRail();
        }
        for (int i=0;i<40;++i) if (arcRail.tick(.016).changed) applyArcRail();
        showPending();
        RECT proxyRect{};
        const bool opened=arcRail.expanded() && proxy && otherProxy && proxy->visible() && otherProxy->visible() &&
            GetWindowRect(proxy->overlay(),&proxyRect) && proxyRect.left>=railWork.left &&
            proxyRect.right<=railWork.right;
        SendMessageW(otherProxy->overlay(),pointerBase+WM_LBUTTONDOWN,0,0);
        showPending();
        const bool clicked=current==secondView->overlay() && arcRail.focus()==1 &&
            secondView->visible() && first->visible() && !secondView->stageHidden();
        RECT otherRect{};
        GetWindowRect(otherProxy->overlay(),&otherRect);
        const POINT wheelAt{(otherRect.left+otherRect.right)/2,(otherRect.top+otherRect.bottom)/2};
        SendMessageW(controller,wheelZoom,reinterpret_cast<WPARAM>(otherProxy->overlay()),
                     wheelZoomParams(wheelAt,120));
        bool snapped=false;
        for (int i=0;i<180;++i) {
            const auto update=arcRail.tick(1./60);
            if (update.changed) applyArcRail();
            if (update.settledFocus && *update.settledFocus<railCards.size()) {
                snapped=*update.settledFocus==0;
                const HWND source=railCards[*update.settledFocus].source;
                auto* active=bySource(source);
                if (active && (!find(current) || find(current)->source()!=source)) select(active);
            }
        }
        const bool wheel=snapped && arcRail.focus()==0;
        disband();
        showPending();
        const bool soloStage=layout.kind()==Arrangement::Free && first->visible() &&
            secondView->stageHidden() && !secondView->visible();
        SendMessageW(otherProxy->overlay(),pointerBase+WM_LBUTTONDOWN,0,0);
        showPending();
        const bool soloSwitch=current==secondView->overlay() && secondView->visible() &&
            first->stageHidden() && !first->visible();
        select(first);
        arrange(Arrangement::Fan,*first);
        showPending();
        const bool fanRestored=layout.kind()==Arrangement::Fan && first->visible() &&
            secondView->visible() && !first->stageHidden() && !secondView->stageHidden();
        disband();
        showPending();
        const bool soloRestored=layout.kind()==Arrangement::Free && first->visible() &&
            secondView->stageHidden() && !secondView->visible();
        release(second.hwnd);
        const bool releaseKeptRail=arcRail.enabled() && railCards.size()==1 &&
            railCards.front().source==sample.hwnd && views.size()==2;
        const bool closedByMenu=choose(MenuOrigin::View,arcRailId);
        const bool removed=!arcRail.enabled() && railCards.empty() && views.size()==1 && first->visible();
        railMenu=listedSoloRail && soloEnabled && soloDisable && listedRail && enabled && shared && opened &&
            clicked && wheel && soloStage && soloSwitch && fanRestored && soloRestored && releaseKeptRail &&
            closedByMenu && removed;
        std::printf("Arc rail free enable=%d solo=%d disable restore=%d fan enable=%d two live proxies=%d "
            "fan stage kept=%d expanded and clipped=%d "
            "click=%d wheel snap=%d solo stage=%d solo switch=%d fan restored=%d solo restored=%d "
            "source removal=%d toggled off=%d\n",
            listedSoloRail,soloEnabled,soloDisable,listedRail,shared,activeGroup&&enabled,opened,clicked,wheel,
            soloStage,soloSwitch,fanRestored,soloRestored,releaseKeptRail,closedByMenu && removed);
        single=verifyWheel(*first,1.12);
    }
    if (single && add(nullptr,first)) {
        const auto work=workArea(first->motion().place.center);
        const Point center{(work.left+work.right)*.5,(work.top+work.bottom)*.5};
        arrange(Arrangement::Fan,*first);
        showPending();
        const auto cards=layout.cards();
        const bool fanCount=cards.size()==2;
        const bool fanVisible=fanCount && cards[0]->visible() && cards[1]->visible();
        const bool fanWheel=fanVisible && verifyWheel(*cards[0],1.12);
        fan=fanCount && fanVisible && fanWheel;
        std::printf("Fan after rail cleanup count=%d visible=%d wheel=%d layout=%d\n",
            fanCount,fanVisible,fanWheel,int(layout.kind()));
        SendMessageW(controller,WM_COMMAND,reloadId,0);
        kept=settings.keys==12 && layout.kind()==Arrangement::Fan && cards.size()==2 &&
            layout.cards()==cards && cards[0]->visible() && cards[1]->visible() &&
            GetPropW(sample.hwnd,L"SpinAny.Veil");
        centered=kept && !settings.zoomAtCursor && verifyWheel(*cards[0],1.2,center);
        Settings next=settings;
        next.blacklist={L"fixture.exe"};
        applySettings(std::move(next));
        const bool noViews=views.empty() && layout.kind()==Arrangement::Free;
        const bool noVeil=!GetPropW(sample.hwnd,L"SpinAny.Veil");
        const bool shown=IsWindowVisible(sample.hwnd)!=FALSE;
        const auto restoredStyle=GetWindowLongW(sample.hwnd,GWL_EXSTYLE);
        originalVisible=noViews && noVeil && shown && restoredStyle==style;
        std::printf("Orbit reload release views=%d veil=%d shown=%d style=%08lx/%08lx\n",
            noViews,noVeil,shown,restoredStyle,style);
    }
    restoreAll();
    std::printf("Orbit menu activated and stopped=%d; wheel pointer anchored single view=%d and fan=%d, "
        "fan used center and new sensitivity after reload=%d\n",orbitMenu,single,fan,centered);
    std::printf("Live reload kept both fan views=%d, new exclusion restored original=%d\n",kept,originalVisible);
    return orbitMenu && railMenu && single && fan && centered && kept && originalVisible;
}

bool verify(bool live=false) {
    using namespace spin;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=controlProc;
    wc.lpszClassName=controlClass;
    if (!RegisterClassW(&wc)) return false;
    controller=CreateWindowW(controlClass,L"SpinAny",WS_POPUP,0,0,1,1,
        nullptr,nullptr,wc.hInstance,nullptr);
    if (live) {
        wc.lpfnWndProc=planeProc;
        wc.lpszClassName=overlayClass;
        if (!controller || !RegisterClassW(&wc)) return false;
        spare=makeOverlay();
        const bool ok=spare && verifyLiveReload();
        if (spare) DestroyWindow(spare);
        DestroyWindow(controller);
        return ok;
    }
    const auto app=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,
        nullptr,nullptr,wc.hInstance,nullptr);
    if (!controller || !app) return false;
    const bool hints=verifyHints(app);
    const bool trayStartup=verifyTrayStartup();
    const bool recoveryControls=verifyPausedControls(app);
    const bool manual=verifyManualPause(app);
    const bool reloaded=verifyReload(app);
    const bool fullScreenRecovery=verifyFullScreenRecovery(app);
    const bool gravity=verifyGravityWorkArea();
    const bool displayChange=verifyPopupChange(PopupChange::Display);
    const bool viewRemoval=verifyPopupChange(PopupChange::RemoveView);
    DestroyWindow(app);
    DestroyWindow(controller);
    return hints && trayStartup && recoveryControls && manual && reloaded && fullScreenRecovery &&
        gravity && displayChange && viewRemoval;
}
}

int wmain(int argc,wchar_t** argv) {
    if (argc>1 && !wcscmp(argv[1],L"--guard"))
        return spin::guardMain(wcsstr(GetCommandLineW(),L"--guard "));
    if (argc==2 && !wcscmp(argv[1],L"--live-reload")) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
        const bool passed=verify(true);
        RoUninitialize();
        return passed?0:1;
    }
    wchar_t name[64]{};
    swprintf_s(name,L"SpinAny.DisplayTest.%lu",GetCurrentProcessId());
    HDESK desktop{};
    bool passed{};
    std::thread driver([&] {
        desktop=CreateDesktopW(name,nullptr,nullptr,0,
            DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS,nullptr);
        if (!desktop) std::printf("Could not create private test desktop (%lu).\n",GetLastError());
        else if (SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {
            passed=verify();
            RoUninitialize();
        }
    });
    driver.join();
    if (desktop) CloseDesktop(desktop);
    return passed?0:1;
}
