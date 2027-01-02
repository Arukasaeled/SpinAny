#pragma once

#include "plane.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace spin {

struct ArcCardPose {
    Point center{};
    double width{}, height{}, roll{}, scale{};
    float depth{};
    bool visible{};
};

struct ArcRailUpdate {
    bool changed{};
    std::optional<std::size_t> settledFocus;
};

// Geometry and timing for the right-edge task rail. Window ownership and
// rendering remain in Surface, so this model can be exercised without a GPU.
class ArcRail {
    std::size_t count_{}, settled_{};
    double position_{}, velocity_{};
    double reveal_{}, hoverTime_{}, leaveTime_{}, settleTime_{};
    bool enabled_{}, wantsExpanded_{};

    std::size_t clampIndex(std::size_t index) const {
        return count_ ? std::min(index,count_-1) : 0;
    }
    void clampPosition() {
        if (!count_) { position_=velocity_=0; return; }
        const double last=double(count_-1);
        if (position_<0) { position_=0; velocity_=std::max(0.,velocity_); }
        if (position_>last) { position_=last; velocity_=std::min(0.,velocity_); }
    }

public:
    bool enabled() const { return enabled_; }
    bool expanded() const { return reveal_>.98; }
    double reveal() const { return reveal_; }
    double position() const { return position_; }
    bool animating() const {
        return std::abs(velocity_)>.06 || std::abs((wantsExpanded_?1.:0.)-reveal_)>.006 ||
               (count_>1 && std::abs(position_-std::round(position_))>.006);
    }
    std::size_t focus() const {
        return count_ ? clampIndex(std::size_t(std::max(0.,std::round(position_)))) : 0;
    }
    bool hit(Point point,Bounds work) const {
        if (!enabled_ || !count_ || point.x<work.left || point.x>=work.right ||
            point.y<work.top || point.y>=work.bottom) return false;
        if (reveal_<.05) {
            const double middle=(work.top+double(work.bottom))*.5;
            return point.x>=work.right-92 && std::abs(point.y-middle)<=86;
        }
        double top=double(work.bottom),bottom=double(work.top),left=double(work.right),right=double(work.left);
        for (std::size_t i=0;i<count_;++i) {
            const auto card=pose(i,work);
            if (!card.visible) continue;
            top=std::min(top,card.center.y-card.height*.5);
            bottom=std::max(bottom,card.center.y+card.height*.5);
            left=std::min(left,card.center.x-card.width*.5);
            right=std::max(right,card.center.x+card.width*.5);
        }
        return point.x>=std::max(double(work.left),left-18) &&
            point.x<=std::min(double(work.right),right+18) &&
            point.y>=std::max(double(work.top),top-12) &&
            point.y<=std::min(double(work.bottom),bottom+12);
    }

    void enable(std::size_t count,std::size_t focus=0) {
        enabled_=true;
        count_=count;
        position_=double(clampIndex(focus));
        settled_=clampIndex(focus);
        velocity_=reveal_=hoverTime_=leaveTime_=settleTime_=0;
        wantsExpanded_=false;
    }
    void disable() {
        enabled_=false;
        count_=0;
        position_=velocity_=reveal_=hoverTime_=leaveTime_=settleTime_=0;
        settled_=0;
        wantsExpanded_=false;
    }
    void count(std::size_t count) {
        count_=count;
        clampPosition();
        settled_=clampIndex(settled_);
        settleTime_=0;
    }
    void focus(std::size_t index) {
        position_=double(clampIndex(index));
        settled_=clampIndex(index);
        velocity_=settleTime_=0;
        clampPosition();
    }

    // `nearPeek` is the exposed tab hit area. `engaged` covers the expanded
    // rail and supplies the delayed-collapse hysteresis.
    void pointer(bool nearPeek,bool engaged,double seconds) {
        if (!enabled_) return;
        const double dt=std::clamp(seconds,0.,.1);
        if (nearPeek) {
            hoverTime_+=dt;
            leaveTime_=0;
            if (hoverTime_>=.12) wantsExpanded_=true;
        } else {
            hoverTime_=0;
            if (engaged) leaveTime_=0;
            else if (wantsExpanded_) {
                leaveTime_+=dt;
                if (leaveTime_>=.36) wantsExpanded_=false;
            }
        }
    }

    void wheel(int delta) {
        if (!enabled_ || count_<2 || !delta) return;
        velocity_=std::clamp(velocity_-double(delta)/120.*4.8,-15.,15.);
        settleTime_=0;
    }

    ArcRailUpdate tick(double seconds) {
        ArcRailUpdate result;
        if (!enabled_) return result;
        const double dt=std::clamp(seconds,.001,.05);
        const double oldReveal=reveal_,oldPosition=position_;
        const double goal=wantsExpanded_?1.:0.;
        reveal_+=(goal-reveal_)*std::min(1.,dt*12.);
        if (std::abs(goal-reveal_)<.002) reveal_=goal;

        if (count_>1) {
            const double nearest=std::round(position_);
            if (std::abs(velocity_)>.05) {
                position_+=velocity_*dt;
                velocity_*=std::exp(-4.6*dt);
            } else {
                const double acceleration=(nearest-position_)*78.-velocity_*17.;
                velocity_+=acceleration*dt;
                position_+=velocity_*dt;
                if (std::abs(nearest-position_)<.008 && std::abs(velocity_)<.04) {
                    position_=nearest;
                    velocity_=0;
                }
            }
            clampPosition();
            if (std::abs(velocity_)<.06 && std::abs(position_-std::round(position_))<.012) {
                settleTime_+=dt;
                if (settleTime_>=.12 && focus()!=settled_) {
                    settled_=focus();
                    result.settledFocus=settled_;
                }
            } else settleTime_=0;
        }
        result.changed=std::abs(oldReveal-reveal_)>.0001 || std::abs(oldPosition-position_)>.0001;
        return result;
    }

    ArcCardPose pose(std::size_t index,Bounds work) const {
        ArcCardPose card;
        if (!enabled_ || index>=count_ || work.right<=work.left || work.bottom<=work.top) return card;
        const double relative=double(index)-position_;
        const double distance=std::abs(relative);
        card.visible=(distance<.51) || (reveal_>.045 && distance<4.55);
        card.scale=std::max(.66,1.-.075*distance);
        card.width=248.*card.scale;
        card.height=card.width/1.72;
        const double middle=(work.top+double(work.bottom))*.5;
        const double peekX=work.right+card.width/6.;
        const double curve=std::min(distance,4.)*std::min(distance,4.)*9.5;
        const double openX=work.right-18.-card.width*.5+curve;
        card.center={std::lerp(peekX,openX,reveal_),middle+relative*151.};
        card.roll=std::clamp(relative*.026,-.16,.16);
        card.depth=float(std::max(.36,1.-.14*distance));
        return card;
    }
};

} // namespace spin
