#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace spin {

struct Pose {
    double roll = 0, yaw = 0, pitch = 0, scale = 1, flip = 0;
};

struct Point { double x, y; };
struct Vertex { float x, y, w, u, v, light = 1; };
struct Bounds { int left, top, right, bottom; };
struct MeshPoint { Point screen; double w; Point uv; float light = 1; };

class Plane {
    friend class Cloth;
    struct Vec3 {
        double x, y, z;
        double dot(Vec3 b) const { return x*b.x + y*b.y + z*b.z; }
        Vec3 operator+(Vec3 b) const { return {x+b.x, y+b.y, z+b.z}; }
        Vec3 operator-(Vec3 b) const { return {x-b.x, y-b.y, z-b.z}; }
        Vec3 operator*(double k) const { return {x*k, y*k, z*k}; }
    };

    // Triangle strip, clockwise in screen coordinates.
    static constexpr std::array<Point, 4> corners{{{0,0}, {1,0}, {0,1}, {1,1}}};
    Point center_;
    double width_, height_, focal_;
    Vec3 right_, down_, normal_;
    std::vector<MeshPoint> grid_;
    int cols_{}, rows_{};
    float pleat_{};

    MeshPoint node(Point uv, Vec3 offset = {}, float light = 1) const {
        const double x = (uv.x - 0.5) * width_ + offset.x;
        const double y = (uv.y - 0.5) * height_ + offset.y;
        const Vec3 p = right_*x + down_*y + normal_*offset.z;
        const double w = 1.0 + p.z / focal_;
        return {{center_.x + p.x/w, center_.y + p.y/w}, w, uv, light};
    }

    // Both the rasterizer and the hit test use the same diagonal (TR to BL).
    // When folds overlap, the last drawn triangle owns that pixel.
    bool meshPick(Point p, Point& uv, bool outside) const {
        double best = (std::numeric_limits<double>::max)();
        bool found = false;
        auto test = [&](const MeshPoint& a, const MeshPoint& b, const MeshPoint& c) {
            const double bx = b.screen.x - a.screen.x, by = b.screen.y - a.screen.y;
            const double cx = c.screen.x - a.screen.x, cy = c.screen.y - a.screen.y;
            const double det = bx*cy - by*cx;
            if (std::abs(det) < 1e-9) return false;
            const double px = p.x - a.screen.x, py = p.y - a.screen.y;
            const double j = (px*cy - py*cx)/det, k = (py*bx - px*by)/det;
            const double i = 1-j-k;
            const bool inside = i >= -1e-9 && j >= -1e-9 && k >= -1e-9;
            if (!inside && !outside) return false;
            const double u = i/a.w, v = j/b.w, w = k/c.w;
            const double sum = u+v+w;
            if (sum <= 1e-9) return false;
            if (!inside) {
                // Continue a captured drag beyond the silhouette using the
                // nearest triangle's local tangent, including negative UVs.
                auto edge = [&](Point s, Point t) {
                    const double x = t.x-s.x, y = t.y-s.y;
                    const double f = std::clamp(((p.x-s.x)*x + (p.y-s.y)*y)/(x*x+y*y), 0., 1.);
                    const double dx = p.x-s.x-f*x, dy = p.y-s.y-f*y;
                    return dx*dx+dy*dy;
                };
                const double distance = (std::min)({edge(a.screen,b.screen),edge(a.screen,c.screen),
                                                    edge(b.screen,c.screen)});
                if (distance >= best) return false;
                best = distance;
            }
            uv = {(a.uv.x*u + b.uv.x*v + c.uv.x*w)/sum,
                  (a.uv.y*u + b.uv.y*v + c.uv.y*w)/sum};
            if (inside) {
                uv.x = std::clamp(uv.x,0.,1.);
                uv.y = std::clamp(uv.y,0.,1.);
            }
            found = true;
            return inside;
        };
        for (int y = rows_-1; y >= 0; --y) {
            for (int x = cols_-1; x >= 0; --x) {
                const MeshPoint* t = &grid_[y*(cols_+1)+x];
                const MeshPoint* b = t + cols_ + 1;
                if (test(b[1],b[0],t[1]) || test(t[0],t[1],b[0])) return true;
            }
        }
        return found;
    }

public:
    static constexpr double maxTilt = 1.2566370614359172; // 72 degrees
    static constexpr double minScale = 0.2, maxScale = 3.0;

