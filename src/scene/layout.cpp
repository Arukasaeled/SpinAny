#include "layout.h"
#include "cube_faces.h"
#include "app/config.h"
#include <numbers>

namespace spin {
namespace {
struct Vec {
    double x,y,z;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator*(double k) const { return {x*k,y*k,z*k}; }
};
struct Face { Vec normal,u,v; };
// Outward normal, then local texture axes. Opposite sides share exact edges.
constexpr Face faces[]{
    {{0,0,-1},{1,0,0},{0,1,0}}, {{1,0,0},{0,0,1},{0,1,0}},
    {{0,-1,0},{1,0,0},{0,0,-1}}, {{0,0,1},{-1,0,0},{0,1,0}},
    {{-1,0,0},{0,0,-1},{0,1,0}}, {{0,1,0},{1,0,0},{0,0,1}}
};
static_assert(ARRAYSIZE(faces)==cubeFaceCount);
} // namespace

void Layout::cube(Point translation) {
    const double sx=std::sin(pose_.pitch),cx=std::cos(pose_.pitch);
    const double sy=std::sin(pose_.yaw),cy=std::cos(pose_.yaw);
    const double sz=std::sin(pose_.roll),cz=std::cos(pose_.roll);
    auto rotate=[&](Vec v) -> Vec {
        const double y=v.y*cx-v.z*sx,z=v.y*sx+v.z*cx;
        const double x=v.x*cy+z*sy;
        return {x*cz-y*sz,x*sz+y*cz,z*cy-v.x*sy};
    };
    const double half=side_*pose_.scale*.5;
    const double focal=half*6.;
    for (size_t i=0;i<cards_.size();++i) {
        const auto& face=faces[i];
        const Vec n=rotate(face.normal);
        // For a convex cube hidden faces don't need a swap-chain present.
        if (-focal*n.z<=half+.01) { cards_[i]->shelve(); continue; }
        std::vector<MeshPoint> mesh;
        mesh.reserve(4);
        for (int y=0;y<2;++y) for (int x=0;x<2;++x) {
            const auto pos=rotate(face.normal+face.u*(2*x-1)+face.v*(2*y-1))*half;
            const double w=1+pos.z/focal;
            const float light=float(.80-.20*n.z-.07*n.y);
            mesh.push_back({{center_.x+pos.x/w,center_.y+pos.y/w},w,{double(x),double(y)},light});
        }
        cards_[i]->arrange(Plane(std::move(mesh),1,1),float(1+n.z),true,translation);
        frontToBack_.push_back(cards_[i]);
    }
}

void Layout::fan(Point translation) {
    const double span=side_*pose_.scale;
    const double radius=span*1.02;
    const size_t count=cards_.size();
    for (size_t i=0;i<count;++i) {
        const double t=2.*i/(count-1)-1;
        const double angle=t*spread_+pose_.roll;
        auto* card=cards_[i];
        const double aspect=card->motion().size.x/card->motion().size.y;
        const double w=span*std::min(1.,aspect*.88),h=w/aspect;
        Point c{center_.x+radius*std::sin(angle),
                center_.y+radius*(.91-std::cos(angle))};
        Pose p{angle,pose_.yaw+.24*t,pose_.pitch,1};
        card->arrange(Plane(w,h,c,p),float(.48*std::abs(t)),false,translation);
    }
    lift(cards_[front_]);
}

void Layout::project(Point translation) {
    frontToBack_.clear();
    if (kind_==Arrangement::Cube) cube(translation);
    if (kind_==Arrangement::Fan) fan(translation);
}

void Layout::start(Arrangement kind,std::vector<Surface*> cards) {
    clear();
    if (cards.size()<2 || (kind==Arrangement::Cube && cards.size()!=cubeFaceCount)) return;
    cards_=std::move(cards);
    kind_=kind;
    auto work=workArea(cards_.front()->motion().place.center);
    center_={(work.left+work.right)*.5,(work.top+work.bottom)*.5};
    const double w=work.right-work.left,h=work.bottom-work.top;
    pose_={};
    if (kind_==Arrangement::Cube) {
        pose_.yaw=.56;
        pose_.pitch=.38;
        side_=.53*std::min(w,h);
    } else {
        side_=std::min(.43*w,.69*h);
        spread_=.56;
        front_=cards_.size()/2;
        std::rotate(cards_.begin(),cards_.begin()+1,cards_.begin()+front_+1);
    }
    project();
}

void Layout::clear() {
    for (auto* card:cards_) card->detach();
    cards_.clear();
    frontToBack_.clear();
    kind_=Arrangement::Free;
    gesture_=Gesture::None;
}

void Layout::lift(Surface* card) {
    if (kind_!=Arrangement::Fan) return;
    auto at=std::find(cards_.begin(),cards_.end(),card);
    if (at==cards_.end()) return;
    front_=size_t(at-cards_.begin());
    // Each card exposes an edge on the side away from the selected card.
    frontToBack_.clear();
    frontToBack_.push_back(card);
    for (size_t step=1;step<cards_.size();++step) {
        if (step<=front_) frontToBack_.push_back(cards_[front_-step]);
        if (front_+step<cards_.size()) frontToBack_.push_back(cards_[front_+step]);
    }
}

void Layout::order() const {
    if (frontToBack_.empty()) return;
    HWND anchor=GetTopWindow(nullptr);
    while (anchor) {
        if (std::any_of(cards_.begin(),cards_.end(),[&](Surface* v){return v->source()==anchor;})) break;
        anchor=GetWindow(anchor,GW_HWNDNEXT);
    }
    if (!anchor) return;
    for (auto* card:frontToBack_) {
        if (!card->visible()) continue;
        stackBelow(card->overlay(),anchor);
        anchor=card->overlay();
    }
}

void Layout::begin(Gesture gesture,POINT p) {
    gesture_=gesture;
    startCenter_=center_;
    startPose_=pose_;
    startSpread_=spread_;
    origin_=xy(p);
}

void Layout::drag(POINT p) {
    if (gesture_==Gesture::None) return;
    const double dx=p.x-origin_.x,dy=p.y-origin_.y;
    if (gesture_==Gesture::Move) {
        auto desk=desktop();
        const auto old=center_;
        center_={std::clamp(startCenter_.x+dx,desk.left+12.,desk.right-12.),
                 std::clamp(startCenter_.y+dy,desk.top+12.,desk.bottom-12.)};
        if (center_.x!=old.x || center_.y!=old.y) project({center_.x-old.x,center_.y-old.y});
        return;
    } else if (gesture_==Gesture::Roll) {
        if (kind_==Arrangement::Fan) {
            pose_.roll=std::clamp(startPose_.roll+dx*.004,-.65,.65);
            spread_=std::clamp(startSpread_-dy*.003,.12,.95);
        } else {
            pose_.roll=std::remainder(startPose_.roll+dx*.009,2*std::numbers::pi);
        }
    } else {
        // Dragging a cube moves its visible face with the pointer.
        pose_.yaw=startPose_.yaw-dx*.007;
        pose_.pitch=startPose_.pitch+dy*.007;
        if (kind_==Arrangement::Fan) {
            pose_.yaw=std::clamp(pose_.yaw,-.94,.94);
            pose_.pitch=std::clamp(pose_.pitch,-1.,1.);
        }
    }
    project();
}
bool Layout::zoom(int delta,std::optional<Point> focus) {
    const double previous=pose_.scale;
    const double next=std::clamp(pose_.scale*settings.zoomMultiplier(delta),.25,2.);
    if (next==pose_.scale) return false;
    if (focus && settings.zoomAtCursor) {
        const double ratio=next/previous;
        center_.x=std::lerp(focus->x,center_.x,ratio);
        center_.y=std::lerp(focus->y,center_.y,ratio);
    }
    pose_.scale=next;
    project();
    return true;
}
} // namespace spin
