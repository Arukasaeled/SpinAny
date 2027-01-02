#include "scene/arc_rail.h"
#include <cmath>
#include <cstdio>

using namespace spin;
namespace {
int failures{};
#define CHECK(expr) do { if (!(expr)) { ++failures; \
    std::fprintf(stderr,"Arc rail test failed at line %d: %s\n",__LINE__,#expr); } } while (false)

void hoverAndGeometry() {
    ArcRail rail;
    constexpr Bounds monitor{-1600,40,0,840};
    rail.enable(7,3);
    auto peek=rail.pose(3,monitor);
    auto hidden=rail.pose(2,monitor);
    CHECK(rail.enabled() && !rail.expanded() && peek.visible && !hidden.visible);
    CHECK(std::abs((monitor.right-(peek.center.x-peek.width*.5))-peek.width/3.)<1e-6);

    rail.pointer(true,false,.10);
    rail.tick(.05);
    CHECK(!rail.expanded());
    rail.pointer(true,false,.10);
    for (int i=0;i<40;++i) rail.tick(1./60);
    CHECK(rail.expanded() && rail.pose(2,monitor).visible);
    auto above=rail.pose(2,monitor),below=rail.pose(4,monitor);
    CHECK(std::abs(above.roll)<.1 && std::abs(below.roll)<.1);
    CHECK(above.center.y<peek.center.y && below.center.y>peek.center.y);
    CHECK(above.width<peek.width && above.center.x<peek.center.x);
    const Point between{monitor.right-80,peek.center.y+76};
    CHECK(rail.hit(between,monitor));

    rail.pointer(false,false,.2);
    rail.tick(.05);
    CHECK(rail.expanded());
    rail.pointer(false,true,.5);
    for (int i=0;i<30;++i) rail.tick(1./60);
    CHECK(rail.expanded());
    for (int i=0;i<24;++i) {
        rail.pointer(false,false,.02);
        rail.tick(1./60);
    }
    for (int i=0;i<35;++i) rail.tick(1./60);
    CHECK(!rail.expanded());
}

void inertialSnap() {
    ArcRail rail;
    constexpr Bounds monitor{0,0,1920,1080};
    rail.enable(6,2);
    rail.pointer(true,false,.2);
    for (int i=0;i<30;++i) rail.tick(1./60);
    rail.wheel(-120);
    bool settled=false;
    std::size_t final=2;
    for (int i=0;i<180;++i) {
        auto update=rail.tick(1./60);
        if (update.settledFocus) { final=*update.settledFocus; settled=true; }
    }
    CHECK(settled && final>2 && final<=4 && rail.focus()==final);
    CHECK(std::abs(rail.position()-std::round(rail.position()))<1e-9);

    rail.wheel(240);
    for (int i=0;i<180;++i) rail.tick(1./60);
    CHECK(rail.focus()<final);
    rail.focus(99);
    CHECK(rail.focus()==5 && rail.pose(99,monitor).visible==false);
    rail.count(2);
    CHECK(rail.focus()==1);
    rail.disable();
    CHECK(!rail.enabled() && !rail.pose(0,monitor).visible);
}
}

int main() {
    hoverAndGeometry();
    inertialSnap();
    if (failures) return 1;
    std::puts("Arc task rail hover hysteresis, curved cards, inertia and magnetic focus passed.");
    return 0;
}
