#pragma once

#include <windows.h>
#include <cstdlib>
#include <cwchar>

namespace spin {

// The projection supplies physical desktop coordinates on the *source* window.
// Keep the real foreground/focus chain intact so IME and keyboard input stay native.
class Input {
    bool activate_;
    HWND root_ = nullptr, hover_ = nullptr, drag_ = nullptr, previousCapture_ = nullptr;
    DWORD process_ = 0;
    UINT buttons_ = 0;
    struct Click {
        HWND target;
        POINT point;
        DWORD time;
        UINT button;
    } last_{};

    bool belongs(HWND target) const {
        // WebView2 hosts its renderer under the original HWND in another process.
        DWORD pid = 0;
        return target && root_ && GetWindowThreadProcessId(root_, &pid) && pid == process_ &&
               GetAncestor(target, GA_ROOT) == root_;
    }

    static HWND hit(HWND root, POINT screen) {
        // WindowFromPoint would find the overlay. Descend from the source instead.
        HWND current = root;
        for (;;) {
            POINT local = screen;
            MapWindowPoints(nullptr, current, &local, 1);
            RECT client{};
            if (!GetClientRect(current, &client) || !PtInRect(&client, local))
                return nullptr; // Don't start a native move/size loop at a virtual position.
            HWND child = ChildWindowFromPointEx(current, local,
                CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
            // At zero constant alpha even points inside the parent's client
            // rectangle can return NULL. Walk its own children in Z order.
            if (!child) {
                for (HWND w=GetTopWindow(current); w; w=GetWindow(w,GW_HWNDNEXT)) {
                    RECT box{};
                    if (IsWindowVisible(w) && IsWindowEnabled(w) &&
                        !(GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_TRANSPARENT) &&
                        GetWindowRect(w,&box) && PtInRect(&box,screen)) {
                        child=w;
                        break;
                    }
                }
            }
            if (!child || child == current || GetAncestor(child, GA_ROOT) != root)
                return current;
            current = child;
        }
    }

    HWND nativeCapture(HWND target) const {
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        DWORD thread = GetWindowThreadProcessId(target, nullptr);
        if (thread && GetGUIThreadInfo(thread, &info) && belongs(info.hwndCapture))
            return info.hwndCapture;
        return nullptr;
    }
    HWND captured() const {
        if (!belongs(drag_)) return nullptr;
        // A previously posted button-up may still be queued on another UI
        // thread. Do not hand a new drag to that control's stale capture.
        HWND current=nativeCapture(drag_);
        return current && current!=previousCapture_ ? current : drag_;
    }

    void hover(HWND next) {
        if (next != hover_ && belongs(hover_))
            PostMessageW(hover_, WM_MOUSELEAVE, 0, 0);
        hover_ = next;
    }

    static LPARAM coordinates(HWND target, POINT p, bool screenCoords) {
        // Packed mouse coordinates must match the receiving app's DPI context.
        DPI_AWARENESS_CONTEXT previous = nullptr;
        const auto context = GetWindowDpiAwarenessContext(target);
        if (context && !AreDpiAwarenessContextsEqual(context, GetThreadDpiAwarenessContext())) {
            PhysicalToLogicalPointForPerMonitorDPI(target, &p);
            previous = SetThreadDpiAwarenessContext(context);
        }
        if (!screenCoords) MapWindowPoints(nullptr, target, &p, 1);
        if (previous) SetThreadDpiAwarenessContext(previous);
        return MAKELPARAM(p.x, p.y);
    }

    static UINT buttonFor(UINT msg, WPARAM keys) {
        switch (msg) {
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: return MK_LBUTTON;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK: return MK_RBUTTON;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK: return MK_MBUTTON;
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
            return HIWORD(keys) == XBUTTON1 ? MK_XBUTTON1 : MK_XBUTTON2;
        default: return 0;
        }
    }

    bool chromiumWheel(HWND target, POINT screen, UINT msg, WPARAM keys) const {
        COLORREF key{};
        BYTE alpha{};
        DWORD flags{};
        DWORD_PTR result{};
        if (!GetLayeredWindowAttributes(root_, &key, &alpha, &flags) || alpha ||
            !(flags & LWA_ALPHA) ||
            !SendMessageTimeoutW(root_, WM_NULL, 0, 0, SMTO_ABORTIFHUNG|SMTO_BLOCK, 40, &result))
            return false;

        const LONG style=GetWindowLongW(root_, GWL_EXSTYLE);
        const bool through=(style & WS_EX_TRANSPARENT)!=0;
        if (through && !SetWindowLongW(root_, GWL_EXSTYLE, style & ~WS_EX_TRANSPARENT))
            return false;
        // DirectComposition hosts can hit at zero alpha. Other Chromium hosts
        // need a minimally visible surface just for the synchronous dispatch.
        const bool expose=!(style & WS_EX_NOREDIRECTIONBITMAP);
        bool ready=!expose || SetLayeredWindowAttributes(root_, key, 1, flags);
        auto hitTarget=[target](HWND hit) { return hit==target || (hit && IsChild(target, hit)); };
        HWND under=ready ? WindowFromPoint(screen) : nullptr;
        HWND previous=nullptr;
        constexpr UINT zFlags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_NOSENDCHANGING;
        if (ready && under && !hitTarget(under) && !belongs(under)) {
            // Chromium repeats the desktop hit test when receiving the wheel.
            // Lift only within the existing Z-order band. Keep topmost covers
            // and owned popups out of this path.
            const HWND cover=GetAncestor(under, GA_ROOT);
            const HWND before=GetWindow(root_, GW_HWNDPREV);
            const HWND popup=GetWindow(root_, GW_ENABLEDPOPUP);
            const auto sameBand=[style](HWND w) {
                return w && ((GetWindowLongW(w, GWL_EXSTYLE)^style) & WS_EX_TOPMOST)==0;
            };
            if (sameBand(cover) && sameBand(before) && !GetWindow(root_, GW_OWNER) &&
                (!popup || popup==root_)) {
                HWND above=before;
                while (above && above!=cover && sameBand(above)) above=GetWindow(above, GW_HWNDPREV);
                if (above==cover) {
                    // An explicit neighbor avoids the foreground restrictions
                    // that can make a cross-thread HWND_TOP call a no-op.
                    const HWND anchor=GetWindow(cover, GW_HWNDPREV);
                    if (SetWindowPos(root_, sameBand(anchor) ? anchor : HWND_TOP, 0, 0, 0, 0, zFlags)) {
                        previous=before;
                        under=WindowFromPoint(screen);
                    }
                }
            }
        }
        const bool sent=hitTarget(under) && belongs(target) &&
            SendMessageTimeoutW(target, msg, keys, coordinates(target, screen, true),
                                SMTO_ABORTIFHUNG|SMTO_BLOCK, 80, &result);
        if (belongs(root_)) {
            if (expose) SetLayeredWindowAttributes(root_, key, 0, flags);
            if (through) SetWindowLongW(root_, GWL_EXSTYLE, GetWindowLongW(root_, GWL_EXSTYLE)|WS_EX_TRANSPARENT);
            if (previous && IsWindow(previous) &&
                ((GetWindowLongW(previous,GWL_EXSTYLE)^style) & WS_EX_TOPMOST)==0)
                SetWindowPos(root_, previous, 0, 0, 0, 0, zFlags);
        }
        return sent;
    }

public:
    explicit Input(bool activate=true) : activate_(activate) {}
    bool dragging() const { return buttons_ != 0; }

    static int captionHit(HWND root, POINT screen) {
        auto query = [screen](HWND window) {
            DWORD_PTR result{};
            if (!SendMessageTimeoutW(window, WM_NCHITTEST, 0, coordinates(window, screen, true),
                                     SMTO_ABORTIFHUNG | SMTO_BLOCK, 35, &result)) return HTNOWHERE;
            return static_cast<int>(result);
        };
        int part = query(root);
        // Explorer's caption is a child inside the top-level client area.
        // Ask only the child under the mapped point, leaving tabs and files alone.
        if (part == HTCLIENT) {
            HWND child = hit(root, screen);
            if (child && child != root) part = query(child);
        }
        switch (part) {
        case HTCAPTION: case HTMINBUTTON: case HTMAXBUTTON: case HTCLOSE: return part;
        default: return HTNOWHERE;
        }
    }

    void reset() {
        if (HWND target = captured())
            PostMessageW(target, WM_CANCELMODE, 0, 0);
        hover(nullptr);
        *this = Input{activate_};
    }

    bool forward(HWND root, POINT screen, UINT msg, WPARAM keys, DWORD time) {
        if (root != root_) {
            reset();
            root_ = root;
            if (root) GetWindowThreadProcessId(root, &process_);
        }
        if (!belongs(root) || !IsWindowEnabled(root)) {
            reset();
            return false;
        }
        if (msg == WM_MOUSELEAVE) {
            if (!dragging()) hover(nullptr);
            return true;
        }
        const bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
        const UINT button = buttonFor(msg, keys);
        if (!button && !wheel && msg != WM_MOUSEMOVE) return false;
        const bool up = msg == WM_LBUTTONUP || msg == WM_MBUTTONUP ||
                        msg == WM_RBUTTONUP || msg == WM_XBUTTONUP;
        if (up && !(buttons_ & button)) return false;
        // The hook can coalesce intermediate moves. Check release as well,
        // and remember a drag even when it ends back at the press point.
        if ((buttons_ & last_.button) && (msg == WM_MOUSEMOVE || up) &&
            (std::labs(screen.x - last_.point.x) >= GetSystemMetrics(SM_CXDRAG) ||
             std::labs(screen.y - last_.point.y) >= GetSystemMetrics(SM_CYDRAG)))
            last_ = {};

        HWND target = dragging() ? captured() : hit(root, screen);
        if (!belongs(target)) {
            reset();
            return false;
        }
        hover(target);
        if (button && !up) {
            if (!dragging()) previousCapture_=nativeCapture(target);
            if (activate_ && GetForegroundWindow() != root) SetForegroundWindow(root);
            // A low-level mouse hook sees two DOWN messages, never DBLCLK.
            const bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
                              msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN;
            if (down && last_.target == target && last_.button == button &&
                time - last_.time <= GetDoubleClickTime() &&
                std::labs(screen.x - last_.point.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
                std::labs(screen.y - last_.point.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2 &&
                (GetClassLongPtrW(target, GCL_STYLE) & CS_DBLCLKS)) {
                msg += 2; // WM_*BUTTONDBLCLK follows WM_*BUTTONDOWN and WM_*BUTTONUP.
                last_ = {};
            } else {
                last_ = {target, screen, time, button};
            }
        }

        const UINT next = up ? (buttons_ & ~button) : (buttons_ | button);
        keys = (keys & (0xffff0000u | MK_SHIFT | MK_CONTROL)) | next;
        if (wheel) {
            wchar_t cls[64]{};
            GetClassNameW(target,cls,64);
            if (wcsncmp(cls,L"Chrome_WidgetWin_",17)==0)
                return chromiumWheel(target,screen,msg,keys);
        }
        if (!PostMessageW(target, msg, keys, coordinates(target, screen, wheel))) {
            reset();
            return false;
        }
        buttons_ = next;
        drag_ = next ? target : nullptr;
        // Capture can outlive the overlay's WM_MOUSELEAVE. Let the control
        // receive the final up before clearing hover at the release point.
        if (up && !next && hit(root, screen) != target) hover(nullptr);
        return true;
    }
};

} // namespace spin
