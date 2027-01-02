#pragma once
#include "window/surface.h"

namespace spin {
enum class Arrangement { Free, Cube, Fan };

inline bool layoutReady(const Surface& view) { return view.ready() && !view.peeking(); }

// A structure only overrides the displayed geometry. Removing it leaves the
// independent poses, crops, toggles and source capture sessions untouched.
class Layout {
    Arrangement kind_{};
    std::vector<Surface*> cards_;
    std::vector<Surface*> frontToBack_;
    Point center_{}, origin_{}, startCenter_{};
    Pose pose_{}, startPose_{};
    double side_{}, spread_{}, startSpread_{};
    size_t front_{};
    Gesture gesture_{};
    void cube(Point translation);
    void fan(Point translation);

public:
    Arrangement kind() const { return kind_; }
    const std::vector<Surface*>& cards() const { return cards_; }
    void start(Arrangement kind,std::vector<Surface*> cards);
    void clear();
    void order() const;
    void lift(Surface* card);
    void begin(Gesture gesture,POINT p);
    void drag(POINT p);
    void end() { gesture_=Gesture::None; }
    bool zoom(int delta) { return zoom(delta,center_); }
    bool zoom(int delta,Point focus);
    void project(Point translation={});
};
} // namespace spin
