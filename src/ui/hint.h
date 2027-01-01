#pragma once
#include "window/surface.h"
#include <numbers>

namespace spin {
class Hint {
    HWND hwnd{};
    std::wstring label;
    ULONGLONG start{},released{};
    BYTE opacity{},releaseOpacity{};
    Bounds position{};
    static LRESULT CALLBACK procedure(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==WM_PAINT) {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(h,&ps);
            RECT r{};
            GetClientRect(h,&r);
            wchar_t title[100]{};
            GetWindowTextW(h,title,100);
            SetDCBrushColor(dc,*title?RGB(23,32,47):RGB(59,150,246));
            FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SetBkMode(dc,TRANSPARENT);
            SetTextColor(dc,RGB(240,248,255));
            auto font=CreateFontW(-16,0,0,0,FW_MEDIUM,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Segoe UI");
            auto old=SelectObject(dc,font);
            DrawTextW(dc,title,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(dc,old);
            DeleteObject(font);
            EndPaint(h,&ps);
            return 0;
        }
        if (msg==WM_NCHITTEST) return HTTRANSPARENT;
        return DefWindowProcW(h,msg,wp,lp);
    }
    void show(Bounds b,const wchar_t* text) {
        if (!hwnd) {
            WNDCLASSW wc{};
            wc.lpfnWndProc=procedure;
            wc.lpszClassName=L"SpinAny.Hint";
            wc.hInstance=GetModuleHandleW(nullptr);
            RegisterClassW(&wc);
            hwnd=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT|WS_EX_LAYERED,
                wc.lpszClassName,L"",WS_POPUP,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
            if (!hwnd) return;
        }
        if (!start || released || label.empty()!=(*text==0)) start=GetTickCount64();
        released=0;
        if (label!=text) { label=text; SetWindowTextW(hwnd,text); InvalidateRect(hwnd,nullptr,FALSE); }
        fade();
        if (b.left==position.left && b.top==position.top && b.right==position.right &&
            b.bottom==position.bottom && IsWindowVisible(hwnd)) return;
        if (SetWindowPos(hwnd,HWND_TOPMOST,b.left,b.top,b.right-b.left,b.bottom-b.top,
                         SWP_NOACTIVATE|SWP_SHOWWINDOW)) position=b;
    }
public:
    void preview(Bounds b,int edge,int width) {
        if (edge==0) b.right=b.left+width;
        if (edge==1) b.left=b.right-width;
        if (edge==2) b.bottom=b.top+width;
        if (edge==3) b.top=b.bottom-width;
        show(b,L"");
    }
    void angle(Surface& v,Gesture gesture) {
        auto p=v.motion().place.pose;
        auto b=v.plane().bounds();
        const auto work=workArea(v.motion().place.center);
        int x=std::clamp(b.left+12,work.left,std::max(work.left,work.right-196));
        int y=std::clamp(b.top+12,work.top,std::max(work.top,work.bottom-32));
        constexpr double degrees=180/std::numbers::pi;
        wchar_t text[80]{};
        if (gesture==Gesture::Roll) swprintf_s(text,L"Roll  %.0f°",p.roll*degrees);
        else swprintf_s(text,L"Yaw  %.0f°     Pitch  %.0f°",p.yaw*degrees,p.pitch*degrees);
        show({x,y,x+196,y+32},text);
    }
    void hide() {
        if (start) ShowWindow(hwnd,SW_HIDE);
        start=released=0;
    }
    void release() {
        if (label.empty()) hide();
        else if (start && !released) {
            // A short drag can end before the fade-in reaches full opacity.
            releaseOpacity=opacity;
            released=GetTickCount64();
        }
    }
    bool fading() const { return start && (released || GetTickCount64()-start<100); }
    void fade() {
        if (!start) return;
        auto now=GetTickCount64();
        if (released && now-released>=120) { hide(); return; }
        auto t=released?1.-(now-released)/120.:std::min(1.,(now-start+12)/90.);
        const BYTE next=BYTE((released?releaseOpacity:label.empty()?80:212)*t);
        if (next!=opacity && SetLayeredWindowAttributes(hwnd,0,next,LWA_ALPHA)) opacity=next;
    }
    void close() { if (hwnd) DestroyWindow(hwnd); }
};
}
