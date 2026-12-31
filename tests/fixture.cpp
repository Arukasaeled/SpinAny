// Test target only. Pass --web for a local page running in the installed WebView2 runtime.
#include <windows.h>
#include <windowsx.h>
#include <filesystem>
#include <string>
#include <wrl.h>
#include <WebView2.h>

#pragma comment(lib, "WebView2LoaderStatic.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "uuid.lib")

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

namespace {
bool webMode, blue, dragging;
HWND edit;
POINT start;
int clicks, drags, wheels;
constexpr RECT pad{20,80,380,230}, marker{15,250,45,280};
ComPtr<ICoreWebView2Controller> controller;
ComPtr<ICoreWebView2> browser;
HANDLE browserProcess;
std::filesystem::path profile;

void publish(HWND hwnd) {
    wchar_t text[256]{};
    GetWindowTextW(edit, text, 256);
    const auto status = L"ready click=" + std::to_wstring(clicks) + L" drag=" + std::to_wstring(drags)
        + L" wheel=" + std::to_wstring(wheels) + L" text=" + text;
    SetWindowTextW(hwnd, status.c_str());
}

constexpr wchar_t page[] = LR"html(<!doctype html>
<meta charset="utf-8">
<style>
body {margin:0; overflow:hidden; font:15px sans-serif; user-select:none}
button,input,div {position:absolute; box-sizing:border-box}
button {left:20px;top:20px;width:100px;height:40px}
input {left:140px;top:20px;width:240px;height:40px}
#pad {left:20px;top:80px;width:360px;height:150px;background:#e4edf5;text-align:center;line-height:150px}
#marker {left:15px;top:250px;width:30px;height:30px;background:red}
</style>
<button id="tap">Click</button><input id="edit" autocomplete="off">
<div id="pad">Chromium / drag or scroll</div><div id="marker"></div>
<script>
const tap=document.querySelector('#tap'), edit=document.querySelector('#edit');
const pad=document.querySelector('#pad'), marker=document.querySelector('#marker');
let clicks=0, drags=0, wheels=0, start=null, blue=false;
function publish() {
    document.title='ready click='+clicks+' drag='+drags+' wheel='+wheels+' text='+edit.value;
}
tap.onclick=()=>{++clicks;publish()};
edit.oninput=publish;
pad.onmousedown=e=>{if(e.button===0) start=[e.clientX,e.clientY]};
window.onmouseup=e=>{
    if(start && (start[0]!==e.clientX || start[1]!==e.clientY)) {++drags;publish()}
    start=null;
};
pad.onwheel=e=>{e.preventDefault();++wheels;publish()};
setInterval(()=>{blue=!blue;marker.style.background=blue?'blue':'red'},250);
requestAnimationFrame(()=>requestAnimationFrame(publish));
</script>)html";

HRESULT reportError(HWND hwnd, HRESULT result) {
    if (FAILED(result) && IsWindow(hwnd)) {
        wchar_t msg[64]{};
        swprintf_s(msg, L"WebView2 failure 0x%08lX", static_cast<unsigned long>(result));
        SetWindowTextW(hwnd, msg);
    }
    return S_OK;
}

HRESULT attachBrowser(HWND hwnd, ICoreWebView2Controller* view) {
    controller = view;
    ComPtr<ICoreWebView2Controller3> scaled;
    if (SUCCEEDED(controller.As(&scaled))) {
        scaled->put_ShouldDetectMonitorScaleChanges(FALSE);
        scaled->put_RasterizationScale(1.0);
    }
    controller->put_Bounds({0,0,400,300});
    controller->put_IsVisible(TRUE);
    HRESULT hr = view->get_CoreWebView2(&browser);
    if (FAILED(hr)) return hr;
    UINT32 pid{};
    browser->get_BrowserProcessId(&pid);
    browserProcess = OpenProcess(SYNCHRONIZE, FALSE, pid);
    EventRegistrationToken token{};
    hr = browser->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [hwnd](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                LPWSTR title = nullptr;
                if (SUCCEEDED(sender->get_DocumentTitle(&title)) && title) {
                    if (wcsncmp(title, L"ready ", 6) == 0) SetWindowTextW(hwnd, title);
                    CoTaskMemFree(title);
                }
                return S_OK;
            }).Get(), &token);
    return FAILED(hr) ? hr : browser->NavigateToString(page);
}

