#pragma once
#include "plane.h"
#include "cloth.h"
#include <cstdint>
#include <memory>
#include <optional>

namespace spin {

enum class Gesture { None, Roll, Tilt, Move };
enum class Effect { None, Shutter, Cloth, Pin, Fold, Gravity, Sun, Shy, Orbit };

enum class Dock { Returning, Docked, Peeking, Expanding, Expanded };
struct Placement {
    Point center{};
    Pose pose{};
};

// One small state per view. Only the cloth experiment allocates a simulation.
class Motion {
    Placement start_{}, rest_{};
    Point origin_{}, speed_{}, anchor_{}, springCenter_{};
    Pose rate_{}, springPose_{};
    Gesture gesture_{};
    Effect effect_{};
    double radius_{}, fold_{};
    double orbitAngle_{}, orbitScale_{}, orbitVelocity_{};
    uint32_t last_{};
    int edge_{},pressure_{};
    bool turned_{}, awake_{}, rotating_{}, blocked_{}, hasNative_{}, orbitReady_{};
    Dock dock_=Dock::Returning;
    Placement from_{},native_{};
    Bounds monitor_{};
    double progress_{},flipFrom_{},foldFrom_{},flipTime_=1,foldTime_=1;
    void shutter(double dt,Bounds work,bool over,bool inhibit,bool wasAwake);
    std::unique_ptr<Cloth> cloth_;

    Plane flat() const;
    void setEdge(Bounds work);
    void holdPin();
    void walls(Bounds work, double dt);
public:
    Placement place{};
    Point size{1,1};
    Point pin{.5,.07};
    bool inertia{};

    Gesture gesture() const { return gesture_; }
    Effect effect() const { return effect_; }
    bool turned() const { return turned_; }
    bool back() const { return std::cos(place.pose.yaw + place.pose.flip) < 0; }
    bool awake() const { return awake_; }
    bool watchesMouse() const { return effect_==Effect::Sun || effect_==Effect::Shy || effect_==Effect::Shutter; }
    bool continuous() const { return watchesMouse() || effect_==Effect::Orbit; }
    double depth() const { return effect_==Effect::Shutter && dock_!=Dock::Expanded ? .35 : 0; }
    int edge() const { return edge_; }
    Dock dock() const { return dock_; }
    Point dockMonitorPoint() const { return {(monitor_.left+double(monitor_.right))*.5,
                                             (monitor_.top+double(monitor_.bottom))*.5}; }
    void returnCard(bool block=true);
    void dockAt(Bounds work,int edge);
    void nativeTarget(Point center,bool enabled=true) { native_={center,{}}; hasNative_=enabled; }
    Plane plane() const;
    void translate(Point delta);
    void resize(Point extent);
    void begin(Gesture mode, Point cursor, uint32_t now);
    bool drag(Point cursor, Bounds desktop, uint32_t now);
    void end(Bounds work, uint32_t now);
    void interrupt(Bounds work, uint32_t now);
    bool zoom(int delta,std::optional<Point> focus={});
    void flip();
    void toggleInertia();
    void select(Effect which, Bounds work, Point uv={.5,.07});
    void wake() { awake_=true; pressure_=0; }
    // dt is seconds. Returns true if the projection has changed.
    bool tick(double dt, Bounds work, Point cursor, bool over, bool chord);
    bool collide(Motion& other, Bounds work);
};
} // namespace spin
