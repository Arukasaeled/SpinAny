#include "help.h"
#include "app/system.h"
#include <algorithm>

namespace spin {
namespace {
constexpr int width = 424, height = 574;
constexpr wchar_t className[] = L"SpinAny.Help";
constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
constexpr DWORD exStyle = WS_EX_DLGMODALFRAME;
HWND help{};
HFONT body{};
GuideState guideState{};

std::wstring guideTitle() {
    const auto title=guideState==GuideState::ManualPause?L"手势已暂停":
        guideState==GuideState::AutoPause?L"手势已自动暂停":L"操作指南";
    return std::wstring(productLabel)+L"  ·  "+title;
}

void placeGuide(HWND window,UINT dpi,const RECT& work,const RECT* suggested=nullptr) {
    RECT frame{};
    AdjustWindowRectExForDpi(&frame,style,FALSE,exStyle,dpi);
    const int borderX=frame.right-frame.left,borderY=frame.bottom-frame.top;
    const int availableW=work.right-work.left-borderX,availableH=work.bottom-work.top-borderY;
    constexpr int margin=10;
    const int gap=(std::min)(availableW,availableH)>2*margin ? margin : 0;
    const int clientW=(std::max)(1,(std::min)({MulDiv(width,dpi,96),availableW-2*gap,
                                             (availableH-2*gap)*width/height}));
    const int w=clientW+borderX,h=MulDiv(height,clientW,width)+borderY;
    const LONG left=work.left+gap,top=work.top+gap;
    const LONG right=(std::max)(left,work.right-w-gap),bottom=(std::max)(top,work.bottom-h-gap);
    const LONG x=suggested ? std::clamp(suggested->left,left,right) : right;
    const LONG y=suggested ? std::clamp(suggested->top,top,bottom) : bottom;
    SetWindowPos(window,nullptr,x,y,w,h,SWP_NOACTIVATE|SWP_NOZORDER);
}

void fitGuideToWorkArea(HWND window) {
    if (IsIconic(window)) return;
    RECT current{};
    MONITORINFO monitor{sizeof monitor};
    if (GetWindowRect(window,&current) &&
        GetMonitorInfoW(MonitorFromRect(&current,MONITOR_DEFAULTTONEAREST),&monitor))
        placeGuide(window,GetDpiForWindow(window),monitor.rcWork,&current);
}

bool highContrast() {
    HIGHCONTRASTW hc{sizeof hc};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof hc,&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON);
}

HFONT makeFont(int size, int weight = FW_NORMAL, const wchar_t* face = L"Microsoft YaHei UI") {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face);
}

