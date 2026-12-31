#include "help.h"
#include "system.h"
#include <algorithm>

namespace spin {
namespace {
constexpr int width = 424, height = 554;
constexpr wchar_t className[] = L"SpinAny.Help";
constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
constexpr DWORD exStyle = WS_EX_DLGMODALFRAME;
HWND help{};
HFONT body{};

HFONT makeFont(int size, int weight = FW_NORMAL, const wchar_t* face = L"Microsoft YaHei UI") {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face);
}

void draw(HWND hwnd, HDC dc) {
    RECT client{};
    GetClientRect(hwnd,&client);
    auto px=[&](int n){ return MulDiv(n,client.right,width); };
    bool dark=darkMode();
    SetDCBrushColor(dc,dark?RGB(28,30,35):RGB(255,255,255));
    FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(NULL_PEN));
    HFONT title=makeFont(px(30),FW_BOLD,L"Segoe UI");
    HFONT key=makeFont(px(14),FW_SEMIBOLD,L"Segoe UI");
    HFONT strong=makeFont(px(14),FW_BOLD);
    HFONT smallFont=makeFont(px(13));
    const COLORREF ink=dark?RGB(238,241,249):RGB(20,35,55),
                   muted=dark?RGB(186,197,215):RGB(69,88,112),accent=dark?RGB(145,201,255):RGB(26,80,185);
    auto text=[&](const wchar_t* value,HFONT font,COLORREF color,
                  int x,int y,int w,int h,UINT align=DT_LEFT) {
        RECT box{px(x),px(y),px(x+w),px(y+h)};
        SelectObject(dc,font);
        SetTextColor(dc,color);
        DrawTextW(dc,value,-1,&box,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|align);
    };
    auto block=[&](COLORREF color,int x,int y,int w,int h,int radius) {
        SetDCBrushColor(dc,color);
        RoundRect(dc,px(x),px(y),px(x+w),px(y+h),px(radius),px(radius));
    };
    text(L"SpinAny",title,ink,24,14,170,40);
    text(L"在任意窗口上按住组合键，即可接管。",body,muted,24,54,292,24);
    POINT back[]{{px(338),px(33)},{px(380),px(15)},{px(394),px(55)},{px(353),px(73)}};
    POINT front[]{{px(325),px(21)},{px(388),px(34)},{px(374),px(75)},{px(320),px(56)}};
    POINT edge[]{{px(332),px(28)},{px(380),px(38)},{px(379),px(42)},{px(331),px(31)}};
    SetDCBrushColor(dc,RGB(165,213,255)); Polygon(dc,back,4);
    SetDCBrushColor(dc,RGB(33,89,209));   Polygon(dc,front,4);
    SetDCBrushColor(dc,RGB(224,244,255)); Polygon(dc,edge,4);

    block(dark?RGB(34,53,78):RGB(233,243,255),24,91,376,48,13);
    text(settings.modifier.c_str(),key,accent,39,91,96,48);
    text(L"轻点右键打开菜单，拖动调整透视",strong,accent,135,91,259,48);
    constexpr const wchar_t* labels[]{L"平面旋转",L"透视倾斜",L"移动视图",L"缩放",L"临时回到原窗",L"恢复当前应用",L"全部恢复并退出"};
    const wchar_t* gestures[]{settings.centerMove?L"左拖边缘":L"左键拖动",L"右键拖动",settings.centerMove?L"左拖中心 / 中拖":L"中键拖动",L"滚动滚轮",L"按住空格",L"Backspace",L"End"};
    for (int i=0;i<7;++i) {
        int y=153+i*34+(i>=4?14:0);
        text(labels[i],body,ink,28,y,138,26);
        block(dark?RGB(44,48,56):RGB(242,245,249),168,y,87,26,8);
        text(i>=4?L"Ctrl + Alt":settings.modifier.c_str(),key,muted,168,y,87,26,DT_CENTER);
        text(L"+",key,muted,255,y,25,26,DT_CENTER);
        block(dark?RGB(32,48,68):RGB(237,244,255),280,y,116,26,8);
        text(gestures[i],i>=5?key:body,accent,280,y,116,26,DT_CENTER);
    }
    for (int y:{292,410}) {
        RECT line{px(24),px(y),px(400),px(y)+1};
        FillRect(dc,&line,GetSysColorBrush(COLOR_3DFACE));
    }
    text(L"侧脸百叶窗",strong,ink,24,419,360,24);
    text(L"移动视图到屏幕边缘，出现蓝色预览后松手停靠。",smallFont,muted,24,445,378,21);
    text(L"悬停展开，移开收起。右键菜单可指定停靠方向。",smallFont,muted,24,468,378,21);
    RestoreDC(dc,saved);
    for (HFONT font:{title,key,strong,smallFont}) DeleteObject(font);
}

LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_CREATE:
        for (int id : {14, 12, 11})
            CreateWindowExW(0, L"BUTTON", id == 14 ? L"玩法菜单" : id == 12 ? L"全部恢复" : L"退出并恢复",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        return 0;
    case WM_SETTINGCHANGE:
        theme(hwnd);
        for (int id:{14,12,11}) SetWindowTheme(GetDlgItem(hwnd,id),darkMode()?L"DarkMode_Explorer":L"Explorer",nullptr);
        InvalidateRect(hwnd,nullptr,TRUE);
        return 0;
    case WM_SIZE: {
        auto px = [&](int n) { return MulDiv(n, LOWORD(lp), width); };
        HFONT next = makeFont(px(14));
        for (int id : {14, 12, 11}) {
            HWND button = GetDlgItem(hwnd, id);
            SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
            MoveWindow(button, px(id == 14 ? 24 : id == 12 ? 152 : 280), px(500), px(120), px(34), TRUE);
        }
        if (body) DeleteObject(body);
        body = next;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DPICHANGED: {
        const auto& box = *reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, box.left, box.top, box.right-box.left, box.bottom-box.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == 14 || LOWORD(wp) == 12 || LOWORD(wp) == 11)
            PostMessageW(GetWindow(hwnd, GW_OWNER), WM_COMMAND, LOWORD(wp), 0);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        draw(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        if (body) DeleteObject(body);
        body = nullptr;
        help = nullptr;
        break;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}
} // namespace

void showHelp(HWND owner, HICON icon, bool activate) {
    if (!help) {
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = procedure;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = icon;
        wc.lpszClassName = className;
        RegisterClassW(&wc);
        POINT cursor{};
        GetCursorPos(&cursor);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor);
        const auto& work = monitor.rcWork;
        help = CreateWindowExW(exStyle, className, L"SpinAny  ·  操作指南", style, work.left, work.top,
                               width, height, owner, nullptr, wc.hInstance, nullptr);
        if (!help) return;
        SendMessageW(help,WM_SETTINGCHANGE,0,0);
        const auto dpi = GetDpiForWindow(help);
        RECT frame{};
        AdjustWindowRectExForDpi(&frame, style, FALSE, exStyle, dpi);
        const int borderX = frame.right - frame.left, borderY = frame.bottom - frame.top;
        const int clientW = (std::min)({MulDiv(width, dpi, 96), int(work.right-work.left)-borderX-20,
                                       MulDiv(work.bottom-work.top-borderY-20, width, height)});
        const int w = clientW + borderX, h = MulDiv(height, clientW, width) + borderY;
        SetWindowPos(help, nullptr, work.right-w-10, work.bottom-h-10, w, h, SWP_NOACTIVATE | SWP_NOZORDER);
    }
    ShowWindow(help, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (activate) SetForegroundWindow(help);
}

void hideHelp() {
    if (help) DestroyWindow(help);
}
} // namespace spin