HRESULT startBrowser(HWND hwnd) {
    wchar_t tmp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, tmp)) return HRESULT_FROM_WIN32(GetLastError());
    auto dir = std::filesystem::path(tmp) / (L"SpinAny-fixture-" + std::to_wstring(GetCurrentProcessId())
                                               + L"-" + std::to_wstring(GetTickCount64()));
    if (!CreateDirectoryW(dir.c_str(), nullptr)) return HRESULT_FROM_WIN32(GetLastError());
    profile = dir;
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",
        L"--disable-background-mode --disable-background-networking --disable-extensions "
        L"--disable-sync --disable-component-update --no-first-run");
    return CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !IsWindow(hwnd)) return reportError(hwnd, result);
                return reportError(hwnd, env->CreateCoreWebView2Controller(hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT result, ICoreWebView2Controller* view) -> HRESULT {
                            if (FAILED(result) || !IsWindow(hwnd)) return reportError(hwnd, result);
                            return reportError(hwnd, attachBrowser(hwnd, view));
                        }).Get()));
            }).Get());
}

LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_DESTROY) {
        if (controller) controller->Close();
        browser.Reset();
        controller.Reset();
        PostQuitMessage(0);
        return 0;
    }
    if (message == WM_TIMER && wp == 1) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (webMode) return DefWindowProcW(hwnd, message, wp, lp);
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (message) {
    case WM_TIMER:
        blue = !blue;
        InvalidateRect(hwnd, &marker, FALSE);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == 1 && HIWORD(wp) == BN_CLICKED) ++clicks;
        else if (LOWORD(wp) != 2 || HIWORD(wp) != EN_CHANGE) break;
        publish(hwnd);
        return 0;
    case WM_LBUTTONDOWN:
        if (PtInRect(&pad, p)) {
            start = p;
            dragging = true;
            SetCapture(hwnd);
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging && (start.x != p.x || start.y != p.y)) {
            ++drags;
            publish(hwnd);
        }
        dragging = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL:
        ScreenToClient(hwnd, &p);
        if (PtInRect(&pad, p)) {
            ++wheels;
            publish(hwnd);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(hwnd, &ps);
        auto brush = CreateSolidBrush(blue ? RGB(0,0,255) : RGB(255,0,0));
        FillRect(dc, &marker, brush);
        DeleteObject(brush);
        auto area = pad;
        brush = CreateSolidBrush(RGB(228,237,245));
        FillRect(dc, &area, brush);
        DeleteObject(brush);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, L"Win32 / drag or scroll", -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    webMode = wcsstr(args, L"--web") != nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    WNDCLASSW wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = instance;
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"SpinAnyFixture";
    RegisterClassW(&wc);
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const DWORD exStyle = wcsstr(args,L"--topmost") ? WS_EX_TOPMOST : 0;
    HWND hwnd = CreateWindowExW(exStyle, wc.lpszClassName, L"loading", WS_POPUP | WS_CLIPCHILDREN,
        area.right - 420, area.bottom - 320, 400, 300, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 2;
    SetTimer(hwnd, 1, 45000, nullptr);
    if (!webMode) {
        // Like Windows 11 Explorer, this child owns the caption hit tests
        // while the top-level window reports HTCLIENT for the whole strip.
        WNDCLASSW bar = wc;
        bar.lpszClassName = L"SpinAnyFixture.Caption";
        bar.lpfnWndProc = [](HWND w, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            if (msg == WM_NCHITTEST) {
                POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(w, &p);
                return p.x < 200 ? HTCAPTION : p.x < 260 ? HTMINBUTTON : p.x < 320 ? HTMAXBUTTON : HTCLOSE;
            }
            return DefWindowProcW(w, msg, wp, lp);
        };
        if (!RegisterClassW(&bar) || !CreateWindowExW(0, bar.lpszClassName, nullptr, WS_CHILD | WS_VISIBLE,
                0, 0, 380, 18, hwnd, nullptr, instance, nullptr)) return 3;
        CreateWindowExW(0, L"BUTTON", L"Click", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            20, 20, 100, 40, hwnd, reinterpret_cast<HMENU>(1), instance, nullptr);
        edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            140, 20, 240, 40, hwnd, reinterpret_cast<HMENU>(2), instance, nullptr);
        SetTimer(hwnd, 2, 250, nullptr);
    }
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    if (webMode) reportError(hwnd, startBrowser(hwnd));
    else publish(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    if (browserProcess) {
        WaitForSingleObject(browserProcess, 2500);
        CloseHandle(browserProcess);
    }
    if (!profile.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(profile, ec);
    }
    return 0;
}
