#include "input/safety_keys.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
    spin::DedicatedModifiers dedicated;
    for (unsigned bit : {16u,32u,64u}) {
        // A native down during pause must still reach the app on release.
        assert(!dedicated.handle(bit,true,true,true));
        assert(!dedicated.handle(bit,true,true,false,true));
        assert(!dedicated.handle(bit,false,true,false));
        assert(dedicated.held()==0);
        // Conversely, a swallowed down owns its release during pause or
        // after reassignment. The next press uses the new binding.
        assert(dedicated.handle(bit,true,true,false));
        assert(dedicated.handle(bit,true,false,true,true));
        assert(dedicated.held()==bit);
        assert(dedicated.handle(bit,false,false,true));
        assert(!dedicated.handle(bit,true,false,false));
        assert(!dedicated.handle(bit,false,true,false));
        assert(dedicated.held()==0);
    }
    assert(dedicated.handle(32,true,true,false) && dedicated.handle(64,true,true,false));
    assert(dedicated.handle(32,false,true,true) && dedicated.held()==64);
    assert(dedicated.handle(64,false,true,false) && dedicated.held()==0);

    spin::SafetyKeys keys;
    UINT command{};
    unsigned count{};
    bool queue=true;
    const auto event=[&](UINT key,bool down,bool paused,bool chord,bool repeat=false,bool hosted=true) {
        return keys.handle(key,down,paused,chord,repeat,hosted,[&](UINT posted) {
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

    assert(!event(VK_BACK,true,false,true,false,false)); // Nothing to restore.
    assert(!event(VK_BACK,false,false,true,false,false));
    assert(count==0);

    assert(event(VK_END,true,true,true,false,false));
    assert(event(VK_END,true,true,true,true,false));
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
    assert(event(VK_BACK,false,true,false,false,false)); // Restore can remove the last view mid-press.
    assert(count==2);
    assert(event(VK_END,false,true,false));
    assert(count==3 && command==VK_END);
    std::puts("Safety keys, Caps Lock and side buttons passed for pause, repeats and balanced releases.");
}
