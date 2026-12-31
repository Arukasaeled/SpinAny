#include "safety_keys.h"
#include <cassert>
#include <cstdio>

int main() {
    spin::SafetyKeys keys;
    UINT command{};
    unsigned count{};
    bool queue=true;
    const auto event=[&](UINT key,bool down,bool paused,bool chord,bool repeat=false) {
        return keys.handle(key,down,paused,chord,repeat,[&](UINT posted) {
            if (!queue) return false;
            command=posted;
            ++count;
            return true;
        });
    };
    assert(!event(VK_END,true,true,false));
    assert(!event(VK_END,true,true,true,true)); // Chord pressed after a native End-down.
    assert(!event(VK_END,false,true,true));
    assert(!event(VK_BACK,true,true,true));
    assert(!event(VK_BACK,false,true,true));
    assert(count==0);

    assert(event(VK_END,true,true,true));
    assert(event(VK_END,true,true,true,true));
    assert(count==0);
    assert(event(VK_END,false,true,false)); // Modifiers can come up first.
    assert(count==1 && command==VK_END);

    queue=false;
    assert(!event(VK_BACK,true,false,true));
    assert(!event(VK_BACK,false,false,true));
    queue=true;
    assert(event(VK_BACK,true,false,true));
    assert(count==2 && command==VK_BACK);
    assert(event(VK_END,true,false,true));
    assert(event(VK_BACK,true,true,false));
    assert(event(VK_BACK,false,true,false)); // Pause can start mid-press.
    assert(count==2);
    assert(event(VK_END,false,true,false));
    assert(count==3 && command==VK_END);
    std::puts("Safety keys passed for pause, repeats, overlapping presses and balanced releases.");
}
