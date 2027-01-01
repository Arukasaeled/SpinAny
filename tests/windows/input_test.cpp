// A private desktop keeps the fixtures away from the active desktop.
#include "input/input.h"
#include <imm.h>
#include <windowsx.h>
#include <atomic>
#include <cstdio>
#include <thread>

namespace {
constexpr wchar_t sourceClass[]=L"Chrome_WidgetWin_1", coverClass[]=L"SpinAny.WheelCover";
constexpr wchar_t dragClass[]=L"SpinAny.DragTarget";
constexpr POINT mapped{96,96};
constexpr UINT placement=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE;

#define CHECK(expr) do { if (!(expr)) { std::printf("Input test failed at line %d: %s\n", \
    __LINE__, #expr); return false; } } while (false)

struct Wheel {
    std::atomic<int> received{}, accepted{};
    std::atomic<UINT> message{};
    std::atomic<WPARAM> keys{};
    std::atomic<LPARAM> coordinates{};
};

struct Window {
    HWND handle;
    ~Window() { if (handle) DestroyWindow(handle); }
};

LRESULT CALLBACK wheelWindow(HWND w, UINT msg, WPARAM keys, LPARAM data) {
    if (msg==WM_NCCREATE) {
        auto* create=reinterpret_cast<CREATESTRUCTW*>(data);
        SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    } else if (msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL) {
        auto* wheel=reinterpret_cast<Wheel*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        ++wheel->received;
        // Chromium rechecks the mapped screen point during its wheel handler.
        if (WindowFromPoint({GET_X_LPARAM(data),GET_Y_LPARAM(data)})==w) {
            wheel->message=msg;
            wheel->keys=keys;
            wheel->coordinates=data;
            ++wheel->accepted;
        }
        return 0;
    }
    return DefWindowProcW(w,msg,keys,data);
}

HWND makeWindow(const wchar_t* type, DWORD style, Wheel& wheel) {
    return CreateWindowExW(style|WS_EX_TOOLWINDOW,type,nullptr,WS_POPUP,64,64,160,160,
        nullptr,nullptr,GetModuleHandleW(nullptr),&wheel);
}

enum class Cover { None, Normal, Unanchored, Topmost };

bool wheelCase(HWND source, Wheel& sourceWheel, Cover mode, UINT message, short delta) {
    const bool covered=mode!=Cover::None, topmost=mode==Cover::Topmost;
    Wheel coverWheel;
    Window fixture{covered ? makeWindow(coverClass,topmost ? WS_EX_TOPMOST : 0,coverWheel) : nullptr};
    // Hidden, so it can anchor the cover in Z order without taking any hits.
    Window anchor{mode==Cover::Normal ? makeWindow(coverClass,0,coverWheel) : nullptr};
    const HWND cover=fixture.handle;
    CHECK(mode!=Cover::Normal || anchor.handle);
    const HWND insertAfter=anchor.handle ? anchor.handle : topmost ? HWND_TOPMOST : HWND_TOP;
    CHECK(!covered || (cover && SetWindowPos(cover,insertAfter,
        0,0,0,0,placement|SWP_SHOWWINDOW)));
    if (anchor.handle) CHECK(GetWindow(cover,GW_HWNDPREV)==anchor.handle);
    if (mode==Cover::Unanchored) CHECK(!GetWindow(cover,GW_HWNDPREV));
    const HWND before=GetWindow(source,GW_HWNDPREV), after=GetWindow(source,GW_HWNDNEXT);
    CHECK(!cover || WindowFromPoint(mapped)==cover);
    HWND above=before;
    while (above && above!=cover) above=GetWindow(above,GW_HWNDPREV);
    CHECK(!cover || above==cover);
    const LONG style=GetWindowLongW(source,GWL_EXSTYLE);
    const LONG coverExtended=cover ? GetWindowLongW(cover,GWL_EXSTYLE) : 0;
    const HWND foreground=GetForegroundWindow();
    const int received=sourceWheel.received, accepted=sourceWheel.accepted;
    const WPARAM wheelKeys=MAKEWPARAM(MK_CONTROL,delta);
    RECT original{}, restored{};
    CHECK(GetWindowRect(source,&original));
    const bool forwarded=spin::Input{}.forward(source,mapped,message,wheelKeys,GetTickCount());
    // Windows can decline to raise a background window with HWND_TOP when
    // there is no ordinary window in front of the cover to use as an anchor.
    // Either outcome must leave all window state intact.
    const bool expected=mode==Cover::Unanchored ? forwarded : !topmost;
    if (forwarded!=expected)
        std::printf("Wheel case %d, message %u: expected %d, got %d\n",int(mode),message,expected,forwarded);
    CHECK(forwarded==expected);
    CHECK(sourceWheel.received==received+int(expected));
    CHECK(sourceWheel.accepted==accepted+int(expected));
    CHECK(!expected || (sourceWheel.message==message && sourceWheel.keys==wheelKeys &&
        sourceWheel.coordinates==MAKELPARAM(mapped.x,mapped.y)));
    CHECK(coverWheel.received==0);
    BYTE alpha{};
    DWORD flags{};
    CHECK(GetLayeredWindowAttributes(source,nullptr,&alpha,&flags) && alpha==0 && flags==LWA_ALPHA);
    CHECK(GetWindowLongW(source,GWL_EXSTYLE)==style);
    CHECK(GetForegroundWindow()==foreground);
    CHECK(GetWindowRect(source,&restored) && EqualRect(&original,&restored));
    CHECK(GetWindow(source,GW_HWNDPREV)==before && GetWindow(source,GW_HWNDNEXT)==after);
    CHECK(!cover || (GetWindowLongW(cover,GWL_EXSTYLE)==coverExtended && WindowFromPoint(mapped)==cover));
    return true;
}

struct DragEvents {
    int down{}, up{}, cancel{}, doubleClick{}, leave{};
    bool leftDuringCapture{};
};

LRESULT CALLBACK dragWindow(HWND w, UINT msg, WPARAM keys, LPARAM data) {
    if (msg==WM_NCCREATE) {
        auto* create=reinterpret_cast<CREATESTRUCTW*>(data);
        SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* events=reinterpret_cast<DragEvents*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if (events) switch (msg) {
    case WM_LBUTTONDOWN: ++events->down; SetCapture(w); return 0;
    case WM_LBUTTONUP: ++events->up; ReleaseCapture(); return 0;
    case WM_LBUTTONDBLCLK: ++events->doubleClick; return 0;
    case WM_MOUSELEAVE:
        ++events->leave;
        events->leftDuringCapture|=GetCapture()==w;
        return 0;
    case WM_CANCELMODE: ++events->cancel; break;
    }
    return DefWindowProcW(w,msg,keys,data);
}

bool dragCase() {
    DragEvents events;
    WNDCLASSW wc{};
    wc.style=CS_DBLCLKS;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=dragWindow;
    wc.lpszClassName=dragClass;
    CHECK(RegisterClassW(&wc));
    Window fixture{CreateWindowExW(WS_EX_TOOLWINDOW,dragClass,nullptr,
        WS_POPUP|WS_VISIBLE,64,64,160,160,nullptr,nullptr,wc.hInstance,&events)};
    const HWND w=fixture.handle;
    CHECK(w);
    auto dispatch=[&] {
        MSG msg{};
        while (PeekMessageW(&msg,w,0,0,PM_REMOVE)) DispatchMessageW(&msg);
    };
    spin::Input input(false);
    CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,100));
    dispatch();
    CHECK(input.dragging() && GetCapture()==w && events.down==1);
    input.reset();
    dispatch();
    CHECK(!input.dragging() && !GetCapture() && events.cancel==1 && !events.up);
    CHECK(!input.forward(w,mapped,WM_LBUTTONUP,0,110));

