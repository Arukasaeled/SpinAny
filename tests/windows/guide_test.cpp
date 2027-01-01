// Drive the guide on a private desktop without sending global keystrokes.
#include "ui/help.h"
#include <cstdio>
#include <thread>

namespace {
constexpr wchar_t testClass[]=L"SpinAny.GuideTest";
UINT command;
#define CHECK(expr) do { if (!(expr)) { std::printf("Guide test failed at line %d: %s\n", \
    __LINE__, #expr); return false; } } while (false)

LRESULT CALLBACK host(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if (message==WM_COMMAND) { command=LOWORD(wp); return 0; }
    return DefWindowProcW(window,message,wp,lp);
}

bool key(WPARAM vk,bool shift=false) {
    BYTE state[256]{};
    if (!GetKeyboardState(state)) return false;
    const auto before=state[VK_SHIFT];
    if (shift) {
        state[VK_SHIFT]|=0x80;
        if (!SetKeyboardState(state)) return false;
    }
    MSG message{GetFocus(),WM_KEYDOWN,vk,0,0,{0,0}};
    const bool handled=spin::helpMessage(message);
    if (shift) {
        state[VK_SHIFT]=before;
        if (!SetKeyboardState(state)) return false;
    }
    while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
    return handled;
}

bool verify(HWND owner) {
    constexpr UINT menu=14, restore=12, exit=11;
    spin::setHelpState(spin::GuideState::ManualPause);
    spin::showHelp(owner,nullptr,false);
    const HWND guide=GetWindow(owner,GW_ENABLEDPOPUP);
    CHECK(guide && guide!=owner && IsWindowVisible(guide) && !GetFocus());
    const auto titleContains=[&](const wchar_t* phrase) {
        wchar_t title[100]{};
        return GetWindowTextW(guide,title,100)>0 && wcsstr(title,phrase);
    };
    CHECK(titleContains(spin::productLabel) && titleContains(L"手势已暂停"));
    MONITORINFO monitor{sizeof monitor};
    CHECK(GetMonitorInfoW(MonitorFromWindow(guide,MONITOR_DEFAULTTONEAREST),&monitor));
    const auto& work=monitor.rcWork;
    const auto fits=[&] {
        RECT frame{},client{};
        CHECK(GetWindowRect(guide,&frame) && GetClientRect(guide,&client));
        CHECK(frame.left>=work.left && frame.top>=work.top && frame.right<=work.right && frame.bottom<=work.bottom);
        MapWindowPoints(guide,nullptr,reinterpret_cast<POINT*>(&client),2);
        for (int id:{menu,restore,exit}) {
            RECT button{};
            CHECK(GetWindowRect(GetDlgItem(guide,id),&button));
            CHECK(button.right>button.left && button.bottom>button.top);
            CHECK(button.left>=client.left && button.top>=client.top && button.right<=client.right && button.bottom<=client.bottom);
        }
        return true;
    };
    CHECK(fits());
    // Simulate Windows suggesting a larger rectangle when the guide crosses
    // to a high-DPI monitor near the bottom of its work area.
    RECT suggested{work.left,work.top+(work.bottom-work.top)/2,
                   work.right,work.bottom+(work.bottom-work.top)/4};
    SendMessageW(guide,WM_DPICHANGED,MAKELONG(192,192),reinterpret_cast<LPARAM>(&suggested));
    CHECK(fits());
    // Simulate the guide being left outside the new usable area after the
    // taskbar moves or the monitor arrangement changes.
    const auto leaveWorkArea=[&] {
        RECT frame{};
        return SetWindowPos(guide,nullptr,work.right-50,work.bottom-50,0,0,
                   SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE) &&
               GetWindowRect(guide,&frame) && frame.right>work.right && frame.bottom>work.bottom;
    };
    CHECK(leaveWorkArea());
    SendMessageW(guide,WM_SETTINGCHANGE,SPI_SETWORKAREA,0);
    CHECK(fits() && !GetFocus());
    SetActiveWindow(guide);
    const auto hasFocus=[guide](UINT id) { return GetFocus()==GetDlgItem(guide,id); };
    const auto pressEnter=[](UINT expected) {
        command=0;
        return key(VK_RETURN) && command==expected;
    };
    CHECK(hasFocus(menu));
    CHECK(pressEnter(menu));
    CHECK(key(VK_TAB) && hasFocus(restore) && pressEnter(restore));
    spin::setHelpState(spin::GuideState::AutoPause);
    CHECK(titleContains(L"自动暂停") && hasFocus(restore) && fits());
    spin::setHelpState(spin::GuideState::Active);
    CHECK(titleContains(spin::productLabel) && titleContains(L"操作指南") && hasFocus(restore) && fits());
    CHECK(key(VK_TAB) && hasFocus(exit) && pressEnter(exit));
    CHECK(key(VK_TAB) && hasFocus(menu));
    CHECK(key(VK_TAB,true) && hasFocus(exit));
    CHECK(leaveWorkArea());
    SendMessageW(guide,WM_DISPLAYCHANGE,32,MAKELPARAM(work.right-work.left,work.bottom-work.top));
    CHECK(fits() && hasFocus(exit));
    CHECK(key(VK_ESCAPE) && !IsWindow(guide));
    return true;
}

bool run() {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=host;
    wc.lpszClassName=testClass;
    CHECK(RegisterClassW(&wc));
    const HWND owner=CreateWindowW(testClass,L"",WS_POPUP,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    CHECK(owner);
    const bool passed=verify(owner);
    spin::hideHelp();
    DestroyWindow(owner);
    return passed;
}
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t name[64]{};
    swprintf_s(name,L"%ls.%lu",testClass,GetCurrentProcessId());
    HDESK desktop{};
    bool passed{};
    std::thread driver([&] {
        // CreateDesktop associates the driver with the private desktop.
        desktop=CreateDesktopW(name,nullptr,nullptr,0,
            DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS,nullptr);
        if (desktop) passed=run();
        else std::printf("Could not create private test desktop (%lu).\n",GetLastError());
    });
    driver.join();
    if (desktop) CloseDesktop(desktop);
    if (passed) std::puts("Guide pause status, display bounds, Enter, Tab, reverse Tab and Escape passed on a private desktop.");
    return passed ? 0 : 1;
}
