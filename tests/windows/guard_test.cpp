// Only touches our own unshown windows. No capture, hooks or WebView2.
#include "window/veil.h"
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>

using namespace spin;
namespace {
constexpr wchar_t type[] = L"SpinAny.GuardTest", marker[] = L"SpinAny.Veil";
constexpr COLORREF key = RGB(27, 14, 103);
constexpr BYTE alpha = 179, changed = 91;

#define CHECK(expr) do { if (!(expr)) { std::printf("Guard test failed at line %d: %s\n", \
    __LINE__, #expr); return false; } } while (false)

// No other child processes are launched during the normal-lifetime test.
DWORD onlyChild() {
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{sizeof e};
    DWORD child{};
    for (BOOL more = Process32FirstW(list, &e); more; more = Process32NextW(list, &e)) {
        if (e.th32ParentProcessID != GetCurrentProcessId()) continue;
        if (child) { child = MAXDWORD; break; }
        child = e.th32ProcessID;
    }
    CloseHandle(list);
    return child;
}

bool layers(HWND w, DWORD expected, BYTE opacity = alpha) {
    DWORD flags{};
    BYTE a{};
    COLORREF k{};
    if (!expected) return !(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_LAYERED);
    return GetLayeredWindowAttributes(w, &k, &a, &flags) && flags == expected &&
           (!(flags & LWA_COLORKEY) || k == key) && (!(flags & LWA_ALPHA) || a == opacity);
}

HWND first{}, second{};
bool secondVisible{};
constexpr UINT freeze = WM_APP + 1;
struct FrozenWindow {
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE resume = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread{};
    HWND window{};

    static DWORD WINAPI create(void* context) {
        auto& self = *static_cast<FrozenWindow*>(context);
        self.window = CreateWindowExW(WS_EX_TOOLWINDOW, type, nullptr, WS_POPUP, 0, 0, 32, 32,
            nullptr, nullptr, GetModuleHandleW(nullptr), &self);
        SetEvent(self.ready);
        MSG message{};
        while (self.window && GetMessageW(&message, nullptr, 0, 0) > 0)
            DispatchMessageW(&message);
        return 0;
    }
    ~FrozenWindow() {
        if (resume) SetEvent(resume);
        if (thread) {
            if (WaitForSingleObject(ready, 4000) != WAIT_OBJECT_0) ExitProcess(2);
            if (window) PostMessageW(window, WM_CLOSE, 0, 0);
            if (WaitForSingleObject(thread, 4000) != WAIT_OBJECT_0) ExitProcess(2);
            CloseHandle(thread);
        }
        if (ready) CloseHandle(ready);
        if (resume) CloseHandle(resume);
    }
};
LRESULT CALLBACK testWindow(HWND w, UINT msg, WPARAM keyId, LPARAM data) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(w, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(data)->lpCreateParams));
    if (const auto fixture = reinterpret_cast<FrozenWindow*>(GetWindowLongPtrW(w, GWLP_USERDATA))) {
        if (msg == freeze) {
            SetEvent(fixture->ready);
            WaitForSingleObject(fixture->resume, 3500);
            return 0;
        }
        if (msg == WM_DESTROY) PostQuitMessage(0);
    }
    if (msg == WM_STYLECHANGING && w == first && int(keyId) == GWL_EXSTYLE &&
        !(reinterpret_cast<STYLESTRUCT*>(data)->styleNew & WS_EX_LAYERED))
        secondVisible = layers(second, LWA_ALPHA | LWA_COLORKEY);
    return DefWindowProcW(w, msg, keyId, data);
}

void pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
}

