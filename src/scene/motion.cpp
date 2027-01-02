#include "motion.h"
#include "app/config.h"
#include <numbers>

namespace spin {
namespace {
constexpr double pi=std::numbers::pi;
double snap(double angle) {
    const double target=std::round(angle/(pi/4))*(pi/4);
    return std::abs(target)<=pi/2 && std::abs(angle-target)<=pi/60 ? target : angle;
}
double ease(double t) { return 1-std::pow(1-std::clamp(t,0.,1.),3); }
double wrap(double angle) { return std::remainder(angle,2*pi); }
double length(Point p) { return std::hypot(p.x,p.y); }
double clampAxis(double x, double a, double b) {
    return a<=b ? std::clamp(x,a,b) : (a+b)*.5;
}
double estimate(double old, double delta, double dt, double limit) {
    const double sample=std::clamp(delta/dt,-limit,limit);
    return old+(sample-old)*(1-std::exp(-dt*48));
}
// Analytic underdamped spring. Settles at the exact target and stops the timer.
bool spring(double& x,double& v,double target,double dt,double epsilon,double speed=21) {
    const double d=x-target, a=.88*speed, b=.475*speed, e=std::exp(-a*dt);
    const double c=e*std::cos(b*dt), s=e*std::sin(b*dt)/b;
    x=target+c*d+s*(v+a*d);
    v=c*v-s*(a*v+(a*a+b*b)*d);
    if (std::abs(x-target)>epsilon || std::abs(v)>speed*epsilon) return true;
    x=target;
    v=0;
    return false;
}
bool spinAxis(double& x,double& v,double dt, bool tilt) {
    if (!v) return false;
    const double damping=tilt ? 3.0 : 2.35;
    const double decay=std::exp(-damping*dt);
    x+=(1-decay)*v/damping;
    v*=decay;
    if (tilt && std::abs(x)>Plane::maxTilt) {
        x=std::copysign(Plane::maxTilt,x);
        v*=-.28;
    } else if (!tilt) x=wrap(x);
    if (std::abs(v)<.008) v=0;
    return v!=0;
}
} // namespace

Plane Motion::flat() const { return Plane(size.x,size.y,place.center,place.pose); }

Plane Motion::plane() const {
    auto base=flat();
    if (cloth_) return cloth_->deform(base);
    if (fold_>.0001) return base.accordion(std::min(fold_,1.));
    return base;
}

void Motion::translate(Point d) {
    for (Point* p:{&place.center,&rest_.center,&start_.center,&anchor_}) {
        p->x+=d.x;
        p->y+=d.y;
    }
    wake();
}

void Motion::resize(Point extent) {
    size=extent;
    if (effect_==Effect::Pin) anchor_=flat().project(pin);
    wake();
}

void Motion::begin(Gesture mode,Point cursor,uint32_t now) {
    gesture_=mode;
    start_=place;
    origin_=cursor;
    last_=now;
    radius_=std::hypot(cursor.x-place.center.x,cursor.y-place.center.y);
    rate_={};
    speed_={};
}

void Motion::holdPin() {
    const auto at=flat().project(pin);
    place.center.x+=anchor_.x-at.x;
    place.center.y+=anchor_.y-at.y;
}

bool Motion::drag(Point cursor,Bounds desktop,uint32_t now) {
    if (gesture_==Gesture::None) return false;
    const double dx=cursor.x-origin_.x,dy=cursor.y-origin_.y;
    const auto before=place;
    auto& p=place.pose;
    auto& center=place.center;
    if (gesture_==Gesture::Roll) {
        double angle=dx*.009;
        if (radius_>=45) {
            const Point pivot=start_.center;
            if (std::hypot(cursor.x-pivot.x,cursor.y-pivot.y)<6) return false;
            angle=std::atan2(cursor.y-pivot.y,cursor.x-pivot.x)-
                  std::atan2(origin_.y-pivot.y,origin_.x-pivot.x);
        }
        p.roll=snap(wrap(start_.pose.roll+angle));
    } else if (gesture_==Gesture::Tilt) {
        p.yaw=std::clamp(snap(start_.pose.yaw+dx*.006),-Plane::maxTilt,Plane::maxTilt);
        p.pitch=std::clamp(snap(start_.pose.pitch-dy*.006),-Plane::maxTilt,Plane::maxTilt);
    } else {
        center={std::clamp(start_.center.x+dx,desktop.left+1.,desktop.right-1.),
                std::clamp(start_.center.y+dy,desktop.top+1.,desktop.bottom-1.)};
    }
    if (effect_==Effect::Pin) {
        if (gesture_==Gesture::Move) anchor_=flat().project(pin);
        else holdPin();
    }
    if (center.x==before.center.x && center.y==before.center.y &&
        before.pose.roll==p.roll && before.pose.pitch==p.pitch && before.pose.yaw==p.yaw) return false;
    const double dt=std::clamp((now-last_)*.001,.004,.12);
    last_=now;
    rate_.roll=estimate(rate_.roll,wrap(p.roll-before.pose.roll),dt,14);
    rate_.yaw=estimate(rate_.yaw,p.yaw-before.pose.yaw,dt,7);
    rate_.pitch=estimate(rate_.pitch,p.pitch-before.pose.pitch,dt,7);
    speed_.x=estimate(speed_.x,center.x-before.center.x,dt,2600);
    speed_.y=estimate(speed_.y,center.y-before.center.y,dt,2600);
    wake();
    return true;
}

void Motion::end(Bounds work,uint32_t now) {
    if (gesture_==Gesture::None) return;
    const auto idle=now-last_;
    if (idle>95) speed_={};
    if (idle>180 || (!inertia && idle>95)) rate_={};
    else if (idle>70) {
        const double fraction=(180-idle)/110.;
        rate_.roll*=fraction;
        rate_.pitch*=fraction;
        rate_.yaw*=fraction;
    }
    if (effect_==Effect::Pin && gesture_==Gesture::Move)
        rate_.roll=std::clamp(speed_.x/std::max(60.,size.y*place.pose.scale*.52),-5.,5.);
    const bool moved=gesture_==Gesture::Move &&
        (place.center.x!=start_.center.x || place.center.y!=start_.center.y);
    if (effect_==Effect::Shutter && moved) {
        rest_.center=place.center;
        setEdge(work);
    }
    // Tracking is temporary. A caption click or a menu tap must not replace
    // the return position, and a tilt may have changed only one axis.
    if (effect_==Effect::Shy || effect_==Effect::Sun || effect_==Effect::Orbit) {
        if (moved) rest_.center=place.center;
        if (gesture_==Gesture::Roll) rest_.pose.roll=place.pose.roll;
        if (gesture_==Gesture::Tilt) {
            if (place.pose.yaw!=start_.pose.yaw) rest_.pose.yaw=place.pose.yaw;
            if (place.pose.pitch!=start_.pose.pitch) rest_.pose.pitch=place.pose.pitch;
        }
    }
    if (!inertia && effect_!=Effect::Pin) rate_={};
    if (effect_!=Effect::Gravity) speed_={};
    if (effect_==Effect::Orbit) orbitReady_=false;
    gesture_=Gesture::None;
    wake();
}

void Motion::interrupt(Bounds work,uint32_t now) {
    if (gesture_==Gesture::None) return;
    end(work,now);
    // Keep the current placement, without throwing or spinning the view.
    speed_={};
    rate_={};
}

bool Motion::zoom(int delta,std::optional<Point> focus) {
    const double factor=settings.zoomMultiplier(delta);
    auto scale=[&](double s){return std::clamp(s*factor,Plane::minScale,Plane::maxScale);};
    const double previous=place.pose.scale;
    const double next=scale(place.pose.scale),rest=scale(rest_.pose.scale);
    // A narrow shutter can be at minimum scale while its expanded view
    // still has room to shrink. Keep the two limits independent.
    const bool track=this->continuous();
    if (next==place.pose.scale && (!track || rest==rest_.pose.scale)) return false;
    place.pose.scale=next;
    if (track) rest_.pose.scale=rest;
    if (effect_==Effect::Pin) holdPin();
    else if (focus && settings.zoomAtCursor && !watchesMouse() && effect_!=Effect::Orbit) {
        // Focal length changes with scale, so projected distances from the
        // center grow by the same ratio even for a tilted or folded view.
        const double ratio=next/previous;
        translate({(1-ratio)*(focus->x-place.center.x),
                   (1-ratio)*(focus->y-place.center.y)});
        return true;
    }
    wake();
    return true;
}

void Motion::flip() {
    flipFrom_=place.pose.flip;
    flipTime_=0;
    turned_=!turned_;
    wake();
}
void Motion::toggleInertia() {
    inertia=!inertia;
    if (!inertia && effect_!=Effect::Pin) rate_={};
}

void Motion::setEdge(Bounds work) {
    const auto c=place.center;
    const double distance[]{std::abs(c.x-work.left),std::abs(work.right-c.x),
                            std::abs(c.y-work.top),std::abs(work.bottom-c.y)};
    edge_=int(std::min_element(distance,distance+4)-distance);
    dockAt(work,edge_);
}

void Motion::returnCard(bool block) {
    dock_=Dock::Returning;
    from_=place;
    progress_=0;
    blocked_=block;
    wake();
}

void Motion::dockAt(Bounds work,int edge) {
    monitor_=work;
    edge_=edge;
    turned_=false;
    flipTime_=1;
    returnCard(false);
}

void Motion::shutter(double dt,Bounds work,bool over,bool inhibit,bool wasAwake) {
    // The current hit can still refer to the card's old position.
    const bool relocated=work.left!=monitor_.left || work.top!=monitor_.top ||
                         work.right!=monitor_.right || work.bottom!=monitor_.bottom;
    monitor_=work;
    // The controller tracks the pointer across both native and projected views.
    if (dock_==Dock::Expanded) return;
    if (!over && dock_==Dock::Docked) blocked_=false;
    over=over && !inhibit && !relocated;
    const double hover=settings.hoverMs*.001;
    if (dock_==Dock::Docked && over && !blocked_) {
        // The prior polling interval was spent outside or partly outside.
        // Start counting on the first positive hit, not the previous tick.
        dt=0;
        from_=place;
        dock_=Dock::Peeking;
        progress_=0;
    }
    if (dock_==Dock::Peeking && !over) returnCard(false);
    // Still poll for hover, but reuse the settled placement until a resize,
    // zoom, work-area change or new animation invalidates it.
    if (dock_==Dock::Docked && !wasAwake && !relocated) return;
    const bool vertical=edge_<2,first=edge_%2==0;
    const double w=work.right-work.left,h=work.bottom-work.top;
    const bool expanding=dock_==Dock::Expanding,peek=dock_==Dock::Peeking;
    Placement to{};
    if (expanding && hasNative_) to=native_;
    else {
        const double full=std::min({rest_.pose.scale,(w-12)/size.x,(h-12)/size.y});
        const double scale=std::min({full*.64,.47*(vertical?h:w)/(vertical?size.y:size.x),
                                     1.8*settings.edgeWidth/(vertical?size.x:size.y)});
        to.pose.scale=expanding?full:std::max(Plane::minScale,scale*(peek?1.15:1.));
        const double tilt=expanding?0:(first?-1.:1.)*(peek?55.:60.)*pi/180;
        if (vertical) to.pose.yaw=tilt;
        else to.pose.pitch=-tilt;
        const auto b=Plane(size.x,size.y,{},to.pose).bounds();
        to.center.x=vertical ? (first?work.left-b.left:work.right-b.right)
                    : clampAxis(rest_.center.x,work.left-b.left,work.right-b.right);
        to.center.y=!vertical ? (first?work.top-b.top:work.bottom-b.bottom)
                    : clampAxis(rest_.center.y,work.top-b.top,work.bottom-b.bottom);
    }
    if (dock_==Dock::Docked) { place=to; return; }
    progress_+=dt;
    const double duration=peek?hover:.18;
    const double f=ease(progress_/duration);
    auto mix=[&](double a,double b){return std::lerp(a,b,f);};
    place={{mix(from_.center.x,to.center.x),mix(from_.center.y,to.center.y)},
        {mix(from_.pose.roll,to.pose.roll),mix(from_.pose.yaw,to.pose.yaw),
         mix(from_.pose.pitch,to.pose.pitch),mix(from_.pose.scale,to.pose.scale),mix(from_.pose.flip,0)}};
    if (progress_>=duration) {
        place=to;
        dock_=peek?Dock::Expanding:expanding?Dock::Expanded:Dock::Docked;
        from_=place;
        progress_=0;
    }
    awake_|=dock_!=Dock::Docked;
}

void Motion::select(Effect which,Bounds work,Point uv) {
    const double flip=place.pose.flip;
    if (continuous()) place=rest_;
    place.pose.flip=effect_==Effect::Shutter?0:flip;
    rest_=place;
    if ((effect_==Effect::Fold)!=(which==Effect::Fold)) { foldFrom_=fold_; foldTime_=0; }
    effect_=which;
    inertia=false;
    hasNative_=false;
    speed_=springCenter_={};
    rate_=springPose_={};
    springPose_.scale=0;
    orbitReady_=false;
    orbitVelocity_=0;
    cloth_.reset();
    if (which==Effect::Shutter) setEdge(work);
    if (which==Effect::Pin) {
        pin={std::clamp(uv.x,.08,.92),std::clamp(uv.y,.045,.36)};
        anchor_=flat().project(pin);
        rate_.roll=.92;
    }
    if (which==Effect::Cloth) {
        cloth_=std::make_unique<Cloth>();
        cloth_->step(0,flat());
    }
    wake();
}

void Motion::walls(Bounds work,double dt) {
    speed_.y+=1900*dt;
    auto& c=place.center;
    c.x+=speed_.x*dt;
    c.y+=speed_.y*dt;
    auto b=flat().bounds();
    auto axis=[](double& pos,double& v,int a,int z,int lo,int hi) {
        if (z-a>=hi-lo) { pos+=(lo+double(hi)-a-z)*.5; v=0; return true; }
        bool hit=(a<=lo && v<0) || (z>=hi && v>0);
        if (a<lo) pos+=lo-a;
        if (z>hi) pos-=z-hi;
        if (hit) v=std::abs(v)<75 ? 0 : -v*.54;
        return hit;
    };
    axis(c.x,speed_.x,b.left,b.right,work.left,work.right);
    bool bottom=axis(c.y,speed_.y,b.top,b.bottom,work.top,work.bottom) &&
                (b.bottom>=work.bottom || b.bottom-b.top>=work.bottom-work.top);
    speed_.x*=std::exp(-(bottom ? 6.5 : .28)*dt);
    if (std::abs(speed_.x)<3) speed_.x=0;
    awake_|=speed_.x || speed_.y || !bottom;
}

bool Motion::tick(double seconds,Bounds work,Point cursor,bool over,bool chord) {
    if (!awake_ && !continuous()) return false;
    if (gesture_!=Gesture::None && !cloth_) return false;
    const double dt=std::clamp(seconds,.001,.05);
    auto& p=place.pose;
    auto& c=place.center;
    const auto old=place;
    const double oldFold=fold_;
    const auto oldDock=dock_;
    const bool wasAwake=std::exchange(awake_,false);
    if (gesture_==Gesture::None) {
        auto tween=[&](double& x,double from,double goal,double& time) {
            if (time>=1) return;
            time=std::min(1.,time+std::min(dt,.032)/.2);
            x=std::lerp(from,goal,time*time*(3-2*time));
            awake_|=time<1;
        };
        tween(p.flip,flipFrom_,turned_?pi:0.,flipTime_);
        tween(fold_,foldFrom_,effect_==Effect::Fold?1.:0.,foldTime_);
        if (inertia && !continuous()) {
            if (effect_!=Effect::Pin) awake_|=spinAxis(p.roll,rate_.roll,dt,false);
            awake_|=spinAxis(p.yaw,rate_.yaw,dt,true);
            awake_|=spinAxis(p.pitch,rate_.pitch,dt,true);
        }
    }
    if (effect_==Effect::Gravity) {
        rotating_=awake_;
        walls(work,dt);
    }
    if (effect_==Effect::Pin) {
        const Point arm{c.x-anchor_.x,c.y-anchor_.y};
        const double torque=2600*arm.x/std::max(1800.,arm.x*arm.x+arm.y*arm.y);
        rate_.roll=(rate_.roll+torque*dt)*std::exp(-2.4*dt);
        if (std::abs(rate_.roll)>.004 || std::abs(torque)>.02) {
            p.roll=wrap(p.roll+rate_.roll*dt);
            awake_=true;
        } else rate_.roll=0;
        holdPin();
    }
    if (effect_==Effect::Shutter) {
        shutter(dt,work,over,chord,wasAwake);
    } else if (effect_==Effect::Sun && !chord) {
        const double dx=(cursor.x-c.x)/std::max(320.,size.x*place.pose.scale);
        const double dy=(cursor.y-c.y)/std::max(240.,size.y*place.pose.scale);
        awake_|=spring(p.yaw,springPose_.yaw,-.83*std::tanh(dx),dt,.0007,13);
        awake_|=spring(p.pitch,springPose_.pitch,.72*std::tanh(dy),dt,.0007,13);
    } else if (effect_==Effect::Shy && !chord) {
        auto goal=rest_.center;
        const double dx=goal.x-cursor.x,dy=goal.y-cursor.y;
        const double reach=std::clamp(length(size)*p.scale*.40,155.,540.);
        const double distance=std::hypot(dx,dy);
        if (distance<reach) {
            const double amount=(reach-distance)*.82;
            goal.x+=distance<1 ? amount : dx/distance*amount;
            goal.y+=distance<1 ? 0 : dy/distance*amount;
        }
        goal.x=clampAxis(goal.x,work.left+36.,work.right-36.);
        goal.y=clampAxis(goal.y,work.top+36.,work.bottom-36.);
        awake_|=spring(c.x,springCenter_.x,goal.x,dt,.12,17);
        awake_|=spring(c.y,springCenter_.y,goal.y,dt,.12,17);
    } else if (effect_==Effect::Orbit) {
        const Point center{(work.left+double(work.right))*.5,(work.top+double(work.bottom))*.5};
        const auto bounds=flat().bounds();
        const double width=work.right-work.left,height=work.bottom-work.top;
        const double rx=std::max(0.,std::min((width-(bounds.right-bounds.left))*.5-8,width*.22));
        const double ry=std::max(0.,std::min((height-(bounds.bottom-bounds.top))*.5-8,height*.18));
        auto phase=[&](double x,double y) {
            const double nx=x/std::max(rx,1.),ny=y/std::max(ry,1.);
            const double scale=std::hypot(nx,ny);
            return std::pair{scale,scale>1e-9?std::atan2(ny,nx):orbitAngle_};
        };
        if (!orbitReady_) {
            const auto [scale,angle]=phase(c.x-center.x,c.y-center.y);
            orbitScale_=scale;
            orbitAngle_=angle;
            orbitVelocity_=0;
            orbitReady_=true;
        }
        if (chord) {
            const auto [scale,angle]=phase(c.x-center.x,c.y-center.y);
            orbitScale_=scale;
            if (scale>1e-9) orbitAngle_=angle;
            orbitVelocity_=0;
            rest_.center=c;
        } else {
            spring(orbitScale_,orbitVelocity_,1.,dt,.001,4.5);
            orbitAngle_=wrap(orbitAngle_+.62*dt);
            c={center.x+orbitScale_*rx*std::cos(orbitAngle_),
               center.y+orbitScale_*ry*std::sin(orbitAngle_)};
            rest_.center=c;
        }
    }
    bool clothChanged=false;
    if (cloth_) {
        clothChanged=cloth_->step(dt,flat());
        awake_|=cloth_->awake();
    }
    return clothChanged || oldFold!=fold_ || oldDock!=dock_ ||
        c.x!=old.center.x || c.y!=old.center.y || p.scale!=old.pose.scale ||
        p.flip!=old.pose.flip || p.roll!=old.pose.roll || p.pitch!=old.pose.pitch || p.yaw!=old.pose.yaw;
}

bool Motion::collide(Motion& other,Bounds work) {
    if (effect_!=Effect::Gravity || other.effect_!=Effect::Gravity ||
        gesture_!=Gesture::None || other.gesture_!=Gesture::None) return false;
    const auto a=flat().bounds(),b=other.flat().bounds();
    const int x=std::min(a.right-b.left,b.right-a.left);
    const int y=std::min(a.bottom-b.top,b.bottom-a.top);
    if (x<=0 || y<=0) return false;
    const bool horizontal=a.right-a.left+b.right-b.left<=work.right-work.left;
    const bool vertical=a.bottom-a.top+b.bottom-b.top<=work.bottom-work.top;
    if (!horizontal && !vertical) return false;
    // When a whole row is wedged between walls, try stacking it instead.
    // An overfull desktop has no exact solution. Accept overlap after a
    // bounded number of contact corrections until a new gesture wakes it.
    if (pressure_>=40 || other.pressure_>=40) return false;
    if (std::abs(speed_.x-other.speed_.x)+std::abs(speed_.y-other.speed_.y)<120) {
        ++pressure_;
        ++other.pressure_;
    }
    if (horizontal && (!vertical || (x<y && pressure_<8 && other.pressure_<8))) {
        const bool leftFirst=a.left+a.right<=b.left+b.right;
        auto& left=leftFirst ? *this : other;
        auto& right=leftFirst ? other : *this;
        const int freeLeft=std::max(0,(leftFirst?a:b).left-work.left);
        const int freeRight=std::max(0,work.right-(leftFirst?b:a).right);
        const int shift=std::min(freeLeft,std::max(x/2,x-freeRight));
        left.place.center.x-=shift;
        right.place.center.x+=x-shift;
        if (left.speed_.x>right.speed_.x) {
            const double impulse=.76*(left.speed_.x-right.speed_.x);
            left.speed_.x-=impulse;
            right.speed_.x+=impulse;
        }
        awake_=other.awake_=true;
    } else {
        const bool above=a.top+a.bottom<=b.top+b.bottom;
        auto& upper=above ? *this : other;
        auto& lower=above ? other : *this;
        const int shift=std::min(y,std::max(0,(above?a:b).top-work.top));
        upper.place.center.y-=shift;
        lower.place.center.y+=y-shift;
        if (shift<y) lower.awake_=true;
        const double impact=upper.speed_.y-lower.speed_.y;
        if (impact>0) {
            upper.speed_.y=lower.speed_.y-(impact>95?.43*impact:0.);
            upper.speed_.x*=.9;
        }
        upper.awake_=upper.rotating_ || upper.speed_.y || std::abs(upper.speed_.x)>3 || lower.awake_;
    }
    return true;
}
} // namespace spin
