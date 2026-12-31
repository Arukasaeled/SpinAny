#pragma once
#include <windows.h>
#include <shellapi.h>

namespace spin {
enum class TrayAction { None, Guide, Menu };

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
