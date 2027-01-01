#include "ui/tray.h"
#include <cassert>
#include <cstdio>

using namespace spin;

int main() {
    constexpr UINT icon=1;
    const WPARAM point=MAKEWPARAM(420,-1080);
    if (trayAction(true,icon,point,MAKELPARAM(NIN_KEYSELECT,icon))!=TrayAction::Guide ||
        trayAction(true,icon,point,MAKELPARAM(NIN_SELECT,icon))!=TrayAction::Guide ||
        trayAction(true,icon,point,MAKELPARAM(WM_LBUTTONUP,icon))!=TrayAction::None ||
        trayAction(true,icon,0,MAKELPARAM(WM_CONTEXTMENU,icon))!=TrayAction::Menu ||
        trayAction(true,icon,point,MAKELPARAM(WM_RBUTTONUP,icon))!=TrayAction::None ||
        trayAction(true,icon,point,MAKELPARAM(WM_CONTEXTMENU,2))!=TrayAction::None ||
        trayAction(false,icon,icon,WM_LBUTTONUP)!=TrayAction::Guide ||
        trayAction(false,icon,icon,WM_RBUTTONUP)!=TrayAction::Menu ||
        trayAction(false,icon,2,WM_RBUTTONUP)!=TrayAction::None) {
        std::puts("Tray notification decoding failed.");
        return 1;
    }
    TrayRetry retry;
    assert(!retry.pending() && !retry.registered());
    retry.restart(true);
    assert(!retry.pending() && retry.registered());
    retry.restart(false);
    assert(retry.pending() && !retry.registered());
    retry.completeAttempt(false);
    assert(retry.pending());
    retry.completeAttempt(true);
    assert(!retry.pending() && retry.registered());
    retry.restart(false);
    for (unsigned i=0;i<10;++i) {
        assert(retry.pending());
        retry.completeAttempt(false);
    }
    assert(!retry.pending() && !retry.registered());
    retry.restart(false);
    assert(retry.pending());
    std::puts("Tray notification decoding and registration retry passed.");
}