    // The first new press after cancellation must neither be swallowed nor
    // counted as the second click of the cancelled sequence.
    CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,120));
    CHECK(input.forward(w,mapped,WM_LBUTTONUP,0,130));
    dispatch();
    CHECK(events.down==2 && events.up==1 && !events.doubleClick && !input.dragging() && !GetCapture());

    // Moving past the drag threshold cancels a potential double click, even
    // if the pointer comes back or the only distant sample is button-up.
    const POINT away{mapped.x+GetSystemMetrics(SM_CXDRAG)+1,mapped.y};
    for (bool comeBack : {true,false}) {
        input.reset();
        dispatch();
        const int before=events.down;
        CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,200));
        if (comeBack) CHECK(input.forward(w,away,WM_MOUSEMOVE,0,201));
        CHECK(input.forward(w,comeBack?mapped:away,WM_LBUTTONUP,0,202));
        CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,203));
        CHECK(input.forward(w,mapped,WM_LBUTTONUP,0,204));
        dispatch();
        CHECK(events.down==before+2 && !events.doubleClick && !GetCapture());
    }
    // The last ordinary click still starts a fresh double click.
    CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,205));
    CHECK(input.forward(w,mapped,WM_LBUTTONUP,0,206));
    dispatch();
    CHECK(events.doubleClick==1 && !input.dragging() && !GetCapture());

    // WM_MOUSELEAVE may arrive while capture still belongs to the control.
    // Finishing outside must clear its hover after the up, exactly once.
    input.reset();
    dispatch();
    const int leaves=events.leave;
    const POINT outside{250,250};
    for (bool returnInside : {true,false}) {
        CHECK(input.forward(w,mapped,WM_LBUTTONDOWN,0,300));
        dispatch();
        CHECK(GetCapture()==w);
        CHECK(input.forward(w,{},WM_MOUSELEAVE,0,301));
        CHECK(input.forward(w,outside,WM_MOUSEMOVE,0,302));
        dispatch();
        CHECK(events.leave==leaves && GetCapture()==w);
        CHECK(input.forward(w,returnInside?mapped:outside,WM_LBUTTONUP,0,303));
        dispatch();
        CHECK(!GetCapture() && events.leave==leaves+int(!returnInside));
    }
    CHECK(input.forward(w,{},WM_MOUSELEAVE,0,304));
    dispatch();
    CHECK(events.leave==leaves+1 && !events.leftDuringCapture);
    return true;
}