bool frozenRecovery(HWND other, HWND fresh) {
    FrozenWindow app;
    CHECK(app.ready && app.resume);
    app.thread = CreateThread(nullptr, 0, FrozenWindow::create, &app, 0, nullptr);
    CHECK(app.thread && WaitForSingleObject(app.ready, 4000) == WAIT_OBJECT_0 && app.window);
    Veil stalled, responsive;
    CHECK(stalled.hide(app.window) && (!other || responsive.hide(other)));
    CHECK(ResetEvent(app.ready) && PostMessageW(app.window, freeze, 0, 0));
    CHECK(WaitForSingleObject(app.ready, 4000) == WAIT_OBJECT_0);
    const auto start = GetTickCount64();
    stalled.restore();
    CHECK(GetTickCount64() - start < 1200);
    CHECK(layers(app.window, LWA_ALPHA, 255));
    CHECK(GetPropW(app.window, marker)); // The helper still owns style cleanup.
    // The helper must also acknowledge a new source while this one is frozen.
    Veil added;
    CHECK(added.hide(fresh));
    added.restore();
    CHECK(SetEvent(app.resume));
    const auto until = GetTickCount64() + 4000;
    while (GetTickCount64() < until && GetPropW(app.window, marker)) pump();
    CHECK(!GetPropW(app.window, marker) && !GetPropW(app.window, L"SpinAny.Original"));
    CHECK(layers(app.window, 0) && !(GetWindowLongW(app.window, GWL_EXSTYLE) & WS_EX_TRANSPARENT));
    if (other) {
        CHECK(responsive.intact());
        responsive.restore();
        CHECK(!GetPropW(other, marker) && layers(other, LWA_ALPHA | LWA_COLORKEY));
    }
    return true;
}

