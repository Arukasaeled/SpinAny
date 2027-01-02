#include "ui/menu.h"
#include "scene/cube_faces.h"
#include "scene/arc_rail.h"
#include "system.h"
#include "ui/hint.h"
#include "input/mouse.h"
#include "ui/help.h"
#include "input/dock_hover.h"
#include "ui/tray.h"
#include <windowsx.h>
#include <shellapi.h>
#include <roapi.h>
#include <dwmapi.h>
#include <chrono>
#include <cwchar>
#include <optional>

namespace spin {
namespace {
constexpr wchar_t controlClass[]=L"SpinAny.Controller";
constexpr UINT trayEvent=WM_APP+4, openMenu=WM_APP+5;
constexpr UINT trayIconId=1;
constexpr UINT checkTimer=1,drawTimer=2,trayTimer=3;
constexpr UINT checkInterval=250;
HWND controller,spare,current,hovering,nativeView,waitingMenu;
UINT explorerRestart,clockInterval;
HANDLE drawClock;
UINT frameInterval=16;
NOTIFYICONDATAW icon{};
HICON appIcon;
using Clock=std::chrono::steady_clock;
Clock::time_point lastTick;
std::vector<std::unique_ptr<Surface>> views;
std::vector<HWND> temporary;
Layout layout;
struct RailCard { HWND source{}, view{}; ArcCardPose applied{}; };
std::vector<RailCard> railCards;
ArcRail arcRail;
Bounds railWork{};
bool menuOpen,quitting,paused,manualPause,excludedForeground,fullScreen;
HWND lastApp{};
std::optional<HWND> popupTarget;
bool popupInvalidated;
bool trayVersion4;
TrayRetry trayRetry;
enum class MenuOrigin { View, Guide, Tray };
Hint hint;
HWND activeExpandedHwnd;
struct {
    HWND view{};
    DockHover hover;
    HWND foregroundRoot{};
} expansion;
std::vector<HWND> recent;
constexpr UINT foregroundEvent=WM_APP+19, lostWindow=WM_APP+20;
void syncCards();
void syncArcRail();
void disableArcRail();
void focusRailSource(HWND source);
void enableArcRail(Surface& focus);
bool railView(HWND hwnd);
void syncRailStage();
void select(Surface* view,bool activate=true);
void collapseActive();
void foreground(HWND fg,bool switched=true);
void CALLBACK eventProc(HWINEVENTHOOK,DWORD event,HWND h,LONG object,LONG child,DWORD,DWORD) {
    if (!h || object!=OBJID_WINDOW || child!=CHILDID_SELF) return;
    if (event==EVENT_SYSTEM_FOREGROUND)
        PostMessageW(controller,foregroundEvent,0,0);
    else if (std::any_of(views.begin(),views.end(),[&](auto& v){ return v->source()==h; }))
        PostMessageW(controller,lostWindow,reinterpret_cast<WPARAM>(h),event);
}

struct Drag {
    HWND view{};
    POINT origin{};
    Gesture action{};
    bool moved{};
    bool pendingLayout{};
    POINT latest{};
} drag;

void setTrayTip() {
    const auto tip=std::wstring(productLabel)+L"  ·  "+(paused ? L"手势已暂停  ·  右击查看菜单" :
        settings.modifier()+L" 轻点右键打开菜单  ·  单击查看指南");
    wcsncpy_s(icon.szTip,tip.c_str(),_TRUNCATE);
}

void updateTrayTip() {
    setTrayTip();
    if (trayRetry.registered()) Shell_NotifyIconW(NIM_MODIFY,&icon);
}

bool addTray() {
    icon={};
    icon.cbSize=sizeof icon;
    icon.hWnd=controller;
    icon.uID=trayIconId;
    icon.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
    icon.uCallbackMessage=trayEvent;
    icon.hIcon=appIcon;
    setTrayTip();
    if (!Shell_NotifyIconW(NIM_ADD,&icon)) return false;
    icon.uVersion=NOTIFYICON_VERSION_4;
    trayVersion4=Shell_NotifyIconW(NIM_SETVERSION,&icon)!=FALSE;
    icon.uVersion=0;
    return true;
}

void registerTray() {
    trayRetry.restart(addTray());
    if (!trayRetry.pending()) KillTimer(controller,trayTimer);
    else if (!SetTimer(controller,trayTimer,TrayRetry::interval,nullptr)) trayRetry={};
}

bool waitForTray() {
    // At sign-in Explorer can lag behind startup apps. Keep processing
    // shutdown and TaskbarCreated, but install no hooks until the icon exists.
    registerTray();
    MSG message{};
    while (trayRetry.pending() && !quitting) {
        if (GetMessageW(&message,nullptr,0,0)<=0) return false;
        if (!helpMessage(message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return !quitting && trayRetry.registered();
}

POINT trayMenuPoint() {
    // WM_CONTEXTMENU does not guarantee an anchor in the v4 callback.
    NOTIFYICONIDENTIFIER target{sizeof target,controller,trayIconId,{}};
    RECT box{};
    if (trayVersion4 && SUCCEEDED(Shell_NotifyIconGetRect(&target,&box)))
        return {box.left+(box.right-box.left)/2,box.top};
    POINT p{};
    GetCursorPos(&p);
    return p;
}

void notice(const wchar_t* text) {
    auto n=icon;
    n.uFlags=NIF_INFO;
    n.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    wcscpy_s(n.szInfoTitle,L"SpinAny");
    wcsncpy_s(n.szInfo,text,_TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY,&n);
}

HWND makeOverlay() {
    HWND hwnd=CreateWindowExW(overlayStyle,overlayClass,L"SpinAny",WS_POPUP,
        0,0,4,4,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (hwnd) {
        DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(hwnd,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof corners);
    }
    return hwnd;
}
Surface* find(HWND hwnd) {
    if (hwnd) for (auto& v:views) if (v->overlay()==hwnd) return v.get();
    return nullptr;
}
Surface* bySource(HWND hwnd) {
    for (auto& v:views) if (v->source()==hwnd && v->primary()) return v.get();
    return nullptr;
}
bool transient(HWND hwnd) {
    return std::find(temporary.begin(),temporary.end(),hwnd)!=temporary.end() || railView(hwnd);
}
Surface* selected(bool underCursor=false) {
    if (underCursor) {
        POINT p{};
        if (GetCursorPos(&p)) {
            HWND hit=GetAncestor(WindowFromPoint(p),GA_ROOT);
            if (auto* v=find(hit)) return railView(hit)?bySource(v->source()):v;
            if (auto* v=bySource(hit)) return v;
        }
    }
    if (auto* v=find(current)) return v;
    for (auto it=views.rbegin();it!=views.rend();++it)
        if (!transient((*it)->overlay())) return it->get();
    return nullptr;
}

void schedule() {
    UINT interval=activeExpandedHwnd?32:arcRail.enabled()?32:0;
    if (paused || menuOpen || quitting) interval=0;
    else if (drag.pendingLayout || hint.fading() || arcRail.animating()) interval=frameInterval;
    else for (auto& v:views) {
        if (!v->ready() || v->peeking()) continue;
        if (v->dirty() || v->animating()) { interval=frameInterval; break; }
        if (!v->grouped() && v->motion().continuous()) interval=32;
    }
    if (interval==clockInterval) return;
    if (interval) {
        // After a frame, the next mouse sample should wait only the remainder
        // of the display interval, not another full interval plus draw time.
        const auto now=Clock::now();
        const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(now-lastTick).count();
        const UINT delay=interval==frameInterval && drag.view ?
            UINT(std::max(1LL,static_cast<long long>(interval)-elapsed)) : interval;
        if (!clockInterval) lastTick=now;
        if (drawClock) {
            LARGE_INTEGER due{};
            due.QuadPart=-10000LL*delay;
            if (!SetWaitableTimer(drawClock,&due,interval,nullptr,nullptr,FALSE)) {
                CloseHandle(drawClock);
                drawClock=nullptr;
            }
        }
        if (!drawClock && !SetTimer(controller,drawTimer,interval,nullptr)) return;
    } else if (drawClock) CancelWaitableTimer(drawClock);
    else KillTimer(controller,drawTimer);
    clockInterval=interval;
}

void wakeStack() {
    for (auto& v:views) v->wakeGravity();
}

void interruptInteractions() {
    if (auto* v=find(drag.view); v && v->grouped()) layout.end();
    drag={};
    waitingMenu=nullptr;
    for (auto& v:views) v->interruptInput();
    hint.hide();
}

void dismissPopup() {
    if (!popupTarget || popupInvalidated) return;
    popupInvalidated=true;
    EndMenu();
}

void removeView(HWND hwnd) {
    auto it=std::find_if(views.begin(),views.end(),[&](auto& v){return v->overlay()==hwnd;});
    if (it==views.end()) return;
    // The target and the numbered view list are snapshots taken at open.
    if (popupTarget==hwnd || !transient(hwnd)) dismissPopup();
    if (activeExpandedHwnd==(*it)->source()) activeExpandedHwnd=nullptr;
    if (expansion.view==hwnd) expansion={};
    std::erase(recent,hwnd);
    if (current==hwnd) current=nullptr;
    if (nativeView==hwnd) nativeView=nullptr;
    if (waitingMenu==hwnd) waitingMenu=nullptr;
    if (hovering==hwnd) hovering=nullptr;
    std::erase_if(railCards,[&](const RailCard& card){ return card.view==hwnd; });
    if (drag.view==hwnd || (*it)->dragging()) {
        hint.hide();
        cancelMouse();
        drag={};
    }
    auto old=std::move(*it);
    views.erase(it);
    if (old->motion().effect()==Effect::Gravity) wakeStack();
    old->close();
    if (hwnd!=spare) DestroyWindow(hwnd);
    if (views.empty()) {
        mouseViews(false);
        if (!fullScreen || quitting) KillTimer(controller,checkTimer);
    }
}

void disband() {
    if (layout.kind()==Arrangement::Free) return;
    dismissPopup();
    if (auto* v=find(drag.view); v && v->grouped()) {
        hint.hide();
        cancelMouse();
        drag={};
    }
    for (auto* card:layout.cards()) if (card->visible() && !transient(card->overlay())) card->transition();
    layout.clear();
    for (auto hwnd:temporary) {
        auto* v=find(hwnd);
        if (current==hwnd && v) current=bySource(v->source())->overlay();
        removeView(hwnd);
    }
    temporary.clear();
    if (arcRail.enabled()) syncRailStage();
}

void release(HWND source) {
    if (std::any_of(layout.cards().begin(),layout.cards().end(),
                    [&](auto* v){return v->source()==source;})) disband();
    std::vector<HWND> proxies;
    for (const auto& card:railCards) if (card.source==source) proxies.push_back(card.view);
    for (auto hwnd:proxies) removeView(hwnd);
    while (auto* v=bySource(source)) removeView(v->overlay());
    if (arcRail.enabled()) syncArcRail();
    syncCards();
    schedule();
}
void restoreAll() {
    if (!views.empty()) dismissPopup();
    hint.hide();
    cancelMouse();
    drag={};
    disableArcRail();
    layout.clear();
    temporary.clear();
    while (!views.empty()) removeView(views.back()->overlay());
    schedule();
}
void fail(HWND source,HRESULT hr) {
    if (source) release(source);
    if (hr==RO_E_CLOSED) return;
    wchar_t message[184]{};
    swprintf_s(message,L"此窗口无法继续托管，已取消变换。请检查窗口权限和捕获支持。 (0x%08lX)",hr);
    notice(message);
}

Surface* add(HWND target,Surface* copy=nullptr) {
    if (!copy && excluded(target,true)) {
        notice(L"此窗口权限更高、无法访问或已在排除列表中，未接管。");
        return nullptr;
    }
    HWND hwnd=find(spare) ? makeOverlay() : spare;
    if (!hwnd) { notice(L"无法创建显示窗口。"); return nullptr; }
    auto view=std::make_unique<Surface>(hwnd);
    HRESULT hr=copy?view->share(*copy):view->open(target);
    if (SUCCEEDED(hr) && views.empty() && !SetTimer(controller,checkTimer,checkInterval,nullptr)) hr=E_FAIL;
    if (FAILED(hr)) {
        view.reset();
        if (hwnd!=spare) DestroyWindow(hwnd);
        if (copy) notice(L"无法创建实时副本，保留当前视图。");
        else fail(nullptr,hr);
        return nullptr;
    }
    views.push_back(std::move(view));
    SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(views.back()->source()));
    mouseViews(true);
    return views.back().get();
}

void applyArcRail() {
    if (!arcRail.enabled()) return;
    struct Layer { double distance; HWND view; };
    std::vector<Layer> layers;
    for (std::size_t i=0;i<railCards.size();++i) {
        auto& card=railCards[i];
        auto* view=find(card.view);
        if (!view) continue;
        const auto next=arcRail.pose(i,railWork);
        const auto& old=card.applied;
        const bool changed=next.visible!=old.visible ||
            std::abs(next.center.x-old.center.x)>.08 || std::abs(next.center.y-old.center.y)>.08 ||
            std::abs(next.width-old.width)>.08 || std::abs(next.height-old.height)>.08 ||
            std::abs(next.roll-old.roll)>.0005 || std::abs(next.depth-old.depth)>.001f;
        if (changed) {
            if (!next.visible) {
                if (old.visible) view->shelve();
            } else {
                view->arrange(Plane(next.width,next.height,next.center,Pose{next.roll,0,0,1}),
                              next.depth,true,{},railWork);
                layers.push_back({std::abs(double(i)-arcRail.position()),card.view});
            }
            card.applied=next;
        } else if (next.visible) layers.push_back({std::abs(double(i)-arcRail.position()),card.view});
    }
    std::stable_sort(layers.begin(),layers.end(),[](const Layer& a,const Layer& b){
        return a.distance<b.distance;
    });
    if (!layers.empty()) {
        if (auto* front=find(layers.front().view)) front->elevate();
        HWND above=layers.front().view;
        for (std::size_t i=1;i<layers.size();++i) {
            stackBelow(layers[i].view,above);
            above=layers[i].view;
        }
    }
}

void disableArcRail() {
    arcRail.disable();
    std::vector<HWND> proxies;
    for (const auto& card:railCards) proxies.push_back(card.view);
    railCards.clear();
    for (auto& view:views) if (view->stageHidden()) view->stageVisible(true);
    for (auto hwnd:proxies) removeView(hwnd);
}

void syncArcRail() {
    if (!arcRail.enabled()) return;
    std::vector<HWND> wanted;
    auto append=[&](HWND source) {
        auto* base=bySource(source);
        if (!base || !layoutReady(*base) || std::find(wanted.begin(),wanted.end(),source)!=wanted.end()) return;
        wanted.push_back(source);
    };
    for (auto hwnd:recent) if (auto* v=find(hwnd); v && !transient(hwnd)) append(v->source());
    for (auto& view:views) if (view->primary() && !transient(view->overlay())) append(view->source());

    auto previous=std::move(railCards);
    railCards.clear();
    for (auto source:wanted) {
        auto at=std::find_if(previous.begin(),previous.end(),[&](const RailCard& card){return card.source==source;});
        if (at!=previous.end()) {
            railCards.push_back(std::move(*at));
            at->view=nullptr;
            continue;
        }
        if (auto* base=bySource(source)) if (auto* clone=add(nullptr,base)) {
            clone->resetCrop();
            clone->elevate();
            railCards.push_back({source,clone->overlay(),{}});
        }
    }
    for (const auto& card:previous) if (card.view) removeView(card.view);
    if (railCards.empty()) { disableArcRail(); return; }
    arcRail.count(railCards.size());
    HWND focusSource=nullptr;
    if (auto* currentView=find(current)) focusSource=currentView->source();
    else if (auto* fallback=selected()) focusSource=fallback->source();
    auto focus=std::find_if(railCards.begin(),railCards.end(),[&](const RailCard& card){return card.source==focusSource;});
    if (focus!=railCards.end()) arcRail.focus(std::size_t(focus-railCards.begin()));
    if (auto* active=bySource(focusSource)) railWork=workArea(active->motion().place.center);
    applyArcRail();
    syncRailStage();
}

void enableArcRail(Surface& focus) {
    railWork=workArea(focus.motion().place.center);
    arcRail.enable(0);
    syncArcRail();
}

void focusRailSource(HWND source) {
    if (!arcRail.enabled()) return;
    auto at=std::find_if(railCards.begin(),railCards.end(),[&](const RailCard& card){return card.source==source;});
    if (at==railCards.end()) return;
    if (auto* active=bySource(source)) railWork=workArea(active->motion().place.center);
    arcRail.focus(std::size_t(at-railCards.begin()));
    applyArcRail();
    syncRailStage();
}

bool railView(HWND hwnd) {
    return std::any_of(railCards.begin(),railCards.end(),[&](const RailCard& card){return card.view==hwnd;});
}

void syncRailStage() {
    if (!arcRail.enabled() || railCards.empty()) return;
    const HWND focusSource=railCards[arcRail.focus()].source;
    const auto& cards=layout.cards();
    // Free mode shows one source. Face layouts keep all of their members visible.
    for (auto& view:views) {
        if (railView(view->overlay())) continue;
        const bool inActiveLayout=layout.kind()!=Arrangement::Free &&
            std::find(cards.begin(),cards.end(),view.get())!=cards.end();
        view->stageVisible(inActiveLayout || view->source()==focusSource);
    }
}

// A dock is a set of independent HWNDs. Chain them once in stable order.
// Never elevate a native application or change its original topmost bit.
void syncCards() {
    HWND above=activeExpandedHwnd;
    auto order=[&](Surface& card) {
        HWND h=card.overlay();
        if (!card.shutter() || !card.visible()) return;
        if (above) stackBelow(h,above);
        else if (!(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_TOPMOST))
            SetWindowPos(h,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
        above=h;
    };
    if (auto* front=find(expansion.view)) order(*front);
    for (auto& card:views) if (card->overlay()!=expansion.view) order(*card);
}

void collapseActive() {
    if (auto* v=find(expansion.view); v && !v->peeking() && v->shutter()) v->collapse();
    expansion={};
    HWND source=activeExpandedHwnd;
    activeExpandedHwnd=nullptr;
    if (auto* v=bySource(source)) {
        v->collapse();
        HRESULT hr=v->native(false);
        if (FAILED(hr)) fail(source,hr);
    }
    syncCards();
    schedule();
}

void foreground(HWND fg,bool switched) {
    const HWND root=GetAncestor(fg,GA_ROOTOWNER);
    // The guide and tray menu temporarily take focus from the real app.
    // Windows may also report no foreground while switching windows.
    const bool appForeground=root && root!=controller && GetWindow(fg,GW_OWNER)!=controller;
    if (appForeground) {
        lastApp=fg;
        excludedForeground=excluded(fg);
    }
    QUERY_USER_NOTIFICATION_STATE state{};
    const bool exclusive=SUCCEEDED(SHQueryUserNotificationState(&state)) && state==QUNS_RUNNING_D3D_FULL_SCREEN;
    if (fullScreen!=exclusive) {
        fullScreen=exclusive;
        // Exiting exclusive mode can leave the same HWND in the foreground.
        if (views.empty()) {
            if (fullScreen) SetTimer(controller,checkTimer,checkInterval,nullptr);
            else KillTimer(controller,checkTimer);
        }
    }
    const bool quiet=manualPause || excludedForeground || fullScreen;
    setHelpState(manualPause?GuideState::ManualPause:quiet?GuideState::AutoPause:GuideState::Active);
    if (paused!=quiet) {
        dismissPopup();
        paused=quiet;
        bypassMouse(quiet);
        updateTrayTip();
        if (quiet) {
            cancelMouse();
            interruptInteractions();
            nativeView=activeExpandedHwnd=nullptr;
            expansion={};
        }
        std::vector<HWND> failed;
        for (auto& v:views) if (v->primary()) {
            if (!v->ready()) { failed.push_back(v->source()); continue; }
            if (v->shutter()) v->collapse();
            if (FAILED(v->native(quiet,false))) failed.push_back(v->source());
        }
        for (auto h:failed) release(h);
        if (!quiet) { layout.order(); syncCards(); }
        schedule();
    }
    if (switched && !quiet && !menuOpen && activeExpandedHwnd && appForeground) {
        if (root==GetAncestor(activeExpandedHwnd,GA_ROOTOWNER)) expansion.foregroundRoot=root;
        else if (root!=expansion.foregroundRoot) collapseActive();
    }
}

void showPending() {
    bool revealed=false;
    for (auto& v:views) {
        if (!v->dirty() || !v->ready() || v->peeking()) continue;
        const bool visible=v->visible();
        HRESULT hr=v->refresh(false);
        if (FAILED(hr)) { fail(v->source(),hr); return; }
        revealed|=v->grouped() && !visible && v->visible();
    }
    if (revealed) layout.order();
    syncCards();
    schedule();
}

void update() {
    if (menuOpen || paused) return;
    const auto now=Clock::now();
    double dt=std::chrono::duration<double>(now-lastTick).count();
    lastTick=now;
    if (drag.pendingLayout) {
        drag.pendingLayout=false;
        layout.drag(drag.latest);
    }
    POINT p{};
    const bool hasCursor=GetCursorPos(&p)!=FALSE;
    if (hasCursor) expansion.hover.sample(p.x,p.y);
    if (arcRail.enabled()) {
        const double middle=(railWork.top+double(railWork.bottom))*.5;
        const bool nearPeek=hasCursor && p.x>=railWork.right-92 &&
            std::abs(p.y-middle)<=86;
        const bool engaged=hasCursor && arcRail.hit(xy(p),railWork);
        arcRail.pointer(nearPeek,engaged,dt);
        const auto update=arcRail.tick(dt);
        if (update.changed) applyArcRail();
        if (update.settledFocus && *update.settledFocus<railCards.size()) {
            const HWND source=railCards[*update.settledFocus].source;
            auto* active=bySource(source);
            if (active && (!find(current) || find(current)->source()!=source)) select(active);
        }
    }
    const auto buttonsDown=[] {
        return GetAsyncKeyState(VK_LBUTTON)<0 || GetAsyncKeyState(VK_RBUTTON)<0 ||
            GetAsyncKeyState(VK_MBUTTON)<0 || GetAsyncKeyState(VK_XBUTTON1)<0 || GetAsyncKeyState(VK_XBUTTON2)<0;
    };
    std::optional<bool> sampledButtons;
    const auto held=[&] {
        if (!sampledButtons) sampledButtons=buttonsDown();
        return *sampledButtons;
    };
    bool chord=modifierHeld();
    if (auto* v=find(drag.view); v && !v->grouped() && drag.moved && drag.action!=Gesture::Move) {
        if (chord) hint.angle(*v,drag.action);
        else hint.release();
    }
    hint.fade();
    HWND hitWindow=nullptr;
    bool queriedHit=false;
    const auto hit=[&] {
        if (hasCursor && !queriedHit) {
            queriedHit=true;
            hitWindow=GetAncestor(WindowFromPoint(p),GA_ROOT);
        }
        return hitWindow;
    };
    bool gravity=false;
    HWND take=nullptr,ready=nullptr;
    const auto* expanded=find(expansion.view);
    if (activeExpandedHwnd || (expanded && expanded->shutter() && expanded->motion().dock()==Dock::Expanded)) {
        const bool engaged=!hasCursor || held() || (activeExpandedHwnd
            ? hit() && GetAncestor(hit(),GA_ROOTOWNER)==GetAncestor(activeExpandedHwnd,GA_ROOTOWNER)
            : expanded->peeking() || expanded->cropping() || expanded->dragging() ||
              drag.view==expansion.view || hit()==expansion.view);
        if (expansion.hover.shouldCollapse(GetTickCount64(),settings.collapseMs,engaged)) {
            collapseActive();
            queriedHit=false;
        }
    }
    for (auto& v:views) {
        if (!v->ready() || v->peeking()) continue;
        if (v->shutter()) {
            const auto before=v->motion().dock();
            bool over=false;
            bool inhibit=chord;
            if (before==Dock::Docked || before==Dock::Peeking) {
                // Remember the real hit while hover is suppressed, so a recently
                // closed card is rearmed only after the pointer actually leaves it.
                over=!hasCursor || hit()==v->overlay();
                inhibit|=!hasCursor || drag.view || nativeView || !expansion.hover.mayPreview(held());
            }
            v->tick(dt,p,over,inhibit);
            const auto phase=v->motion().dock();
            if (phase==Dock::Expanding && before!=phase) take=v->overlay();
            if (phase==Dock::Expanded && v->nativeDock() && expansion.view==v->overlay()) ready=v->overlay();
            if (phase==Dock::Returning && expansion.view==v->overlay()) expansion={};
        } else v->tick(dt,p,false,chord);
        if (v->motion().effect()==Effect::Gravity) gravity=true;
    }
    if (take) {
        collapseActive();
        expansion.view=take;
        expansion.hover.revealFrom(p.x,p.y);
        ready=nullptr;
        syncCards();
    }
    if (gravity) for (size_t i=0;i<views.size();++i)
        for (size_t j=i+1;j<views.size();++j) views[i]->collide(*views[j]);
    showPending();
    if (auto* v=find(ready); v && !v->dirty() && !nativeView && !drag.view && expansion.view==ready &&
        GetCursorPos(&p)) {
        // Updating the projection may move its HWND. Recheck against its current
        // shape and cursor position before revealing the original window.
        expansion.hover.sample(p.x,p.y);
        if (!expansion.hover.mayRevealNative(GetAncestor(WindowFromPoint(p),GA_ROOT)==ready,buttonsDown())) return;
        auto source=v->source();
        if (FAILED(v->native(true,false))) { release(source); return; }
        if (GetForegroundWindow()!=source && !(GetWindowLongW(source,GWL_EXSTYLE)&WS_EX_TOPMOST))
            SetWindowPos(source,HWND_TOP,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
        activeExpandedHwnd=source;
        // Hover preserves the user's keyboard focus. Clicking the revealed
        // window may transfer focus to it without closing the reveal.
        expansion.foregroundRoot=GetAncestor(GetForegroundWindow(),GA_ROOTOWNER);
        current=ready;
        syncCards();
        schedule();
    }
}

void inspect() {
    foreground(GetForegroundWindow(),false);
    if (paused) return;
    for (auto& v:views) if (v->pass()) v->grab(modifierHeld() || drag.view==v->overlay() || menuOpen);
    for (auto& v:views) {
        if (!v->primary()) continue;
        HRESULT hr=v->check();
        if (FAILED(hr)) { fail(v->source(),hr); return; }
    }
    layout.order();
    syncCards();
    schedule();
}

void select(Surface* v,bool activate) {
    if (!v) return;
    current=v->overlay();
    if (!transient(current)) {
        std::erase(recent,current);
        recent.insert(recent.begin(),current);
    }
    if (!transient(current)) focusRailSource(v->source());
    if (arcRail.enabled()) syncRailStage();
    if (!activate) return;
    // Caption presses, transformed gestures and cube faces bypass Input::forward.
    // Activate the real window before ordering its non-activating projections.
    HWND source=v->source();
    if (GetForegroundWindow()!=source) SetForegroundWindow(source);
    if (v->grouped()) { layout.lift(v); layout.order(); }
    else v->raise();
}

void arrange(Arrangement kind,Surface& target) {
    auto* focus=transient(target.overlay())?bySource(target.source()):&target;
    if (!focus || !layoutReady(*focus)) return;
    std::vector<Surface*> cards{focus};
    for (auto& v:views) {
        if (v.get()!=focus && layoutReady(*v) && !transient(v->overlay())) cards.push_back(v.get());
        if (kind==Arrangement::Cube && cards.size()==cubeFaceCount) break;
    }
    if (cards.size()<2) {
        notice(L"请先托管两个窗口，或在「切割与镜像」中复制一个视图。");
        return;
    }
    const auto original=cards.size();
    // Stage the new faces before changing the active layout.
    if (kind==Arrangement::Cube && !completeCubeFaces(cards,
        [](Surface* card){ return add(nullptr,card); },
        [](Surface* created){ removeView(created->overlay()); })) return;
    disband();
    for (auto i=original;i<cards.size();++i) temporary.push_back(cards[i]->overlay());
    for (auto* card:cards) {
        if (card->shutter()) { card->collapse(); if (expansion.view==card->overlay()) expansion={}; }
        if (card->visible()) card->transition();
    }
    layout.start(kind,std::move(cards));
    layout.order();
    current=focus->overlay();
    if (arcRail.enabled()) syncRailStage();
}

void split(Surface& v,UINT command) {
    const bool side=command==splitVId;
    if ((side && v.motion().size.x<32) || (command==splitHId && v.motion().size.y<32)) return;
    auto* other=add(nullptr,&v);
    if (!other) return;
    if (command==cloneId) {
        auto p=v.motion().place.center;
        auto work=workArea(p);
        double direction=p.x<(work.left+work.right)*.5 ? 1 : -1;
        double distance=std::min(v.motion().size.x*v.motion().place.pose.scale*.72,
                                 (work.right-work.left)*.32);
        other->offset({direction*std::max(36.,distance),p.y<(work.top+work.bottom)*.5 ? 32. : -32.});
    } else {
        v.crop(side?Region{0,0,.5,1}:Region{0,0,1,.5});
        other->crop(side?Region{.5,0,1,1}:Region{0,.5,1,1});
        v.offset(side?Point{-4,0}:Point{0,-4});
        other->offset(side?Point{4,0}:Point{0,4});
    }
    select(other);
}

void applySettings(Settings next) {
    const bool exclusionsChanged=settings.blacklist!=next.blacklist;
    const bool widthChanged=settings.edgeWidth!=next.edgeWidth;
    settings=std::move(next);
    setMouseModifiers(settings.keys);
    if (exclusionsChanged) {
        // The tray or guide can own focus while the user reloads. Recheck
        // the last application as well as every distinct managed source.
        excludedForeground=excluded(lastApp);
        std::vector<HWND> restore;
        for (auto& view:views)
            if (view->primary() && excluded(view->source())) restore.push_back(view->source());
        for (auto source:restore) release(source);
    }
    const bool wasPaused=paused;
    foreground(GetForegroundWindow(),false);
    if (wasPaused==paused) updateTrayTip();
    refreshHelp();
    for (auto& view:views) {
        if (widthChanged) view->wakeShutter();
        if (view->pass()) view->grab(modifierHeld());
    }
    schedule();
}

void reloadSettings() {
    Settings next;
    const auto error=readSettings(next);
    if (!error.empty()) {
        notice((L"config.json "+error+L"。已保留原设置。").c_str());
        return;
    }
    applySettings(std::move(next));
    notice((L"已重新加载配置。当前组合键为 "+settings.modifier(L" + ")+L"。").c_str());
}

void command(UINT id,Surface* v,std::optional<POINT> at={}) {
    switch (id) {
    case exitId: PostMessageW(controller,WM_CLOSE,0,0); return;
    case allId: restoreAll(); return;
    case helpId: showHelp(controller,appIcon,true); return;
    case reloadId: reloadSettings(); return;
    case pauseId:
        if (paused && !manualPause) return;
        manualPause=!manualPause;
        foreground(GetForegroundWindow(),false);
        if (!manualPause && paused) notice(L"排除的应用或独占全屏仍在使用。切换后将自动继续手势。");
        return;
    case restoreId: if (v) release(v->source()); return;
    }
    if (paused || !id || !v || !v->ready() || nativeView || drag.view || v->dragging()) return;
    if (activeExpandedHwnd) {
        auto key=v->overlay();
        collapseActive();
        v=find(key);
        if (!v) return;
    }
    if (id==arcRailId) {
        if (arcRail.enabled()) disableArcRail();
        else enableArcRail(*v);
        showPending();
        return;
    }
    if (id==recentId) {
        disband();
        std::vector<HWND> chosen;
        int count=0;
        for (auto h:recent) if (auto* card=find(h); card && card->ready() && !card->peeking()) {
            if (std::find(chosen.begin(),chosen.end(),card->source())!=chosen.end()) continue;
            chosen.push_back(card->source());
            auto work=workArea(card->motion().place.center);
            card->dock(work,count);
            if (++count==3) break;
        }
    } else if (id==cubeId || id==fanId) {
        arrange(id==cubeId?Arrangement::Cube:Arrangement::Fan,*v);
    } else if (id==detachId) {
        disband();
    } else if (!v->grouped()) {
        const auto& pose=v->motion();
        if (pose.effect()==Effect::Gravity || id==effectBase+UINT(Effect::Gravity)) wakeStack();
        if (id>=dockBase && id<dockBase+4) {
            v->dock(workArea(pose.place.center),int(id-dockBase));
        } else if (id>=alphaBase && id<=alphaBase+100) {
            v->opacity(int(id-alphaBase));
        } else if (id>=effectBase && id<=effectBase+UINT(Effect::Orbit)) {
            auto mode=Effect(id-effectBase);
            v->experiment(mode==pose.effect()?Effect::None:mode,at?v->local(*at):Point{.5,.07});
        } else switch (id) {
        case pinId: v->pin(!v->pinned()); break;
        case passId: v->pass(!v->pass()); break;
        case flipId: if (v->shutter()) v->experiment(Effect::None); v->flip(); break;
        case inertiaId: v->inertia(); break;
        case uprightId: v->upright(); v->transition(); break;
        case mirrorId: v->mirror(); break;
        case cloneId: case splitVId: case splitHId: split(*v,id); break;
        case cropId:
            if (pose.turned()) return;
            v->selectCrop(!v->cropping());
            if (v->cropping()) notice(L"在窗口上按住左键框出区域，松手裁剪。右键取消。");
            break;
        case fullId: v->resetCrop(); break;
        case removeId: removeView(v->overlay()); break;
        }
    }
    if (auto* front=find(expansion.view); front && !front->shutter()) expansion={};
    for (auto& view:views) if (!view->grouped() && !view->shutter() && !view->pinned() &&
        (GetWindowLongW(view->overlay(),GWL_EXSTYLE)&WS_EX_TOPMOST) &&
        !(GetWindowLongW(view->source(),GWL_EXSTYLE)&WS_EX_TOPMOST)) view->raise();
    showPending();
}

void menu(MenuOrigin origin,POINT at) {
    if (menuOpen || quitting || (paused && origin==MenuOrigin::View)) return;
    const auto mode=manualPause?MenuMode::ManualPause:paused?MenuMode::Recovery:
        origin==MenuOrigin::View?MenuMode::View:MenuMode::General;
    if (activeExpandedHwnd) collapseActive();
    menuOpen=true;
    mouseMenu(true);
    interruptInteractions();
    schedule();
    const auto* initial=selected();
    const HWND initialView=initial?initial->overlay():nullptr;
    const HWND initialSource=initial?initial->source():nullptr;
    HWND targetView=initialView;
    bool returnFocus=false;
    for (;;) {
        std::vector<Surface*> list;
        std::vector<HWND> handles;
        for (auto& entry:views) {
            if (transient(entry->overlay())) continue;
            list.push_back(entry.get());
            handles.push_back(entry->overlay());
        }
        popupTarget=targetView;
        popupInvalidated=false;
        const UINT chosen=chooseCommand(controller,at,find(targetView),list,layout.kind(),mode,
                                        arcRail.enabled());
        popupTarget.reset();
        const UINT id=popupInvalidated?0:chosen;
        if (quitting) break;
        if (!paused && id>=selectBase && id-selectBase<handles.size()) {
            if (auto* other=find(handles[id-selectBase]); other && other->ready() && !other->peeking()) {
                targetView=other->overlay();
                continue;
            }
            // A closing window can invalidate a view while its item is open.
            returnFocus=true;
        } else if (id==helpId || id==exitId) {
            command(id,nullptr);
        } else if (id==allId || id==pauseId || id==reloadId) {
            command(id,nullptr);
            returnFocus=true;
        } else if (auto* v=find(targetView); !paused && id && v && v->ready() && !v->peeking()) {
            select(v,GetForegroundWindow()==controller);
            command(id,v,origin==MenuOrigin::View && targetView==initialView?std::optional{at}:std::nullopt);
        } else {
            returnFocus=true;
        }
        break;
    }
    // A modal menu may leave application messages in the queue. They
    // describe input from before the interruption, not new presses.
    MSG stale{};
    while (PeekMessageW(&stale,controller,startRoll,wheelZoom,PM_REMOVE)) {}
    while (PeekMessageW(&stale,controller,openMenu,openMenu,PM_REMOVE)) {}
    while (PeekMessageW(&stale,nullptr,pointerBase+WM_MOUSEFIRST,pointerBase+WM_MOUSELAST,PM_REMOVE)) {}
    mouseMenu(false);
    menuOpen=false;
    if (returnFocus && GetForegroundWindow()==controller) {
        if (origin==MenuOrigin::Tray) Shell_NotifyIconW(NIM_SETFOCUS,&icon);
        else if (origin==MenuOrigin::Guide) focusHelp();
        else if (!paused && IsWindowVisible(initialSource) && !IsIconic(initialSource))
            SetForegroundWindow(initialSource);
    }
    schedule();
}

void peek(bool show) {
    if (paused) return;
    if (show && activeExpandedHwnd) collapseActive();
    if (show && (drag.view || menuOpen || nativeView)) return;
    Surface* v=show?selected(true):find(nativeView);
    if (!v || !v->ready()) return;
    if (show) {
        select(v);
        nativeView=bySource(v->source())->overlay();
    } else nativeView=nullptr;
    HRESULT hr=v->native(show);
    if (FAILED(hr)) fail(v->source(),hr);
    else { layout.order(); syncCards(); schedule(); }
}

void start(UINT message,HWND target,POINT p,int delta) {
    if (!target || menuOpen || quitting || nativeView || paused) return;
    if (message==wheelZoom && !delta) return;
    if (message==wheelZoom && arcRail.enabled() && arcRail.hit(xy(p),railWork)) {
        if (arcRail.expanded()) arcRail.wheel(delta);
        schedule();
        return;
    }
    if (railView(target)) return;
    if (activeExpandedHwnd) collapseActive();
    auto* v=find(target);
    if (!v) v=bySource(target);
    if (!v) v=add(target);
    if (!v) return;
    select(v,message!=wheelZoom);
    if (message==wheelZoom && !(v->grouped()?layout.zoom(delta,xy(p)):v->zoom(delta,xy(p)))) return;
    if (v->motion().effect()==Effect::Gravity) wakeStack();
    if (message==wheelZoom) {
        schedule();
    } else {
        auto mode=message==startRoll?Gesture::Roll:message==startTilt?Gesture::Tilt:Gesture::Move;
        if (mode==Gesture::Roll && settings.centerMove && !v->grouped()) {
            auto uv=v->local(p);
            if (!v->ready()) {
                auto box=v->plane().bounds();
                uv={(p.x-box.left)/double(box.right-box.left),(p.y-box.top)/double(box.bottom-box.top)};
            }
            if (uv.x>=.2 && uv.x<=.8 && uv.y>=.2 && uv.y<=.8) mode=Gesture::Move;
        }
        drag={v->overlay(),p,mode,false};
        if (v->grouped()) layout.begin(mode,p);
        else v->begin(mode,p,GetMessageTime());
    }
}

void magnet(Surface& v,POINT p,bool finishNow) {
    if (v.grouped() || !settings.magnetic) return;
    const auto work=workArea(xy(p));
    const int distances[]{int(p.x-work.left),int(work.right-1-p.x),int(p.y-work.top),int(work.bottom-1-p.y)};
    int edge=int(std::min_element(distances,distances+4)-distances);
    if (distances[edge]>=24 || distances[edge]<0) { hint.hide(); return; }
    if (finishNow) { v.dock(work,edge); hint.hide(); }
    else hint.preview(work,edge,settings.edgeWidth);
}

void advanceDrag(POINT p,bool finishNow,bool tiltLocked) {
    auto* v=find(drag.view);
    if (!v) return;
    auto distance=std::hypot(double(p.x-drag.origin.x),double(p.y-drag.origin.y));
    if (drag.action!=Gesture::Tilt || distance>=6 || tiltLocked)
        drag.moved=true;
    if (drag.moved) {
        // Coalesce expensive multi-window work, but always apply the exact
        // release point before ending the gesture.
        if (v->grouped() && !finishNow) {
            drag.latest=p;
            drag.pendingLayout=true;
        } else if (v->grouped()) layout.drag(p);
        else {
            v->drag(p,GetMessageTime());
            if (!finishNow && drag.action==Gesture::Move) magnet(*v,p,false);
        }
    }
    if (!finishNow) { schedule(); return; }
    if (v->grouped()) layout.end();
    else {
        v->end(GetMessageTime());
        if (drag.action==Gesture::Move && distance>=4) magnet(*v,p,true);
    }
    hint.release();
    if (!drag.moved) {
        if (!v->ready()) waitingMenu=v->overlay();
        else PostMessageW(controller,openMenu,reinterpret_cast<WPARAM>(v->overlay()),MAKELPARAM(p.x,p.y));
    }
    drag={};
    showPending();
}

LRESULT CALLBACK planeProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto* v=find(hwnd);
    if (!v) return DefWindowProcW(hwnd,msg,wp,lp);
    if (msg>=pointerBase+WM_MOUSEFIRST && msg<=pointerBase+WM_MOUSELAST) {
        const UINT action=msg-pointerBase;
        if (paused || menuOpen) return 0;
        if (railView(hwnd)) {
            if (action==WM_LBUTTONDOWN) {
                auto at=std::find_if(railCards.begin(),railCards.end(),[&](const RailCard& card){return card.view==hwnd;});
                if (at!=railCards.end()) if (auto* owner=bySource(at->source)) select(owner);
                schedule();
            }
            return 0;
        }
        if (action==WM_LBUTTONDOWN || action==WM_RBUTTONDOWN || action==WM_MBUTTONDOWN ||
            action==WM_XBUTTONDOWN) select(v);
        const bool moving=v->movingCaption();
        POINT at{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        v->mouse(action,wp,at,GetMessageTime());
        if ((moving || v->movingCaption()) && (action==WM_MOUSEMOVE || action==WM_LBUTTONUP)) {
            magnet(*v,at,action==WM_LBUTTONUP);
            if (action==WM_LBUTTONUP) hint.hide();
        }
        if (v->motion().effect()==Effect::Gravity && v->motion().gesture()==Gesture::Move) wakeStack();
        schedule();
        return 0;
    }
    switch (msg) {
    case frameReady: {
        const bool starting=!v->ready();
        const auto before=v->motion().size;
        HRESULT hr=v->refresh(true);
        if (FAILED(hr)) { fail(v->source(),hr); return 0; }
        // refresh() consumes the dirty flag. A fan needs the new aspect
        // immediately, including when the capture owner is a sibling tile.
        const auto after=v->motion().size;
        if (!starting && v->grouped() && layout.kind()==Arrangement::Fan &&
            (before.x!=after.x || before.y!=after.y)) {
            layout.project();
            showPending();
            return 0;
        }
        if (starting && v->ready()) {
            if (arcRail.enabled() && v->primary()) syncArcRail();
            if (waitingMenu==hwnd) {
                waitingMenu=nullptr;
                POINT p{};
                GetCursorPos(&p);
                PostMessageW(controller,openMenu,reinterpret_cast<WPARAM>(hwnd),MAKELPARAM(p.x,p.y));
            }
            schedule();
        }
        return 0;
    }
    case WM_MOUSEACTIVATE:
        if (!menuOpen) {
            if (railView(hwnd)) {
                auto at=std::find_if(railCards.begin(),railCards.end(),[&](const RailCard& card){return card.view==hwnd;});
                if (at!=railCards.end()) if (auto* owner=bySource(at->source)) select(owner);
            } else select(v);
        }
        return MA_NOACTIVATEANDEAT;
    case WM_RBUTTONUP: return 0;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: return TRUE;
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR:
        if (v->cropping() || v->motion().back()) {
            SetCursor(LoadCursorW(nullptr,v->cropping()?IDC_CROSS:IDC_HAND));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (railView(hwnd)) return 0;
        if (v->visible() && !drag.view && !v->dragging() && !menuOpen) {
            if (hovering!=hwnd) {
                TRACKMOUSEEVENT track{sizeof track,TME_LEAVE,hwnd,0};
                if (TrackMouseEvent(&track)) hovering=hwnd;
            }
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ClientToScreen(hwnd,&p);
            v->mouse(WM_MOUSEMOVE,wp,p,GetMessageTime());
        }
        return 0;
    case WM_MOUSELEAVE:
        if (railView(hwnd)) return 0;
        if (hovering==hwnd) hovering=nullptr;
        v->leave();
        return 0;
    case WM_CLOSE:
        if (!railView(hwnd)) release(v->source());
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

LRESULT CALLBACK controlProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if (explorerRestart && msg==explorerRestart && controller && !quitting) {
        // Explorer can announce the new taskbar before it accepts icons.
        registerTray();
        return 0;
    }
    POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch (msg) {
    case foregroundEvent: foreground(GetForegroundWindow()); return 0;
    case lostWindow:
        if (auto* view=bySource(reinterpret_cast<HWND>(wp)); view &&
            (lp==EVENT_SYSTEM_MINIMIZESTART || !IsWindow(view->source()))) release(view->source());
        return 0;
    case chordChanged:
        for (auto& v:views) if (v->pass()) v->grab(modifierHeld() || menuOpen || drag.view==v->overlay());
        if (!modifierHeld()) hint.release();
        schedule();
        return 0;
    case safetyKey:
        if (wp==VK_END || (wp==VK_BACK && !paused)) {
            dismissPopup();
            if (wp==VK_END) command(exitId,nullptr);
            else command(restoreId,selected(true));
        }
        return 0;
    case startRoll: case startTilt: case startMove: case wheelZoom:
        start(msg,reinterpret_cast<HWND>(wp),p,msg==wheelZoom?wheelZoomDelta(lp):0);
        return 0;
    case advance: case finish: advanceDrag(p,msg==finish,wp!=0); return 0;
    case interruptPointer:
        interruptInteractions();
        schedule();
        return 0;
    case holdNative: peek(wp!=0); return 0;
    case openMenu:
        if (menuOpen || paused || quitting) return 0;
        if (auto* v=find(reinterpret_cast<HWND>(wp))) {
            select(v);
            menu(MenuOrigin::View,p);
        }
        return 0;
    case WM_TIMER:
        if (wp==drawTimer && clockInterval) update();
        if (wp==checkTimer) inspect();
        if (wp==trayTimer && !quitting && trayRetry.pending()) {
            trayRetry.completeAttempt(addTray());
            if (!trayRetry.pending()) KillTimer(hwnd,trayTimer);
        }
        return 0;
    case trayEvent:
        switch (trayAction(trayVersion4,trayIconId,wp,lp)) {
        case TrayAction::Guide: showHelp(hwnd,appIcon,true); break;
        case TrayAction::Menu: menu(MenuOrigin::Tray,trayMenuPoint()); break;
        case TrayAction::None: break;
        }
        return 0;
    case WM_COMMAND:
    case WM_HOTKEY:
        GetCursorPos(&p);
        if (msg==WM_COMMAND && LOWORD(wp)==menuId) {
            helpMenuPoint(p);
            menu(MenuOrigin::Guide,p);
        } else command(LOWORD(wp),selected(msg==WM_HOTKEY && LOWORD(wp)==restoreId),p);
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if (!wp) return 0; [[fallthrough]];
    case WM_CLOSE:
        quitting=true;
        dismissPopup();
        restoreAll();
        PostQuitMessage(0);
        return 0;
    case WM_SETTINGCHANGE:
        if (wp==SPI_SETWORKAREA) {
            // Sleeping stacks have no draw timer to notice a new floor.
            wakeStack();
            schedule();
        } else theme(hwnd);
        return 0;
    case WM_DISPLAYCHANGE:
        dismissPopup();
        restoreAll();
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

int run(HINSTANCE instance,bool quiet) {
    appIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpszClassName=controlClass;
    wc.lpfnWndProc=controlProc;
    wc.hIcon=appIcon;
    if (!RegisterClassW(&wc)) return 1;
    wc.lpszClassName=overlayClass;
    wc.lpfnWndProc=planeProc;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&wc)) return 1;
    explorerRestart=RegisterWindowMessageW(L"TaskbarCreated");
    controller=CreateWindowExW(WS_EX_TOOLWINDOW,controlClass,L"SpinAny",WS_POPUP,
        0,0,0,0,nullptr,nullptr,instance,nullptr);
    spare=makeOverlay();
    if (!controller || !spare) return 1;
    Veil::recover();
    theme(controller);
    const auto configError=readSettings(settings);
    bool active=waitForTray() && startMouse(controller,settings.keys);
    if (active) {
        auto watch=[](DWORD event) {
            return SetWinEventHook(event,event,nullptr,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
        };
        HWINEVENTHOOK events[]{watch(EVENT_SYSTEM_FOREGROUND),watch(EVENT_OBJECT_DESTROY),
                              watch(EVENT_SYSTEM_MINIMIZESTART)};
        foreground(GetForegroundWindow());
        if (!quiet) showHelp(controller,appIcon,false);
        if (!configError.empty()) notice((L"config.json "+configError+L"。已使用默认设置。").c_str());
        // WM_TIMER is low priority. A busy WGC source or continuous mouse
        // input must not starve the animation and layout of the other views.
        DEVMODEW mode{};
        mode.dmSize=sizeof mode;
        if (EnumDisplaySettingsW(nullptr,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>=60)
            frameInterval=std::clamp(1000u/UINT(mode.dmDisplayFrequency),7u,16u);
        drawClock=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE|SYNCHRONIZE);
        MSG message{};
        bool running=true;
        while (running) {
            if (clockInterval && drawClock) {
                const auto status=MsgWaitForMultipleObjectsEx(1,&drawClock,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                if (status==WAIT_FAILED) break;
                if (status==WAIT_OBJECT_0) update();
                // Also drain input after a slow frame, even if the next tick is ready.
                for (int i=0;i<64 && PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i) {
                    if (message.message==WM_QUIT) { running=false; break; }
                    if (!helpMessage(message)) {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                    if (message.message==frameReady) break;
                }
                continue;
            } else if (GetMessageW(&message,nullptr,0,0)<=0) break;
            if (!helpMessage(message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        for (auto event:events) if (event) UnhookWinEvent(event);
    } else if (!quiet && !quitting) {
        MessageBoxW(nullptr,L"无法创建托盘图标或注册手势钩子。",L"SpinAny",MB_ICONWARNING);
    }
    stopMouse();
    restoreAll();
    if (drawClock) CloseHandle(drawClock);
    hideHelp();
    hint.close();
    Shell_NotifyIconW(NIM_DELETE,&icon);
    DestroyWindow(spare);
    DestroyWindow(controller);
    return active?0:1;
}
} // namespace
} // namespace spin

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) {
    using namespace spin;
    if (!wcsncmp(args,L"--guard ",8)) return guardMain(args);
    bool quiet=!wcscmp(args,L"--tray");
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\SpinAny.Desktop");
    if (!mutex) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        if (HWND other=FindWindowW(controlClass,nullptr); other && !quiet)
            PostMessageW(other,WM_COMMAND,helpId,0);
        CloseHandle(mutex);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) { CloseHandle(mutex); return 1; }
    const int status=run(instance,quiet);
    RoUninitialize();
    CloseHandle(mutex);
    return status;
}
