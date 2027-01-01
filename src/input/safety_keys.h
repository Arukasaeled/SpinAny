#pragma once
#include <windows.h>

namespace spin {
class SafetyKeys {
    bool restoreHeld_{}, exitHeld_{};
public:
    template<class Post>
    bool handle(UINT key,bool down,bool paused,bool chord,bool wasDown,bool hosted,Post post) {
        if (key!=VK_BACK && key!=VK_END) return false;
        bool& held=key==VK_END?exitHeld_:restoreHeld_;
        if (held) {
            if (!down) {
                held=false;
                // Swallow End-up before the controller can shut down the hook.
                if (key==VK_END) post(key);
            }
            return true;
        }
        if (!down || !chord || wasDown) return false;
        if (key==VK_BACK && (paused || !hosted || !post(key))) return false;
        held=true;
        return true;
    }
};
}