bool recovery(HWND a, HWND b, HWND c) {
    first = a;
    second = b;
    wchar_t path[MAX_PATH], args[MAX_PATH + 100];
    CHECK(GetModuleFileNameW(nullptr, path, MAX_PATH));
    swprintf_s(args, L"\"%ls\" --drop %p %p %p", path, a, b, c);
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION child{};
    CHECK(CreateProcessW(path, args, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &child));
    CloseHandle(child.hThread);
    const auto until = GetTickCount64() + 8000;
    // Our child and its helper send synchronous style-change messages here.
    while (GetTickCount64() < until && WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT) pump();
    DWORD status{};
    GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hProcess);
    CHECK(status == 43);
    while (GetTickCount64() < until && (GetPropW(a, marker) || GetPropW(b, marker) || GetPropW(c, marker)))
        pump();
    CHECK(!GetPropW(a, marker) && !GetPropW(b, marker) && !GetPropW(c, marker));
    CHECK(secondVisible); // First app's style callback cannot hold the second app invisible.
    CHECK(!(GetWindowLongW(a,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
    CHECK(!(GetWindowLongW(b,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
    CHECK(GetWindowLongW(c,GWL_EXSTYLE)&WS_EX_TRANSPARENT);
    CHECK(layers(a, 0) && layers(b, LWA_ALPHA | LWA_COLORKEY) && layers(c, LWA_ALPHA, changed));
    return true;
}

bool run() {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = testWindow;
    wc.lpszClassName = type;
    CHECK(RegisterClassW(&wc));
    auto make = [&](DWORD flags) {
        HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | (flags ? WS_EX_LAYERED : 0),
            type, nullptr, WS_POPUP, 0, 0, 32, 32, nullptr, nullptr, wc.hInstance, nullptr);
        if (flags && !SetLayeredWindowAttributes(window, key, alpha, flags)) return HWND{};
        return window;
    };
    HWND a = make(0), b = make(LWA_ALPHA | LWA_COLORKEY), c = make(LWA_COLORKEY);
    CHECK(a && b && c);
    CHECK(SetWindowLongW(c,GWL_EXSTYLE,GetWindowLongW(c,GWL_EXSTYLE)|WS_EX_TRANSPARENT));
    Veil one, two, three, duplicate;
    wchar_t eventName[64]{};
    swprintf_s(eventName,L"Local\\SpinAny.GuardTest.%lu",GetCurrentProcessId());
    SECURITY_ATTRIBUTES inheritable{sizeof inheritable,nullptr,TRUE};
    HANDLE unrelated=CreateEventW(&inheritable,TRUE,FALSE,eventName);
    CHECK(unrelated);
    const bool armed=one.hide(a);
    CloseHandle(unrelated);
    HANDLE inherited=OpenEventW(SYNCHRONIZE,FALSE,eventName);
    const DWORD openError=inherited?ERROR_SUCCESS:GetLastError();
    if (inherited) CloseHandle(inherited);
    CHECK(armed && openError==ERROR_FILE_NOT_FOUND);
    CHECK(two.hide(b) && three.hide(c) && !duplicate.hide(a));
    CHECK((GetWindowLongW(a,GWL_EXSTYLE)&WS_EX_TRANSPARENT) &&
          (GetWindowLongW(b,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
    const auto guard = onlyChild();
    CHECK(guard && guard != MAXDWORD);
    for (int i = 0; i != 4; ++i) {
        CHECK(one.peek() && two.peek() && three.peek() && one.peek());
        CHECK(GetPropW(a, marker) && !duplicate.hide(a));
        CHECK(one.peeking() && one.intact() && two.intact() && three.intact());
        CHECK(!(GetWindowLongW(a,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
        CHECK(!(GetWindowLongW(b,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
        CHECK(GetWindowLongW(c,GWL_EXSTYLE)&WS_EX_TRANSPARENT);
        CHECK(layers(a, 0) && layers(b, LWA_ALPHA | LWA_COLORKEY) && layers(c, LWA_COLORKEY));
        CHECK(one.unpeek() && two.unpeek() && three.unpeek() && three.unpeek());
        CHECK(!three.peeking() && one.intact() && two.intact() && three.intact());
    }
    two.restore();
    CHECK(!GetPropW(b, marker) && layers(b, LWA_ALPHA | LWA_COLORKEY));
    CHECK(one.intact() && three.intact() && two.hide(b));
    CHECK(onlyChild() == guard);
    // A window can change its own style or opacity during native interaction.
    CHECK(one.peek());
    LONG style = GetWindowLongW(a, GWL_EXSTYLE);
    CHECK(SetWindowLongW(a, GWL_EXSTYLE, style | WS_EX_LAYERED));
    CHECK(SetLayeredWindowAttributes(a, key, changed, LWA_ALPHA));
    CHECK(!one.intact() && !one.unpeek());
    one.restore();
    CHECK(!GetPropW(a, marker) && layers(a, LWA_ALPHA, changed));
    CHECK(SetWindowLongW(a, GWL_EXSTYLE, style));
    two.restore();
    CHECK(three.peek());
    CHECK(SetLayeredWindowAttributes(c, key, changed, LWA_ALPHA));
    CHECK(!three.intact() && !three.unpeek());
    three.restore();
    CHECK(!GetPropW(c, marker) && layers(c, LWA_ALPHA, changed) && !onlyChild());
    CHECK(SetLayeredWindowAttributes(c, key, alpha, LWA_COLORKEY));
    CHECK(recovery(a, b, c));
    CHECK(one.hide(a) && two.hide(b));
    Veil::recover(GetCurrentProcessId());
    CHECK(!GetPropW(a,marker) && !GetPropW(b,marker) && !GetPropW(a,L"SpinAny.Original"));
    CHECK(layers(a,0) && layers(b,LWA_ALPHA | LWA_COLORKEY));
    one.restore();
    two.restore();
    CHECK(frozenRecovery(b, a));
    CHECK(frozenRecovery(nullptr, a));
    DestroyWindow(a);
    DestroyWindow(b);
    DestroyWindow(c);
    std::puts("Shared guard, native peek, layered windows, crash recovery and suspended message loop passed.");
    return true;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--guard"))
        return guardMain(wcsstr(GetCommandLineW(), L"--guard "));
    if (argc == 5 && !wcscmp(argv[1], L"--drop")) {
        Veil v[3];
        HWND w{};
        for (int i = 0; i < 3; ++i) {
            wchar_t name[64]{};
            swscanf_s(argv[i+2], L"%p", &w);
            if (!GetClassNameW(w, name, 64) || wcscmp(name, type) || !v[i].hide(w)) return 2;
        }
        if (!v[2].peek() || !SetLayeredWindowAttributes(w, key, changed, LWA_ALPHA)) return 3;
        ExitProcess(43); // Skip all three destructors.
    }
    return run() ? 0 : 1;
}
