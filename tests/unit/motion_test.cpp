#include "scene/motion.h"
#include "app/config.h"
#include "input/dock_hover.h"
#include <cstdio>

using namespace spin;

namespace {
constexpr Bounds work{-1200,40,0,840}; // Secondary monitor, taskbar at the top.
constexpr Point middle{-600,440};
constexpr double dt=1./60;
int failures{};
#define CHECK(expr) do { if (!(expr)) { ++failures; \
    std::fprintf(stderr,"Motion test failed at line %d: %s\n",__LINE__,#expr); } } while (false)

Motion panel(Point center=middle,Point size={360,240}) {
    Motion m;
    m.place.center=center;
    m.resize(size);
    return m;
}

bool near(Point a,Point b,double eps=.01) {
    return std::hypot(a.x-b.x,a.y-b.y)<eps;
}

void drag(Motion& m,Gesture mode,double dx,double dy,unsigned ms=48,unsigned pause=0) {
    const Point p=m.place.center;
    m.begin(mode,p,100);
    m.drag({p.x+dx,p.y+dy},work,100+ms);
    m.end(work,100+ms+pause);
}

bool settle(Motion& m,Point cursor={},bool over=false) {
    for (int i=0; i<600; ++i) {
        const bool changed=m.tick(dt,work,cursor,over,false);
        if (!m.awake() && !changed) return true;
    }
    return false;
}

void rotation() {
    auto m=panel();
    m.begin(Gesture::Tilt,middle,10);
    CHECK(m.drag({middle.x+12,middle.y},work,20));
    CHECK(!m.drag({middle.x+12,middle.y},work,30)); // Identical release point.
    CHECK(m.drag(middle,work,40));
    m.end(work,50);
    drag(m,Gesture::Roll,30,0);
    const auto held=m.place.pose.roll;
    CHECK(settle(m) && m.place.pose.roll==held); // Opt-in only.
    m.toggleInertia();
    drag(m,Gesture::Roll,18,0);
    const auto released=m.place.pose.roll;
    CHECK(m.tick(dt,work,{},false,false) && m.place.pose.roll>released);
    CHECK(settle(m));
    drag(m,Gesture::Roll,18,0,50,110);
    const auto delayed=m.place.pose.roll;
    CHECK(settle(m) && m.place.pose.roll>delayed+.3);
    drag(m,Gesture::Roll,18,0,30,250);
    const auto paused=m.place.pose.roll;
    CHECK(settle(m) && m.place.pose.roll==paused);
    drag(m,Gesture::Tilt,205,195);
    CHECK(settle(m) && std::abs(m.place.pose.yaw)<=Plane::maxTilt &&
          std::abs(m.place.pose.pitch)<=Plane::maxTilt);
    m.flip();
    CHECK(m.tick(dt,work,{},false,false) && m.place.pose.flip>0 && !m.back());
    CHECK(settle(m) && m.back());
    Point hit{};
    CHECK(m.plane().pick(m.plane().project({.2,.7}),hit) && near(hit,{.2,.7}));
    m.flip();
    CHECK(settle(m) && !m.back() && m.place.pose.flip==0);
}

void zoomLimits() {
    for (int direction : {-1,1}) {
        auto m=panel();
        m.zoom(direction*4800);
        const auto limit=direction<0?Plane::minScale:Plane::maxScale;
        CHECK(m.place.pose.scale==limit && settle(m));
        m.zoom(direction*120);
        CHECK(!m.awake() && m.place.pose.scale==limit);
        m.zoom(-direction*30);
        CHECK(m.awake() && m.place.pose.scale!=limit);
    }
    // At minimum card width the stored expanded scale can still change.
    auto card=panel(middle,{1600,900});
    card.select(Effect::Shutter,work);
    card.dockAt(work,0);
    CHECK(settle(card) && card.place.pose.scale==Plane::minScale);
    card.zoom(-120);
    CHECK(settle(card));
    card.select(Effect::None,work);
    CHECK(std::abs(card.place.pose.scale-1./1.12)<1e-8);
}

void zoomSensitivity() {
    const int previous=settings.zoomPercent;
    settings.zoomPercent=20;
    CHECK(std::abs(settings.zoomMultiplier(120)-1.2)<1e-12);
    CHECK(std::abs(settings.zoomMultiplier(-120)-1./1.2)<1e-12);
    CHECK(std::abs(std::pow(settings.zoomMultiplier(60),2)-settings.zoomMultiplier(120))<1e-12);
    auto larger=panel();
    CHECK(larger.zoom(120) && std::abs(larger.place.pose.scale-1.2)<1e-10);
    auto smaller=panel();
    CHECK(smaller.zoom(-120) && std::abs(smaller.place.pose.scale-1./1.2)<1e-10);
    settings.zoomPercent=previous;
}

void zoomAroundFocus() {
    auto m=panel();
    m.place.pose={.43,.37,-.51,1,0};
    const Point uv{.31,.68};
    const auto focus=m.plane().project(uv);
    const auto center=m.place.center;
    CHECK(m.zoom(120,focus));
    CHECK(near(m.plane().project(uv),focus,1e-8));
    CHECK(!near(m.place.center,center,1));
    CHECK(m.zoom(-120,focus));
    CHECK(near(m.plane().project(uv),focus,1e-8) && near(m.place.center,center,1e-8));

    auto pinned=panel();
    pinned.select(Effect::Pin,work,{.29,.22});
    const auto pin=pinned.plane().project(pinned.pin);
    CHECK(pinned.zoom(120,Point{middle.x+80,middle.y-40}));
    CHECK(near(pinned.plane().project(pinned.pin),pin,1e-8));

    const bool cursorZoom=settings.zoomAtCursor;
    settings.zoomAtCursor=false;
    auto centered=panel();
    centered.place.pose={.43,.37,-.51,1,0};
    const auto centeredFocus=centered.plane().project(uv);
    const auto centeredOrigin=centered.place.center;
    CHECK(centered.zoom(120,centeredFocus));
    CHECK(near(centered.place.center,centeredOrigin,1e-8));
    CHECK(!near(centered.plane().project(uv),centeredFocus,1e-4));
    settings.zoomAtCursor=cursorZoom;
}

void zoomAnchorAtLimits() {
    const bool cursorZoom=settings.zoomAtCursor;
    settings.zoomAtCursor=true;
    for (double scale : {.26,2.95}) {
        auto m=panel();
        m.place.pose={.43,.37,-.51,scale,0};
        const Point uv{.31,.68};
        const Point focus=m.plane().project(uv);
        const int delta=scale<1?-120:120;
        CHECK(m.zoom(delta,focus));
        CHECK(near(m.plane().project(uv),focus,1e-8));
        CHECK(m.zoom(-delta,focus));
        CHECK(near(m.plane().project(uv),focus,1e-8));
    }
    settings.zoomAtCursor=cursorZoom;
}

void interruptedDrag() {
    auto m=panel();
    m.toggleInertia();
    m.begin(Gesture::Roll,middle,10);
    CHECK(m.drag({middle.x+40,middle.y},work,50));
    const auto roll=m.place.pose.roll;
    m.interrupt(work,50);
    CHECK(m.gesture()==Gesture::None && settle(m) && m.place.pose.roll==roll);

    m.select(Effect::Gravity,work);
    m.begin(Gesture::Move,middle,60);
    CHECK(m.drag({middle.x+40,middle.y-20},work,100));
    const auto center=m.place.center;
    m.interrupt(work,100);
    CHECK(m.gesture()==Gesture::None && near(m.place.center,center));
    CHECK(settle(m) && m.place.center.x==center.x && m.plane().bounds().bottom==work.bottom);
}

void softSurfaces() {
    auto m=panel();
    m.select(Effect::Fold,work);
    CHECK(settle(m));
    auto b=m.plane().bounds();
    CHECK(b.right-b.left < .8*m.size.x);
    m.select(Effect::Cloth,work);
    CHECK(settle(m));
    const auto bottom=m.plane().project({.5,1});
    drag(m,Gesture::Move,80,0);
    CHECK(m.tick(dt,work,{},false,false));
    CHECK(m.plane().project({.5,1}).x-bottom.x<75); // The cloth trails its anchor.
    CHECK(settle(m) && near(m.plane().project({.5,1}),{bottom.x+80,bottom.y}));

    m.select(Effect::Pin,work,{.23,.08});
    const auto anchor=m.plane().project(m.pin);
    drag(m,Gesture::Roll,60,0);
    m.zoom(120);
    CHECK(near(anchor,m.plane().project(m.pin)));
    CHECK(settle(m) && near(anchor,m.plane().project(m.pin)));
    CHECK(m.place.center.y>anchor.y && std::abs(m.place.center.x-anchor.x)<2);
}

void watchers() {
    auto dock=panel();
    dock.select(Effect::Shutter,work);
    dock.dockAt(work,1);
    dock.nativeTarget(middle);
    CHECK(settle(dock) && dock.dock()==Dock::Docked);
    for (int i=0;i<7;++i) dock.tick(dt,work,{},true,false);
    CHECK(dock.dock()==Dock::Peeking);
    CHECK(settle(dock) && dock.dock()==Dock::Docked);
    for (int i=0;i<10;++i) dock.tick(dt,work,{},true,false);
    CHECK(dock.dock()==Dock::Expanding);
    for (int i=0;i<12;++i) dock.tick(dt,work,{},true,false);
    CHECK(dock.dock()==Dock::Expanded && near(dock.place.center,middle));
    dock.returnCard();
    CHECK(settle(dock,{},true) && dock.dock()==Dock::Docked);
    auto snap=panel();
    drag(snap,Gesture::Tilt,130,-130);
    CHECK(std::abs(snap.place.pose.yaw-std::acos(-1.)/4)<.0001);
    drag(snap,Gesture::Roll,174,0);
    CHECK(std::abs(snap.place.pose.roll-std::acos(-1.)/2)<.0001);
    for (Point c : {Point{-1080,440},Point{-120,440},Point{-600,120},Point{-600,780}}) {
        auto m=panel(c,{700,460});
        auto atEdge=[&]() {
            auto b=m.plane().bounds();
            if (c.x<middle.x) return b.left==work.left;
            if (c.x>middle.x) return b.right==work.right;
            return c.y<middle.y ? b.top==work.top : b.bottom==work.bottom;
        };
        m.select(Effect::Shutter,work);
        CHECK(settle(m) && atEdge() && m.depth()>0);
        CHECK(std::abs(m.place.pose.yaw)+std::abs(m.place.pose.pitch)>1);
        CHECK(settle(m,c,true) && atEdge() && m.depth()==0);
        CHECK(m.place.pose.yaw==0 && m.place.pose.pitch==0 && m.place.pose.roll==0);
        drag(m,Gesture::Move,0,0); // A caption click must not re-dock the panel.
        CHECK(m.depth()==0);
        m.returnCard(); // The controller requests the return once the pointer leaves.
        CHECK(settle(m) && atEdge() && m.depth()>0);
        m.select(Effect::None,work);
        CHECK(settle(m) && near(m.place.center,c));
    }
    // Opening under a stationary pointer near the wide edge must settle.
    auto small=panel({-1120,440});
    small.select(Effect::Shutter,work);
    CHECK(settle(small));
    Point hit{};
    const auto cursor=small.plane().project({.04,.05});
    bool quiet=true;
    for (int i=0; i<240; ++i) {
        const bool over=small.plane().pick(cursor,hit);
        if (small.tick(dt,work,cursor,over,false) && i>180) quiet=false;
    }
    CHECK(quiet && !small.awake());
    auto m=panel();
    m.select(Effect::Sun,work);
    CHECK(settle(m,{-200,640}) && m.place.pose.yaw<-.1 && m.place.pose.pitch>.1);
    CHECK(!m.tick(dt,work,{-1000,150},false,true)); // Ctrl+Alt freezes tracking.
    CHECK(settle(m,{-1000,150}) && m.place.pose.yaw>.1 && m.place.pose.pitch<-.1);
    drag(m,Gesture::Tilt,0,0); // A menu tap must not commit the tracking pose.
    m.select(Effect::Shy,work);
    CHECK(m.place.pose.yaw==0 && m.place.pose.pitch==0);
    CHECK(settle(m,{-620,440}) && m.place.center.x>middle.x+30);
    drag(m,Gesture::Move,0,0);
    drag(m,Gesture::Tilt,0,0);
    drag(m,Gesture::Roll,15,0);
    CHECK(settle(m,{-1160,90}) && near(m.place.center,middle));
    drag(m,Gesture::Move,50,20);
    m.select(Effect::None,work);
    CHECK(near(m.place.center,{middle.x+50,middle.y+20}) && m.place.pose.roll>.1);

    // A one-axis adjustment must not copy the other axis's tracking angle.
    for (bool horizontal : {true,false}) {
        auto sun=panel();
        drag(sun,Gesture::Tilt,20,40);
        const auto base=sun.place.pose;
        sun.select(Effect::Sun,work);
        CHECK(settle(sun,{-200,640}));
        drag(sun,Gesture::Tilt,horizontal?30:0,horizontal?0:30);
        const auto adjusted=sun.place.pose;
        sun.select(Effect::None,work);
        CHECK(sun.place.pose.yaw==(horizontal?adjusted.yaw:base.yaw));
        CHECK(sun.place.pose.pitch==(horizontal?base.pitch:adjusted.pitch));
    }
}

void orbit() {
    auto m=panel({-400,440});
    m.select(Effect::Orbit,work);
    const auto start=m.place.center;
    bool moved=false,contained=true;
    double left=start.x,right=start.x,top=start.y,bottom=start.y;
    for (int i=0;i<120;++i) {
        moved|=m.tick(dt,work,{},false,false);
        const auto bounds=m.plane().bounds();
        contained &= bounds.left>=work.left && bounds.right<=work.right &&
                     bounds.top>=work.top && bounds.bottom<=work.bottom;
        left=std::min(left,m.place.center.x);
        right=std::max(right,m.place.center.x);
        top=std::min(top,m.place.center.y);
        bottom=std::max(bottom,m.place.center.y);
    }
    CHECK(moved && contained && m.continuous());
    CHECK(right-left>80 && bottom-top>40 && !near(m.place.center,start,1));

    const auto paused=m.place.center;
    for (int i=0;i<12;++i) CHECK(!m.tick(dt,work,{},false,true));
    CHECK(near(m.place.center,paused,1e-10));
    m.begin(Gesture::Move,paused,100);
    CHECK(m.drag({paused.x+30,paused.y-20},work,120));
    m.end(work,130);
    const auto repositioned=m.place.center;
    CHECK(m.tick(dt,work,{},false,true)==false && near(m.place.center,repositioned,1e-10));
    CHECK(m.tick(dt,work,{},false,false) && !near(m.place.center,repositioned,1e-5));

    m.select(Effect::None,work);
    const auto stopped=m.place.center;
    CHECK(settle(m) && near(m.place.center,stopped,1e-10) && !m.continuous());
}

void dockHover() {
    DockHover hover;
    auto a=panel(), b=panel();
    a.select(Effect::Shutter,work);
    b.select(Effect::Shutter,work);
    CHECK(settle(a) && settle(b));
    constexpr int x=-1190,y=440;
    const auto tick=[&](Motion& card,bool hit,bool held=false) {
        card.tick(dt,work,{},hit,!hover.mayPreview(held));
    };

    for (int i=0;i<40;++i) tick(a,true,true);
    CHECK(a.dock()==Dock::Docked); // A drag can rest over the card without opening it.
    tick(a,true);
    CHECK(a.dock()==Dock::Peeking);
    tick(a,true,true);
    CHECK(a.dock()==Dock::Returning);
    CHECK(settle(a));

    for (int i=0;i<20 && a.dock()!=Dock::Expanding;++i) tick(a,true);
    CHECK(a.dock()==Dock::Expanding);
    hover.revealFrom(x,y);
    hover.sample(x+3,y-3);
    CHECK(hover.onTrigger() && hover.mayRevealNative(false,false) && !hover.mayRevealNative(true,true));
    CHECK(!hover.shouldCollapse(5000,300,false));
    CHECK(settle(a,{},false) && a.dock()==Dock::Expanded);
    for (int i=0;i<30;++i) tick(b,true);
    CHECK(b.dock()==Dock::Docked); // The opening card exposes a second card underneath.

    hover.sample(x+4,y); // The pointer leaves during the opening animation.
    CHECK(!hover.onTrigger() && !hover.mayRevealNative(false,false));
    CHECK(hover.mayRevealNative(true,false)); // Moving onto the opening view is allowed.
    hover.sample(x,y);
    CHECK(!hover.onTrigger()); // Returning to the point cannot rearm the original trigger.
    const auto sampleExpanded=[&](std::uint64_t now,bool engaged,bool chord=false) {
        if (hover.shouldCollapse(now,300,engaged)) a.returnCard();
        // Let the first observation follow a long frame. Animation time and
        // modifiers must not affect the elapsed time spent outside the view.
        a.tick(2,work,{},engaged,chord);
    };
    sampleExpanded(9000,false);
    sampleExpanded(9299,false);
    CHECK(a.dock()==Dock::Expanded);
    sampleExpanded(9300,true,true); // Holding a button or re-entering cancels the timer.
    sampleExpanded(9900,true,true);
    sampleExpanded(10000,false);
    sampleExpanded(10299,false);
    CHECK(a.dock()==Dock::Expanded);
    sampleExpanded(10300,false);
    CHECK(a.dock()==Dock::Returning);

    CHECK(settle(a,{},true));
    hover.revealFrom(x,y);
    tick(a,true);
    hover.sample(x+4,y);
    tick(a,true);
    CHECK(a.dock()==Dock::Docked); // Suppression cannot rearm a card still under the pointer.
    tick(a,false);
    tick(a,true);
    CHECK(a.dock()==Dock::Peeking);
}

void dockWorkArea() {
    for (int edge=0;edge<4;++edge) {
        auto card=panel();
        card.select(Effect::Shutter,work);
        card.dockAt(work,edge);
        CHECK(settle(card) && card.dock()==Dock::Docked);

        // Idle hover polls must not prevent a stationary card from reacting
        // to new source dimensions or wheel input.
        for (int i=0;i<5;++i) CHECK(!card.tick(dt,work,{},false,false));
        const auto original=card.place.pose.scale;
        card.zoom(-240); // Two notches clear the width cap on every edge.
        CHECK(card.tick(dt,work,{},false,false));
        CHECK(card.place.pose.scale<original && !card.awake());
        const auto zoomed=card.place.pose.scale;
        card.resize({1100,750});
        CHECK(card.tick(dt,work,{},false,false));
        CHECK(card.place.pose.scale<zoomed && !card.awake());

        // Move the taskbar to the edge where the card is already docked.
        auto changed=work;
        if (edge==0) changed.left+=80;
        if (edge==1) changed.right-=80;
        if (edge==2) changed.top+=80;
        if (edge==3) changed.bottom-=80;
        const auto atNewEdge=[&] {
            const auto b=card.plane().bounds();
            return (edge==0 && b.left==changed.left) || (edge==1 && b.right==changed.right) ||
                   (edge==2 && b.top==changed.top) || (edge==3 && b.bottom==changed.bottom);
        };
        card.tick(dt,changed,{},true,false); // The hit still describes the old rectangle.
        CHECK(card.dock()==Dock::Docked && atNewEdge());
        for (int i=0;i<35;++i) card.tick(dt,changed,{},true,false);
        CHECK(card.dock()==Dock::Expanded && atNewEdge());

        // Preserve the open window; use the updated edge on its next return.
        const auto open=card.place.center;
        card.tick(dt,work,{},true,false);
        CHECK(card.dock()==Dock::Expanded && near(open,card.place.center));
        card.returnCard();
        CHECK(settle(card) && card.dock()==Dock::Docked && !atNewEdge());
    }
}

bool settleStack(std::initializer_list<Motion*> stack) {
    for (int i=0; i<600; ++i) {
        for (auto* m : stack) m->tick(dt,work,{},false,false);
        for (auto a=stack.begin(); a!=stack.end(); ++a)
            for (auto b=a+1; b!=stack.end(); ++b)
                (*a)->collide(**b,work);
        if (std::none_of(stack.begin(),stack.end(),[](Motion* m){return m->awake();})) return true;
    }
    return false;
}

void gravity() {
    auto m=panel({-920,260});
    m.select(Effect::Gravity,work);
    drag(m,Gesture::Move,-90,-20);
    bool contained=true,bounced=false;
    for (int i=0; i<600 && m.awake(); ++i) {
        const auto before=m.place.center;
        m.tick(dt,work,{},false,false);
        const auto b=m.plane().bounds();
        contained &= b.left>=work.left && b.right<=work.right && b.top>=work.top && b.bottom<=work.bottom;
        bounced |= m.place.center.x>before.x;
    }
    CHECK(contained && bounced && !m.awake() && m.plane().bounds().bottom==work.bottom);
    // A taskbar resize can raise the floor or leave a sleeping window
    // suspended above it. Both changes must settle again without a drag.
    for (int bottom : {work.bottom-80,work.bottom}) {
        auto area=work;
        area.bottom=bottom;
        m.wake();
        for (int i=0;i<300 && m.awake();++i) m.tick(dt,area,{},false,false);
        CHECK(!m.awake() && m.plane().bounds().bottom==bottom);
    }
    auto ceiling=panel({-600,166});
    ceiling.select(Effect::Gravity,work);
    drag(ceiling,Gesture::Move,0,-6,100);
    CHECK(settle(ceiling) && ceiling.plane().bounds().bottom==work.bottom);

    auto a=panel({-800,360}), b=panel({-400,360});
    a.select(Effect::Gravity,work);
    b.select(Effect::Gravity,work);
    drag(a,Gesture::Move,38,0);
    CHECK(settleStack({&a,&b}) && b.place.center.x>-395);
    CHECK(a.plane().bounds().right<=b.plane().bounds().left);
    auto upper=panel({-600,260}), lower=panel({-600,720});
    upper.select(Effect::Gravity,work);
    lower.select(Effect::Gravity,work);
    CHECK(settleStack({&upper,&lower}));
    CHECK(std::abs(upper.plane().bounds().bottom-lower.plane().bounds().top)<=1);
    upper.flip();
    CHECK(settleStack({&upper,&lower}) && upper.back());

    auto wide1=panel({-850,715},{700,250}),wide2=panel({-350,715},{700,250});
    wide1.select(Effect::Gravity,work);
    wide2.select(Effect::Gravity,work);
    CHECK(settleStack({&wide1,&wide2}));
    CHECK(wide1.plane().bounds().left>=work.left && wide2.plane().bounds().right<=work.right);

    auto top=panel({-600,165}),mid=panel({-600,415}),base=panel({-600,665});
    for (Motion* v : {&top,&mid,&base}) v->select(Effect::Gravity,work);
    CHECK(settleStack({&top,&mid,&base}));
    CHECK(std::abs(top.plane().bounds().bottom-mid.plane().bounds().top)<=1);
    CHECK(std::abs(mid.plane().bounds().bottom-base.plane().bounds().top)<=1);
    drag(base,Gesture::Move,415,0,50,300);
    top.wake(); mid.wake(); // The controller wakes peers when their support moves.
    CHECK(settleStack({&top,&mid,&base}) && mid.plane().bounds().bottom==work.bottom);

    // Even when three windows cannot fit on one axis, stop animating.
    auto left=panel({-975,720},{450,240}),center=panel({-600,720},{450,240}),right=panel({-225,720},{450,240});
    for (Motion* v : {&left,&center,&right}) v->select(Effect::Gravity,work);
    CHECK(settleStack({&left,&center,&right}));
    auto big1=panel({-600,200},{650,285}),big2=panel(middle,{650,285}),big3=panel({-600,690},{650,285});
    for (Motion* v : {&big1,&big2,&big3}) v->select(Effect::Gravity,work);
    CHECK(settleStack({&big1,&big2,&big3}));
}
} // namespace

int main() {
    rotation();
    zoomLimits();
    zoomSensitivity();
    zoomAroundFocus();
    zoomAnchorAtLimits();
    interruptedDrag();
    softSurfaces();
    watchers();
    orbit();
    dockHover();
    dockWorkArea();
    gravity();
    if (!failures) std::puts("Motion, edge hover, gravity, collision and sleep tests passed.");
    return failures ? 1 : 0;
}