void draw(HWND hwnd, HDC dc) {
    RECT client{};
    GetClientRect(hwnd,&client);
    auto px=[&](int n){ return MulDiv(n,client.right,width); };
    const bool contrast=highContrast(),dark=!contrast && darkMode();
    const COLORREF paper=contrast?GetSysColor(COLOR_WINDOW):dark?RGB(28,30,35):RGB(255,255,255),
                   ink=contrast?GetSysColor(COLOR_WINDOWTEXT):dark?RGB(238,241,249):RGB(20,35,55),
                   muted=contrast?ink:dark?RGB(186,197,215):RGB(69,88,112),
                   accent=contrast?GetSysColor(COLOR_HIGHLIGHTTEXT):dark?RGB(145,201,255):RGB(26,80,185),
                   highlight=contrast?GetSysColor(COLOR_HIGHLIGHT):dark?RGB(34,53,78):RGB(233,243,255),
                   gesture=contrast?highlight:dark?RGB(32,48,68):RGB(237,244,255),
                   keyBg=contrast?paper:dark?RGB(44,48,56):RGB(242,245,249);
    SetDCBrushColor(dc,paper);
    FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(NULL_PEN));
    HFONT title=makeFont(px(30),FW_BOLD,L"Segoe UI");
    HFONT key=makeFont(px(14),FW_SEMIBOLD,L"Segoe UI");
    HFONT strong=makeFont(px(14),FW_BOLD);
    HFONT smallFont=makeFont(px(13));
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
    const bool active=guideState==GuideState::Active;
    text(active?L"松开组合键后，照常点击、滚动和打字。":L"暂停时，只有退出快捷键仍可用。",
         body,muted,24,54,292,24);
    POINT back[]{{px(338),px(33)},{px(380),px(15)},{px(394),px(55)},{px(353),px(73)}};
    POINT front[]{{px(325),px(21)},{px(388),px(34)},{px(374),px(75)},{px(320),px(56)}};
    POINT edge[]{{px(332),px(28)},{px(380),px(38)},{px(379),px(42)},{px(331),px(31)}};
    SetDCBrushColor(dc,contrast?ink:RGB(165,213,255)); Polygon(dc,back,4);
    SetDCBrushColor(dc,contrast?highlight:RGB(33,89,209)); Polygon(dc,front,4);
    SetDCBrushColor(dc,contrast?accent:RGB(224,244,255)); Polygon(dc,edge,4);

    block(highlight,24,91,376,68,13);
    const auto keys=active?settings.modifier(L" + "):
        guideState==GuideState::ManualPause?L"手势已暂停":L"手势已自动暂停";
    SelectObject(dc,active?key:strong);
    SetTextColor(dc,accent);
    constexpr UINT keyFormat=DT_WORDBREAK|DT_NOPREFIX;
    RECT keyBox{px(39),px(92),px(385),px(133)};
    RECT keyBounds=keyBox;
    DrawTextW(dc,keys.c_str(),-1,&keyBounds,keyFormat|DT_CALCRECT);
    keyBox.top+=(keyBox.bottom-keyBounds.bottom)/2;
    DrawTextW(dc,keys.c_str(),-1,&keyBox,keyFormat);
    const auto instruction=active?L"按住组合键，在窗口上轻点右键打开玩法菜单。":
        guideState==GuideState::ManualPause?L"打开下方「玩法菜单」，选择「继续手势」。":
            L"离开排除的应用或退出独占全屏后自动继续。";
    text(instruction,strong,accent,39,134,346,20);
    constexpr const wchar_t* labels[]{L"平面旋转",L"透视倾斜",L"移动视图",L"缩放",L"临时回到原窗",L"恢复当前应用",L"全部恢复并退出"};
    const wchar_t* gestures[]{settings.centerMove?L"左拖边缘":L"左键拖动",L"右键拖动",settings.centerMove?L"左拖中心 / 中拖":L"中键拖动",L"滚动滚轮",L"按住空格",L"Backspace",L"End"};
    for (int i=0;i<7;++i) {
        int y=173+i*34+(i>=4?14:0);
        const bool enabled=active || i==6;
        text(labels[i],body,enabled?ink:muted,28,y,138,26);
        block(keyBg,168,y,87,26,8);
        text(i>=4?L"Ctrl + Alt":L"组合键",i>=4?key:body,muted,168,y,87,26,DT_CENTER);
        text(L"+",key,muted,255,y,25,26,DT_CENTER);
        block(enabled?gesture:keyBg,280,y,116,26,8);
        text(gestures[i],i>=5?key:body,enabled?accent:muted,280,y,116,26,DT_CENTER);
    }
    for (int y:{312,430}) {
        RECT line{px(24),px(y),px(400),px(y)+1};
        FillRect(dc,&line,GetSysColorBrush(contrast?COLOR_WINDOWTEXT:COLOR_3DFACE));
    }
    text(L"百叶窗与弧形任务轨",strong,ink,24,439,360,24);
    text(L"屏幕边缘可停靠百叶窗；弧轨可从布局菜单启用。",smallFont,muted,24,465,378,21);
    text(L"悬停右缘展开任务轨，滚轮切换窗口，离开后回缩。",smallFont,muted,24,488,378,21);
    RestoreDC(dc,saved);
    for (HFONT font:{title,key,strong,smallFont}) DeleteObject(font);
}

LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_CREATE:
        for (int id : {14, 12, 11})
            CreateWindowExW(0, L"BUTTON", id == 14 ? L"玩法菜单" : id == 12 ? L"全部恢复" : L"退出并恢复",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | (id == 14 ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
                0, 0, 0, 0, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        return 0;
    case DM_GETDEFID:
        return MAKELRESULT(14,DC_HASDEFID); // IsDialogMessage uses this for Enter.
    case WM_SETFOCUS:
        SetFocus(GetDlgItem(hwnd,14));
        return 0;
    case WM_DISPLAYCHANGE:
        fitGuideToWorkArea(hwnd);
        return 0;
    case WM_SETTINGCHANGE:
        if (wp==SPI_SETWORKAREA) {
            fitGuideToWorkArea(hwnd);
            return 0;
        }
        [[fallthrough]];
    case WM_SYSCOLORCHANGE: {
        theme(hwnd);
        const auto buttonTheme=highContrast()?nullptr:darkMode()?L"DarkMode_Explorer":L"Explorer";
        for (int id:{14,12,11}) SetWindowTheme(GetDlgItem(hwnd,id),buttonTheme,nullptr);
        InvalidateRect(hwnd,nullptr,TRUE);
        return 0;
    }
    case WM_SIZE: {
        auto px = [&](int n) { return MulDiv(n, LOWORD(lp), width); };
        HFONT next = makeFont(px(14));
        for (int id : {14, 12, 11}) {
            HWND button = GetDlgItem(hwnd, id);
            SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
            MoveWindow(button, px(id == 14 ? 24 : id == 12 ? 152 : 280), px(520), px(120), px(34), TRUE);
        }
        if (body) DeleteObject(body);
        body = next;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DPICHANGED: {
        const auto& box = *reinterpret_cast<const RECT*>(lp);
        MONITORINFO monitor{sizeof monitor};
        if (GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&monitor))
            placeGuide(hwnd,LOWORD(wp),monitor.rcWork,&box);
        else SetWindowPos(hwnd,nullptr,box.left,box.top,box.right-box.left,box.bottom-box.top,
                          SWP_NOACTIVATE|SWP_NOZORDER);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp)==IDCANCEL) DestroyWindow(hwnd);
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

void refreshHelp() {
    if (help) InvalidateRect(help,nullptr,FALSE);
}

void setHelpState(GuideState state) {
    if (guideState==state) return;
    guideState=state;
    if (help) {
        SetWindowTextW(help,guideTitle().c_str());
        refreshHelp();
    }
}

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
        const bool found=GetMonitorInfoW(MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY),&monitor)!=FALSE;
        const auto& work = monitor.rcWork;
        help = CreateWindowExW(exStyle, className, guideTitle().c_str(), style, work.left, work.top,
                               width, height, owner, nullptr, wc.hInstance, nullptr);
        if (!help) return;
        SendMessageW(help,WM_SETTINGCHANGE,0,0);
        if (found) placeGuide(help,GetDpiForWindow(help),work);
    }
    ShowWindow(help, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (activate) SetForegroundWindow(help);
}

void hideHelp() {
    if (help) DestroyWindow(help);
}
void focusHelp() {
    if (help && SetForegroundWindow(help)) SetFocus(GetDlgItem(help,14));
}
void helpMenuPoint(POINT& p) {
    RECT box{};
    if (help && GetWindowRect(GetDlgItem(help,14),&box)) p={box.left,box.top};
}
bool helpMessage(MSG& message) {
    // Let the native dialog manager handle Tab, Enter and Escape for the guide.
    return help && message.message>=WM_KEYFIRST && message.message<=WM_KEYLAST &&
        (message.hwnd==help || IsChild(help,message.hwnd)) && IsDialogMessageW(help,&message);
}
} // namespace spin
