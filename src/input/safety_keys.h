#pragma once
#include <windows.h>
#include <atomic>

namespace spin {
// Only the hook thread changes ownership. The UI also reads held keys when
// deciding whether a click-through tile should accept input.
class DedicatedModifiers {
    std::atomic_uint held_{};
public:
    unsigned held() const { return held_.load(); }

    bool handle(unsigned bit,bool down,bool enabled,bool paused,bool wasDown=false) {
        if (held()&bit) {
            if (!down) held_&=~bit;
            return true;
        }
        // A native press must keep its repeats and release, even if gestures
        // resume or this key becomes a modifier partway through the press.
        if (!down || !enabled || paused || wasDown) return false;
        held_|=bit;
        return true;
    }
};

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
