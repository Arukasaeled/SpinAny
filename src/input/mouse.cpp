#include "mouse.h"
#include "safety_keys.h"
#include "wheel_target.h"
#include <atomic>
#include <initializer_list>

namespace spin {
namespace {
HWND sink, pressedView;
std::atomic_bool hosted, inMenu, cancelPending;
std::atomic_bool bypass;
// The UI owns Settings. Publish only the binding needed by the hook thread.
std::atomic_uint binding;
DedicatedModifiers special;
bool spaceHeld;
SafetyKeys safetyKeys;
unsigned keyBit(DWORD vk) {
    switch (vk) {
    case VK_LCONTROL: case VK_RCONTROL: return 1;
    case VK_LMENU: case VK_RMENU: return 2;
    case VK_LWIN: case VK_RWIN: return 4;
    case VK_LSHIFT: case VK_RSHIFT: return 8;
    case VK_CAPITAL: return 16;
    }
    return 0;
}
HANDLE worker, ready;
DWORD threadId;
HHOOK hook;
bool installed;
UINT gestureUp, buttons, nativeUp;
DWORD lastMove,gestureTime;
POINT gestureOrigin;
bool tiltLocked;
WheelTarget wheelTarget;

void clearPointer() {
    gestureUp=buttons=0;
    pressedView=nullptr;
    wheelTarget.clear();
}

bool pressed(int vk) { return (GetAsyncKeyState(vk)&0x8000)!=0; }
unsigned modifiers() {
    return special.held() | (pressed(VK_CONTROL)?1:0) | (pressed(VK_MENU)?2:0) |
           (pressed(VK_LWIN)||pressed(VK_RWIN)?4:0) | (pressed(VK_SHIFT)?8:0);
}
bool matches(unsigned state,unsigned keys) { return keys && (keys&state)==keys; }
UINT keyFlags() {
    return (pressed(VK_CONTROL)?MK_CONTROL:0) | (pressed(VK_SHIFT)?MK_SHIFT:0);
}
UINT button(UINT msg, DWORD data) {
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: return MK_LBUTTON;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: return MK_RBUTTON;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: return MK_MBUTTON;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: return HIWORD(data)==XBUTTON1?MK_XBUTTON1:MK_XBUTTON2;
    default: return 0;
    }
}

bool proxy(HWND window) {
    DWORD pid{};
    wchar_t name[32]{};
    return window && GetWindowThreadProcessId(window,&pid) && pid==GetCurrentProcessId() &&
           GetClassNameW(window,name,32) && !lstrcmpW(name,overlayClass);
}

bool eligible(HWND window) {
    if (!window) return false;
    if (proxy(window)) return true;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window,&pid) || pid==GetCurrentProcessId() ||
        !IsWindowEnabled(window) || (GetWindowLongW(window,GWL_EXSTYLE)&WS_EX_NOACTIVATE)) return false;
    wchar_t name[100]{};
    GetClassNameW(window,name,100);
    for (auto blocked : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                         L"#32768", L"tooltips_class32", L"SysShadow"})
        if (!lstrcmpiW(name,blocked)) return false;
    return window!=GetShellWindow() && window!=GetDesktopWindow();
}

void applyCancellation() {
    if (cancelPending.exchange(false)) clearPointer();
}

