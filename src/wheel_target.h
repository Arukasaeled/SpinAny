#pragma once
#include <windows.h>

namespace spin {

// Keep the target while it shrinks or is redrawn during a wheel burst.
// Measure movement from the start of that burst, including between ticks.
class WheelTarget {
    HWND window_{};
    POINT origin_{};
    DWORD last_{};

public:
    void clear() { window_=nullptr; }

    void move(POINT p) {
        if (!window_) return;
        const auto dx=LONGLONG(p.x)-origin_.x,dy=LONGLONG(p.y)-origin_.y;
        if (dx<=-16 || dx>=16 || dy<=-16 || dy>=16) clear();
    }

    HWND current(POINT p,DWORD time) {
        move(p);
        if (time-last_>=420) clear();
        return window_;
    }

    void remember(HWND window,POINT p,DWORD time) {
        if (window!=window_) origin_=p;
        window_=window;
        last_=time;
    }
};

} // namespace spin