    Plane(double width, double height, Point center, Pose pose) : center_(center) {
        const double scale = std::clamp(pose.scale, minScale, maxScale);
        width_ = (std::max)(1.0, width) * scale;
        height_ = (std::max)(1.0, height) * scale;
        // Zoom preserves perspective. Every corner stays within 0.4 focal lengths of z=0.
        focal_ = 1.25 * std::hypot(width_, height_);

        const double pitch = std::clamp(pose.pitch, -maxTilt, maxTilt);
        const double yaw = std::clamp(pose.yaw, -maxTilt, maxTilt) + pose.flip;
        const auto axisValue=[](double value) {
            return std::abs(value)<=4*std::numeric_limits<double>::epsilon()?0.:value;
        };
        const double sx = axisValue(std::sin(pitch)), cx = axisValue(std::cos(pitch));
        const double sy = axisValue(std::sin(yaw)), cy = axisValue(std::cos(yaw));
        const double sz = axisValue(std::sin(pose.roll)), cz = axisValue(std::cos(pose.roll));
        // Rz(roll) * Ry(yaw) * Rx(pitch), +y down, +z away from the eye.
        right_  = {cy*cz,             cy*sz,            -sy};
        down_   = {sx*sy*cz - cx*sz,  sx*sy*sz + cx*cz, sx*cy};
        normal_ = {cx*sy*cz + sx*sz,  cx*sy*sz - sx*cz, cx*cy};
    }

    // Row-major regular UV lattice, (cols+1) by (rows+1) vertices. Screen
    // positions are already divided by the positive homogeneous depth w.
    Plane(std::vector<MeshPoint> grid, int cols, int rows) : Plane(1,1,{},{}) {
        if (cols > 0 && rows > 0 && grid.size() == (std::size_t(cols)+1)*(std::size_t(rows)+1)) {
            cols_ = cols;
            rows_ = rows;
            grid_ = std::move(grid);
        }
    }

    Plane tween(const Plane& target,double t) const {
        if (t>=1) return target;
        auto a=vertices({0,0,2,2}),b=target.vertices({0,0,2,2});
        std::vector<MeshPoint> mesh;
        mesh.reserve(4);
        for (int i=0;i<4;++i) {
            auto p=project(corners[i]),q=target.project(corners[i]);
            mesh.push_back({{std::lerp(p.x,q.x,t),std::lerp(p.y,q.y,t)},
                std::lerp(double(a[i].w),double(b[i].w),t),corners[i],std::lerp(a[i].light,b[i].light,float(t))});
        }
        return Plane(std::move(mesh),1,1);
    }

    Plane accordion(double amount = 1.0) const {
        if (amount <= 0 || !grid_.empty()) return *this;
        constexpr int folds = 10;
        // Keep a sliver of each pleat facing the viewer, even at steep tilt.
        const double limit = std::atan2(0.9*std::abs(normal_.z),
                                         std::abs(right_.z) + 0.6*width_/focal_);
        const double angle = (std::min)(1.01,limit)*(std::min)(amount,1.);
        const double squeeze = (std::cos(angle)-1)*width_;
        const double rise = width_*std::sin(angle)/folds;
        std::vector<MeshPoint> grid;
        grid.reserve(2*(folds+1));
        for (int y = 0; y <= 1; ++y) {
            for (int x = 0; x <= folds; ++x) {
                const double u = double(x)/folds;
                grid.push_back(node({u,double(y)}, {(u-.5)*squeeze,0,(x&1)?0:-rise}));
            }
        }
        Plane mesh(std::move(grid),folds,1);
        mesh.pleat_ = float(std::sin(angle));
        return mesh;
    }

    Point project(Point uv) const {
        if (grid_.empty()) return node(uv).screen;
        const int x = int(std::clamp(uv.x*cols_, 0., cols_-1.));
        const int y = int(std::clamp(uv.y*rows_, 0., rows_-1.));
        const MeshPoint* t = &grid_[y*(cols_+1)+x];
        const MeshPoint* b = t + cols_ + 1;
        const double u = uv.x*cols_-x, v = uv.y*rows_-y;
        // Reverse the perspective divide before interpolating in UV space.
        const bool upper = u+v<=1;
        const MeshPoint& a = upper ? t[0] : b[1];
        const double i = std::abs(1-u-v)*a.w;
        const double j = (upper ? u : 1-v)*t[1].w;
        const double k = (upper ? v : 1-u)*b[0].w;
        return {(i*a.screen.x+j*t[1].screen.x+k*b[0].screen.x)/(i+j+k),
                (i*a.screen.y+j*t[1].screen.y+k*b[0].screen.y)/(i+j+k)};
    }