bool handle(UINT msg,const MSLLHOOKSTRUCT& e) {
    applyCancellation();
    if (msg==WM_XBUTTONDOWN || msg==WM_XBUTTONUP) {
        const unsigned side=HIWORD(e.mouseData)==XBUTTON1?32:64;
        if (special.handle(side,msg==WM_XBUTTONDOWN,(binding.load()&side)!=0,bypass)) {
            if (msg==WM_XBUTTONUP) wheelTarget.clear();
            PostMessageW(sink,chordChanged,0,0);
            return true;
        }
    }
    if (bypass) { wheelTarget.clear(); return false; }
    const UINT bit=button(msg,e.mouseData);
    const bool release=(nativeUp&bit) && (msg==WM_LBUTTONUP || msg==WM_RBUTTONUP ||
                                         msg==WM_MBUTTONUP || msg==WM_XBUTTONUP);
    if (release) nativeUp&=~bit;
    if (inMenu) return false;
    const LPARAM xy=MAKELPARAM(e.pt.x,e.pt.y);
    const bool down=msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN ||
                    msg==WM_MBUTTONDOWN || msg==WM_XBUTTONDOWN;
    // A new press of the same button means the former release was missed.
    // Cancel it before routing this press. A synthetic up could click a
    // caption button, commit a crop or open the gesture menu.
    if ((down && (gestureUp==msg+1 || (buttons&bit))) ||
        (buttons && (!IsWindowVisible(pressedView) || !proxy(pressedView)))) {
        PostMessageW(sink,interruptPointer,0,0);
        clearPointer();
    }
    if (down) nativeUp&=~bit;
    if (gestureUp==WM_RBUTTONUP && !tiltLocked) {
        const auto dx=LONGLONG(e.pt.x)-gestureOrigin.x,dy=LONGLONG(e.pt.y)-gestureOrigin.y;
        tiltLocked=dx*dx+dy*dy>=36 || e.time-gestureTime>=220;
    }
    if (msg==WM_MOUSEMOVE && (gestureUp || buttons)) {
        // A high-polling-rate mouse must not flood the UI queue during startup.
        // The button-up event always carries the exact final point.
        if (e.time-lastMove<4) return false;
        lastMove=e.time;
    }
    if (gestureUp) {
        if (msg==WM_MOUSEMOVE) PostMessageW(sink,advance,tiltLocked,xy);
        if (msg==gestureUp) {
            gestureUp=0;
            PostMessageW(sink,finish,tiltLocked,xy);
            return true;
        }
        return false;
    }
    if (msg==WM_MOUSEMOVE) {
        wheelTarget.move(e.pt);
        // Never suppress movement. Windows must still update the actual pointer.
        if (buttons) PostMessageW(pressedView,pointerBase+msg,keyFlags(),xy);
        return false;
    }
    bool wheel=msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL;
    bool chord=!spaceHeld && !buttons && ((down && msg!=WM_XBUTTONDOWN) || msg==WM_MOUSEWHEEL)
               && modifierHeld();
    if (!chord || !wheel) wheelTarget.clear();
    if (!buttons && !chord && (!hosted || (!down && !wheel))) return false;
    HWND target=chord && wheel ? wheelTarget.current(e.pt,e.time) : nullptr;
    if (target && (!IsWindowVisible(target) || !eligible(target))) {
        wheelTarget.clear();
        target=nullptr;
    }
    HWND hit=buttons ? pressedView : target ? target : GetAncestor(WindowFromPoint(e.pt),GA_ROOT);
    if (chord && (target || eligible(hit))) {
        UINT action=msg==WM_LBUTTONDOWN?startRoll:msg==WM_RBUTTONDOWN?startTilt:
                    msg==WM_MBUTTONDOWN?startMove:wheelZoom;
        if (!PostMessageW(sink,action,reinterpret_cast<WPARAM>(hit),
                          wheel?wheelZoomParams(e.pt,short(HIWORD(e.mouseData))):xy))
            return false;
        if (down) {
            gestureUp=msg+1;
            gestureOrigin=e.pt;
            gestureTime=e.time;
            tiltLocked=false;
        }
        if (wheel) wheelTarget.remember(hit,e.pt,e.time);
        return true;
    }
    if (!proxy(hit)) return false;
    if (!wheel && (!bit || (!down && !(buttons&bit)))) return false;
    // A swallowed press doesn't grant foreground activation. Let Windows
    // deliver WM_MOUSEACTIVATE to an inactive projection and balance its
    // native button-up. Keep modifier gestures out of other drag utilities.
    const bool activate=down && !buttons &&
        reinterpret_cast<HWND>(GetWindowLongPtrW(hit,GWLP_USERDATA))!=GetForegroundWindow();
    const WPARAM keys=keyFlags() | (e.mouseData&0xffff0000u);
    if (!down) buttons&=~bit;
    if (!PostMessageW(hit,pointerBase+msg,keys,xy)) return false;
    if (down) {
        if (activate) nativeUp|=bit;
        buttons|=bit; pressedView=hit;
    }
    return !activate && !release;
}

LRESULT CALLBACK lowLevel(int code,WPARAM msg,LPARAM data) {
    if (code==HC_ACTION && handle(static_cast<UINT>(msg),*reinterpret_cast<MSLLHOOKSTRUCT*>(data))) return 1;
    return CallNextHookEx(nullptr,code,msg,data);
}

