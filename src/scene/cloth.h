#pragma once

#include "plane.h"

namespace spin {

// A small damped spring lattice. The top edge follows the frame exactly.
// Positions are offsets from a pleated rest shape, in fractions of window
// width, height and short side respectively. Resizing never resets the cloth.
class Cloth {
    using V = Plane::Vec3;
    static constexpr int cols = 12, rows = 8, stride = cols + 1;
    static constexpr int count = stride*(rows+1);
    struct Particle { V pos{}, vel{}; };
    std::array<Particle,count> nodes_{};
    Point origin_{};
    V right_{1,0,0}, down_{0,1,0}, normal_{0,0,1};
    double width_ = 640, height_ = 480;
    bool ready_{}, awake_{true};

    V local(V delta) const {
        return {delta.dot(right_)/width_, delta.dot(down_)/height_,
                delta.dot(normal_)/(std::min)(width_,height_)};
    }

    // Limit adjacent strain after a fast throw or a teleport. Starting at
    // the anchors and limiting both axes keeps the UV cells from inverting.
    void constrain(int i) {
        const V top = nodes_[i-stride].pos;
        const V left = i%stride ? nodes_[i-1].pos : top;
        const double dx = i%stride ? .30/cols : .30/rows;
        auto limit = [&](double k, double t, double l) {
            const double lo = (std::max)({-.15, t-.30/rows, l-dx});
            const double hi = (std::min)({ .15, t+.30/rows, l+dx});
            return (std::max)(lo, (std::min)(hi,k));
        };
        V& p = nodes_[i].pos;
        p = {limit(p.x,top.x,left.x),limit(p.y,top.y,left.y),limit(p.z,top.z,left.z)};
    }

    double integrate(double h) {
        // Semi-implicit Euler with a maximum 1/120 s step. Compute all spring
        // forces before moving nodes so there is no directional integration bias.
        for (int i = stride; i < count; ++i) {
            auto& n = nodes_[i];
            V tension = nodes_[i-stride].pos - n.pos;
            if (i+stride < count) tension = tension + nodes_[i+stride].pos - n.pos;
            if (i%stride) tension = tension + nodes_[i-1].pos - n.pos;
            if (i%stride < cols) tension = tension + nodes_[i+1].pos - n.pos;
            n.vel = (n.vel + (tension*1100 - n.pos*99)*h)*(1/(1+8*h));
        }
        double peak = 0;
        for (int i = stride; i < count; ++i) {
            auto& n = nodes_[i];
            n.pos = n.pos + n.vel*h;
            constrain(i);
            peak = (std::max)(peak, n.pos.dot(n.pos) + .0025*n.vel.dot(n.vel));
        }
        return peak;
    }

public:
    bool awake() const { return awake_; }

    // Local application point, screen-space impulse in pixels per second.
    void kick(Point uv, Point impulse) {
        V v = local({impulse.x,impulse.y,0});
        v.z += .7*v.x - .4*v.y;
        const double length = std::sqrt(v.dot(v));
        if (length > 4) v = v*(4/length);
        for (int i = stride; i < count; ++i) {
            const double x = double(i%stride)/cols - uv.x;
            const double y = double(i/stride)/rows - uv.y;
            nodes_[i].vel = nodes_[i].vel + v*std::exp(-14*(x*x+y*y));
        }
        awake_ = true;
    }

    // Call once on activation, on frame motion, and while awake. Returns true
    // for the final frame too, to present the exact resting shape before sleep.
    bool step(double seconds, const Plane& flat) {
        const V shift{flat.center_.x-origin_.x,flat.center_.y-origin_.y,0};
        const V turnX = flat.right_ - right_, turnY = flat.down_ - down_;
        origin_ = flat.center_;
        right_ = flat.right_;
        down_ = flat.down_;
        normal_ = flat.normal_;
        width_ = flat.width_;
        height_ = flat.height_;
        if (!ready_) {
            ready_ = true;
            kick({.72,.85},{width_*.8,-height_*.25});
        } else if (shift.dot(shift) + turnX.dot(turnX) + turnY.dot(turnY) > 1e-10) {
            for (int i = stride; i < count; ++i) {
                const double u = double(i%stride)/cols, v = double(i/stride)/rows;
                V d = local(shift + turnX*((u-.5)*width_) + turnY*((v-.5)*height_));
                d.z += (.55-u)*d.x + .3*d.y;
                nodes_[i].pos = nodes_[i].pos - d*(.35+.58*v);
                constrain(i);
            }
            awake_ = true;
        }
        if (!awake_) return false;
        const double dt = std::clamp(seconds,0.,1./15.);
        const int steps = (std::max)(1,int(std::ceil(dt*120)));
        double peak = 0;
        for (int s = 0; s < steps; ++s) peak = integrate(dt/steps);
        if (peak < 1e-8) {
            nodes_ = {};
            awake_ = false;
        }
        return true;
    }

    Plane deform(const Plane& flat) const {
        if (!flat.grid_.empty()) return flat;
        std::vector<MeshPoint> grid;
        grid.reserve(count);
        const double width = flat.width_, height = flat.height_;
        const double depth = (std::min)(width,height)*flat.normal_.z*flat.normal_.z;
        for (int i = 0; i < count; ++i) {
            const double u = double(i%stride)/cols, v = double(i/stride)/rows;
            const V p = nodes_[i].pos;
            const double phase = 4*3.141592653589793*u + v*.8;
            const double sag = .028*v*(4*u*(1-u));
            const double z = .03*std::sin(phase)*v + p.z;
            const int a = i%stride ? i-1 : i, b = i%stride < cols ? i+1 : i;
            const double slope = .377*std::cos(phase)*v + (nodes_[b].pos.z-nodes_[a].pos.z)*cols/(b-a);
            const float light = float(std::clamp(.964+.26*slope,.76,1.07));
            grid.push_back(flat.node({u,v}, {(p.x+(.5-u)*.04*v)*width,
                                             (p.y+sag)*height,z*depth},light));
        }
        return Plane(std::move(grid),cols,rows);
    }
};
} // namespace spin