    Bounds bounds() const {
        const Point initial = grid_.empty() ? center_ : grid_[0].screen;
        double l = initial.x, r = l, t = initial.y, b = t;
        auto include = [&](Point p) {
            l = (std::min)(l, p.x);
            t = (std::min)(t, p.y);
            r = (std::max)(r, p.x);
            b = (std::max)(b, p.y);
        };
        if (grid_.empty()) for (Point uv : corners) include(node(uv).screen);
        else for (const auto& q : grid_) include(q.screen);
        const int left = int(std::floor(l)), top = int(std::floor(t));
        return {left,top,(std::max)(left+1,int(std::ceil(r))),(std::max)(top+1,int(std::ceil(b)))};
    }

    bool rectangular() const {
        if (!grid_.empty() || right_.z!=0 || down_.z!=0) return false;
        return (right_.y==0 && down_.x==0) || (right_.x==0 && down_.y==0);
    }

    void outline(std::vector<Point>& points) const {
        points.clear();
        if (grid_.empty()) {
            points.reserve(corners.size());
            for (Point uv : corners) points.push_back(project(uv));
            return;
        }
        points.reserve(2*(cols_+rows_));
        auto add = [&](int x, int y) { points.push_back(grid_[y*(cols_+1)+x].screen); };
        for (int x=0; x<cols_; ++x) add(x,0);
        for (int y=0; y<rows_; ++y) add(cols_,y);
        for (int x=cols_; x>0; --x) add(x,rows_);
        for (int y=rows_; y>0; --y) add(0,y);
    }
    std::vector<Point> outline() const {
        std::vector<Point> points;
        outline(points);
        return points;
    }

private:
    struct Clip {
        double sx, sy;
        Bounds vp;
        explicit Clip(Bounds b) : sx(2.0/(b.right-b.left)), sy(2.0/(b.bottom-b.top)), vp(b) {}
        Vertex operator()(const MeshPoint& p, float light = 1) const {
            const double x = ((p.screen.x-vp.left)*sx-1)*p.w;
            const double y = (1-(p.screen.y-vp.top)*sy)*p.w;
            return {float(x),float(y),float(p.w),float(p.uv.x),float(p.uv.y),p.light*light};
        }
    };
public:
    std::array<Vertex, 4> vertices(Bounds viewport) const {
        const Clip clip(viewport);
        std::array<Vertex, 4> result{};
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (grid_.empty()) result[i] = clip(node(corners[i]));
            else result[i] = clip(grid_[(i/2)*rows_*(cols_+1) + (i%2)*cols_]);
        }
        return result;
    }

    void triangles(Bounds vp, std::vector<Vertex>& out) const {
        if (grid_.empty()) {
            const auto p = vertices(vp);
            out.assign({p[0],p[1],p[2], p[2],p[1],p[3]});
            return;
        }
        const Clip clip(vp);
        out.clear();
        out.reserve(6*cols_*rows_);
        for (int y = 0; y < rows_; ++y) {
            for (int x = 0; x < cols_; ++x) {
                const MeshPoint* t = &grid_[y*(cols_+1)+x];
                const MeshPoint* b = t + cols_ + 1;
                const float light = 1 + ((x&1) ? -.26f : .05f)*pleat_;
                const Vertex tr = clip(t[1],light), bl = clip(b[0],light);
                out.insert(out.end(), {clip(t[0],light),tr,bl, bl,tr,clip(b[1],light)});
            }
        }
    }

    bool pick(Point screen, Point& uv, bool allowOutside = false) const {
        if (!grid_.empty()) return meshPick(screen,uv,allowOutside);
        // Intersect the ray from (0,0,-focal_) with the plane through the origin.
        const Vec3 ray{screen.x - center_.x, screen.y - center_.y, focal_};
        const double denom = normal_.dot(ray);
        if (std::abs(denom) <= focal_*1e-9 || std::abs(normal_.z) < 1e-9 || denom*normal_.z <= 0)
            return false;
        const double t = normal_.z * focal_ / denom;
        const Vec3 p{ray.x*t, ray.y*t, (t-1.0)*focal_};
        uv = {0.5 + p.dot(right_)/width_, 0.5 + p.dot(down_)/height_};
        if (allowOutside) return true;
        constexpr double eps = 1e-9;
        if (uv.x < -eps || uv.x > 1+eps || uv.y < -eps || uv.y > 1+eps) return false;
        uv.x = std::clamp(uv.x, 0.0, 1.0);
        uv.y = std::clamp(uv.y, 0.0, 1.0);
        return true;
    }
};

} // namespace spin