LRESULT CALLBACK modifierKey(int code,WPARAM msg,LPARAM data) {
    // Alt-drag utilities can install a mouse hook dynamically on Alt down.
    // Chain the key normally, then listen first when Ctrl+Alt becomes active.
    // GetAsyncKeyState still reflects the state *before* this key event.
    if (code!=HC_ACTION) return CallNextHookEx(nullptr,code,msg,data);
    applyCancellation();
    const auto vk=reinterpret_cast<KBDLLHOOKSTRUCT*>(data)->vkCode;
    const bool isDown=msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN;
    const auto bit=keyBit(vk);
    if ((vk==VK_BACK || vk==VK_END) &&
        safetyKeys.handle(vk,isDown,bypass,pressed(VK_CONTROL) && pressed(VK_MENU),pressed(vk),hosted,
            [](UINT key) { return PostMessageW(sink,safetyKey,key,0)!=FALSE; })) return 1;
    const unsigned keys=binding.load();
    if (bit==16 && special.handle(bit,isDown,(keys&bit)!=0,bypass,pressed(vk))) {
        if (!isDown) wheelTarget.clear();
        PostMessageW(sink,chordChanged,0,0);
        return 1;
    }
    if (keys&bit) {
        if (!isDown) wheelTarget.clear();
        if (!bypass && hosted) PostMessageW(sink,chordChanged,0,0);
    }
    if (bypass && !spaceHeld) return CallNextHookEx(nullptr,code,msg,data);
    const unsigned before=isDown && (keys&bit)?modifiers():0;
    const bool entering=isDown && (keys&bit) && matches(before|bit,keys) && !matches(before,keys);
    if (vk==VK_SPACE) {
        const bool down=msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN;
        // Keep just Space held. Releasing Ctrl/Alt leaves native clicks and
        // typing free of modifiers until the matching Space-up arrives.
        if (spaceHeld) {
            if (!down) {
                spaceHeld=false;
                PostMessageW(sink,holdNative,FALSE,0);
            }
            return 1;
        }
        if (down && hosted && !inMenu && !buttons && !gestureUp &&
            pressed(VK_CONTROL) && pressed(VK_MENU) && !pressed(VK_SPACE) &&
            PostMessageW(sink,holdNative,TRUE,0)) {
            spaceHeld=true;
            wheelTarget.clear();
            return 1;
        }
    }
    const LRESULT result=CallNextHookEx(nullptr,code,msg,data);
    if (entering && !result && !gestureUp && !buttons) {
        if (HHOOK next=SetWindowsHookExW(WH_MOUSE_LL,lowLevel,GetModuleHandleW(nullptr),0)) {
            UnhookWindowsHookEx(hook);
            hook=next;
        }
    }
    return result;
}

// Windows drops hooks that spend too long in a callback. Keep GPU work, capture
// session creation and messages to other applications off this thread.
DWORD WINAPI listen(void*) {
    MSG msg{};
    PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
    hook=SetWindowsHookExW(WH_MOUSE_LL,lowLevel,GetModuleHandleW(nullptr),0);
    HHOOK modifiers=hook ? SetWindowsHookExW(WH_KEYBOARD_LL,modifierKey,GetModuleHandleW(nullptr),0) : nullptr;
    installed=hook && modifiers;
    SetEvent(ready);
    if (hook) {
        while (GetMessageW(&msg,nullptr,0,0)>0) DispatchMessageW(&msg);
        if (modifiers) UnhookWindowsHookEx(modifiers);
        UnhookWindowsHookEx(hook);
    }
    return 0;
}
} // namespace

bool modifierHeld() { return !bypass && matches(modifiers(),binding.load()); }
void setMouseModifiers(unsigned keys) {
    if (binding.exchange(keys)!=keys) cancelMouse();
}
void bypassMouse(bool paused) { bypass=paused; }
bool startMouse(HWND controller,unsigned keys) {
    binding=keys;
    sink=controller;
    ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!ready) return false;
    worker=CreateThread(nullptr,0,listen,nullptr,0,&threadId);
    if (worker) WaitForSingleObject(ready,INFINITE);
    CloseHandle(ready);
    return worker && installed;
}
void mouseViews(bool active) { hosted=active; }
void mouseMenu(bool open) {
    inMenu=open;
    if (open) cancelMouse();
}
void cancelMouse() { cancelPending=true; }
void stopMouse() {
    if (!worker) return;
    PostThreadMessageW(threadId,WM_QUIT,0,0);
    WaitForSingleObject(worker,1000);
    CloseHandle(worker);
    worker=nullptr;
}
} // namespace spin