bool run(HDESK desktop) {
    CHECK(SetThreadDesktop(desktop));
    CHECK(dragCase());
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=wheelWindow;
    for (const auto* type : {sourceClass,coverClass}) {
        wc.lpszClassName=type;
        CHECK(RegisterClassW(&wc));
    }
    HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    CHECK(ready);
    HWND source{};
    DWORD workerId{};
    Wheel sourceWheel;
    std::thread worker([&] {
        if (SetThreadDesktop(desktop)) {
            workerId=GetCurrentThreadId();
            source=makeWindow(sourceClass,WS_EX_LAYERED|WS_EX_TRANSPARENT,sourceWheel);
            if (source && !(SetLayeredWindowAttributes(source,0,0,LWA_ALPHA) &&
                SetWindowPos(source,HWND_TOP,0,0,0,0,placement|SWP_SHOWWINDOW))) {
                DestroyWindow(source);
                source=nullptr;
            }
        }
        SetEvent(ready);
        if (!source) return;
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) DispatchMessageW(&msg);
        DestroyWindow(source);
    });
    WaitForSingleObject(ready,INFINITE);
    CloseHandle(ready);
    const bool passed=source &&
        wheelCase(source,sourceWheel,Cover::None,WM_MOUSEWHEEL,WHEEL_DELTA) &&
        wheelCase(source,sourceWheel,Cover::Normal,WM_MOUSEWHEEL,-WHEEL_DELTA) &&
        wheelCase(source,sourceWheel,Cover::Normal,WM_MOUSEHWHEEL,WHEEL_DELTA) &&
        wheelCase(source,sourceWheel,Cover::Unanchored,WM_MOUSEWHEEL,WHEEL_DELTA) &&
        wheelCase(source,sourceWheel,Cover::Topmost,WM_MOUSEWHEEL,WHEEL_DELTA);
    if (source) PostThreadMessageW(workerId,WM_QUIT,0,0);
    worker.join();
    CHECK(source);
    return passed;
}
}

int main() {
    // No SwitchDesktop, simulated user input or foreground activation.
    // Suppress the default hidden IME windows in this fixture process so they
    // cannot provide an accidental Z-order anchor.
    if (!ImmDisableIME(DWORD(-1))) {
        std::puts("Could not disable IME windows for the input fixture.");
        return 1;
    }
    wchar_t name[48]{};
    swprintf_s(name,L"SpinAny.InputTest.%lu",GetCurrentProcessId());
    HDESK desktop{};
    // CreateDesktop assigns the caller to the new desktop. Isolate that change
    // to the driver thread so the main thread can close the handle afterward.
    bool passed{};
    std::thread driver([&] {
        desktop=CreateDesktopW(name,nullptr,nullptr,0,DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS,nullptr);
        if (desktop) passed=run(desktop);
        else std::printf("Could not create private test desktop (%lu).\n",GetLastError());
    });
    driver.join();
    if (desktop) CloseDesktop(desktop);
    if (passed) {
        std::puts("Private desktop drag cancellation, click and hover tracking, Chromium wheel delivery and window state restoration passed.");
        return 0;
    }
    return 1;
}
