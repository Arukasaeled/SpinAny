#include "input/wheel_target.h"
#include "input/mouse.h"
#include <cstdio>

using spin::WheelTarget;

int main() {
    const POINT point{-137,921};
    const LPARAM packed=spin::wheelZoomParams(point,-120);
    if (short(LOWORD(packed))!=point.x || short(HIWORD(packed))!=point.y ||
        spin::wheelZoomDelta(packed)!=-120) {
        std::puts("Wheel event position and delta packing failed.");
        return 1;
    }
    WheelTarget target;
    const auto first=reinterpret_cast<HWND>(1);
    const auto second=reinterpret_cast<HWND>(2);
    const auto check=[](bool passed,const char* scenario) {
        if (!passed) std::printf("Wheel target failed: %s\n",scenario);
        return passed;
    };
    target.remember(first,{-100,100},100);
    if (!check(target.current({-90,100},500)==first,"small move stays in the burst")) return 1;
    target.remember(first,{-90,100},500);
    if (!check(target.current({-85,100},850)==first,"each tick refreshes the timeout")) return 1;
    if (!check(!target.current({-84,100},851),"movement is measured from the first tick")) return 1;

    target.remember(second,{-84,100},851);
    if (!check(target.current({-84,85},852)==second,"new target sets a new anchor")) return 1;
    target.move({-84,84});
    if (!check(!target.current({-84,100},853),"returning to the anchor does not resume the burst")) return 1;

    target.remember(first,{0,0},0xfffffff0);
    if (!check(target.current({0,0},403)==first,"timeout handles timestamp wraparound")) return 1;
    if (!check(!target.current({0,0},404),"burst expires at 420 milliseconds")) return 1;
    target.remember(first,{0,0},0);
    if (!check(target.current({0,0},1)==first,"zero is a valid timestamp")) return 1;
    target.clear();
    if (!check(!target.current({0,0},2),"explicit cancellation drops the target")) return 1;
    std::puts("Wheel target and message position/delta tests passed.");
}
