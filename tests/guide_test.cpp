// Drive the guide on a private desktop without sending global keystrokes.
#include "help.h"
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
    spin::showHelp(owner,nullptr,false);
    const HWND guide=GetWindow(owner,GW_ENABLEDPOPUP);
    CHECK(guide && guide!=owner && IsWindowVisible(guide) && !GetFocus());
    SetActiveWindow(guide);
    const auto hasFocus=[guide](UINT id) { return GetFocus()==GetDlgItem(guide,id); };
    const auto pressEnter=[](UINT expected) {
        command=0;
        return key(VK_RETURN) && command==expected;
    };
    CHECK(hasFocus(menu));
    CHECK(pressEnter(menu));
    CHECK(key(VK_TAB) && hasFocus(restore) && pressEnter(restore));
    CHECK(key(VK_TAB) && hasFocus(exit) && pressEnter(exit));
    CHECK(key(VK_TAB) && hasFocus(menu));
    CHECK(key(VK_TAB,true) && hasFocus(exit));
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
    if (passed) std::puts("Guide initial Enter, Tab, reverse Tab and Escape passed on a private desktop.");
    return passed ? 0 : 1;
}
