#pragma once
#include <windows.h>
#include <shellapi.h>

namespace spin {
enum class TrayAction { None, Guide, Menu };

class TrayRetry {
    static constexpr unsigned attempts=10;
    unsigned left_{};
    bool registered_{};
public:
    static constexpr UINT interval=1000;
    void restart(bool added) { registered_=added; left_=added?0:attempts; }
    bool registered() const { return registered_; }
    bool pending() const { return left_!=0; }
    void completeAttempt(bool added) {
        registered_=added;
        if (added) left_=0;
        else if (left_) --left_;
    }
};

inline TrayAction trayAction(bool version4, UINT iconId, WPARAM wp, LPARAM lp) {
    if (version4) {
        if (HIWORD(lp)!=iconId) return TrayAction::None;
        switch (LOWORD(lp)) {
        case NIN_SELECT: case NIN_KEYSELECT: return TrayAction::Guide;
        case WM_CONTEXTMENU: return TrayAction::Menu;
        }
    } else if (wp==iconId) {
        if (lp==WM_LBUTTONUP) return TrayAction::Guide;
        if (lp==WM_RBUTTONUP) return TrayAction::Menu;
    }
    return TrayAction::None;
}
}
