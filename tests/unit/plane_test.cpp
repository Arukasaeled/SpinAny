#include "scene/plane.h"
#include "scene/cloth.h"
#include <cstdio>
#include <cstdlib>

using namespace spin;

static void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Plane test failed on line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

static bool near(Point a, Point b, double eps = 1e-8) {
    return std::hypot(a.x - b.x, a.y - b.y) < eps;
}

static void verify(Plane plane, Point center) {
    CHECK(near(plane.project({0.5,0.5}), center));
    const Bounds bounds = plane.bounds();
    CHECK(bounds.right > bounds.left && bounds.bottom > bounds.top);
    for (int y = 0; y <= 10; ++y) {
        for (int x = 0; x <= 10; ++x) {
            const Point uv{x/10.0, y/10.0}, p = plane.project(uv);
            CHECK(p.x >= bounds.left && p.x <= bounds.right);
            CHECK(p.y >= bounds.top && p.y <= bounds.bottom);
            Point hit{};
            CHECK(plane.pick(p, hit) && near(uv, hit));
        }
    }

    // The overlay may be clipped to a monitor, shifting its origin.
    const Bounds vp{bounds.left + 5, bounds.top - 9, bounds.right + 21, bounds.bottom + 8};
    const auto vertices = plane.vertices(vp);
    std::array<Point, 4> screen{};
    for (int i = 0; i < 4; ++i) {
        const auto& v = vertices[i];
        CHECK(v.w > 0 && v.u == (i%2) && v.v == (i/2));
        screen[i] = {vp.left + (1.0 + double(v.x)/v.w)*(vp.right - vp.left)/2,
                     vp.top + (1.0 - double(v.y)/v.w)*(vp.bottom - vp.top)/2};
        CHECK(near(screen[i], plane.project({v.u, v.v}), 0.001));
    }
    // Simulate perspective-correct GPU interpolation at each triangle centroid.
    for (int start : {0,1}) {
        Point p{}, uv{}, hit{};
        double sum = 0;
        for (int i = start; i < start+3; ++i) {
            p.x += screen[i].x / 3;
            p.y += screen[i].y / 3;
            const auto& v = vertices[i];
            uv.x += v.u / double(v.w);
            uv.y += v.v / double(v.w);
            sum += 1.0 / v.w;
        }
        CHECK(plane.pick(p, hit));
        CHECK(near(hit, {uv.x/sum, uv.y/sum}, 0.00001));
    }
}

static void verifyMesh(const Plane& plane, size_t faces, size_t edges) {
    const Bounds b = plane.bounds();
    const Bounds vp{b.left+7,b.top-2,b.right+39,b.bottom+17};
    const auto outline = plane.outline();
    std::vector<Point> reused{{-1,-1}};
    plane.outline(reused);
    CHECK(outline.size()==edges);
    CHECK(reused.size()==outline.size());
    for (size_t i=0; i<outline.size(); ++i) CHECK(near(reused[i],outline[i]));
    const auto* storage=reused.data();
    plane.outline(reused);
    CHECK(reused.data()==storage);
    for (auto p : outline)
        CHECK(p.x>=b.left && p.x<=b.right && p.y>=b.top && p.y<=b.bottom);

    std::vector<Vertex> list(8);
    plane.triangles(vp,list);
    CHECK(list.size()==faces*3);
    // Independent reference: recover a point inside each triangle from the
    // actual float stream, then compare GPU interpolation with desktop picking.
    for (size_t i=0; i<list.size(); i+=3) {
        Point p{}, uv{}, hit{};
        double sum = 0;
        for (size_t j=0; j<3; ++j) {
            const auto& v = list[i+j];
            CHECK(v.w>0 && v.light>=.72f && v.light<=1.08f);
            const double ratio = double(j+1)/6;
            p.x += ratio*(vp.left + (1+double(v.x)/v.w)*(vp.right-vp.left)/2);
            p.y += ratio*(vp.top + (1-double(v.y)/v.w)*(vp.bottom-vp.top)/2);
            uv.x += v.u*ratio/v.w;
            uv.y += v.v*ratio/v.w;
            sum += ratio/v.w;
        }
        CHECK(plane.pick(p,hit));
        CHECK(near(hit,{uv.x/sum,uv.y/sum},1e-5));
        CHECK(near(plane.project(hit),p,.001));
    }
}

static void meshChecks() {
    CHECK(Plane(500,300,{0,0},{}).rectangular());
    constexpr double pi=3.14159265358979323846;
    CHECK(Plane(500,300,{0,0},{pi}).rectangular());
    CHECK(Plane(500,300,{0,0},{0,0,0,1,pi}).rectangular());
    CHECK(Plane(500,300,{0,0},{pi/2}).rectangular());
    CHECK(Plane(500,300,{0,0},{-pi/2}).rectangular());
    CHECK(!Plane(500,300,{0,0},{pi+1e-12}).rectangular());
    CHECK(!Plane(500,300,{0,0},{pi/2+1e-12}).rectangular());
    CHECK(!Plane(500,300,{0,0},{.12}).rectangular());
    CHECK(!Plane(500,300,{0,0},{0,.5}).rectangular());
    CHECK(!Plane(500,300,{0,0},{0,0,.5}).rectangular());
    CHECK(!Plane(500,300,{0,0},{}).accordion().rectangular());
    // A camera-projected face with nonuniform depth, plus a captured drag
    // continuing across its left border.
    Plane face({{{-130,40},.62,{0,0}}, {{105,64},1.26,{1,0}},
                {{-140,194},.97,{0,1}},{{104,201},1.36,{1,1}}},1,1);
    verifyMesh(face,2,4);
    Point hit{};
    CHECK(!face.pick({-170,115},hit));
    CHECK(face.pick({-170,115},hit,true) && hit.x<0);
    for (int i=0; i<=10; ++i)
        for (int j=0; j<=10; ++j) {
            const Point uv{i*.1,j*.1};
            CHECK(face.pick(face.project(uv),hit) && near(uv,hit));
        }
    Plane overlap({{{0,0},1,{0,0}},{{100,0},1,{.5,0}},{{0,0},1,{1,0}},
                   {{0,100},1,{0,1}},{{100,100},1,{.5,1}},{{0,100},1,{1,1}}},2,1);
    CHECK(overlap.pick({25,25},hit) && near(hit,{.875,.25}));

    constexpr Point center{-504.25,275.5};
    for (double yaw : {-1.25,-.5,0.,.5,1.25}) {
        for (double pitch : {-1.25,0.,1.25}) {
            const Plane flat(937,506,center,{.3,yaw,pitch,.7});
            verifyMesh(flat,2,4);
            verifyMesh(flat.accordion(0),2,4);
            verifyMesh(flat.accordion(.37),20,22);
            verifyMesh(flat.accordion(),20,22);
            verify(Plane(937,506,center,{-.41,yaw,pitch,.8,3.141592653589793}),center);
        }
    }
    const Plane edge(600,400,{0,0},{0,0,0,1,1.5707963267948966});
    CHECK(edge.bounds().right>edge.bounds().left);
    CHECK(!edge.pick({0,0},hit));
}

static void clothChecks() {
    const Plane start(840,520,{280,321},{.3,-.24,.12});
    const Plane moved(840,520,{390,252},{.12,-.32,.21});
    Cloth cloth;
    CHECK(cloth.awake() && cloth.step(0,start));
    for (int i=0; i<8; ++i) CHECK(cloth.step(.016,start));
    verifyMesh(cloth.deform(start),192,40);
    CHECK(cloth.step(.016,moved));
    const Plane thrown = cloth.deform(moved);
    CHECK(near(thrown.project({.5,0}),moved.project({.5,0})));
    verifyMesh(thrown,192,40);
    for (int i=0; i<180 && cloth.awake(); ++i) CHECK(cloth.step(.016,moved));
    CHECK(!cloth.awake() && !cloth.step(.016,moved));
    const Plane still = cloth.deform(moved);
    CHECK(!near(thrown.project({.5,1}),still.project({.5,1}),5));
    verifyMesh(still,192,40);
    cloth.kick({.75,.8},{300,180});
    CHECK(cloth.awake() && cloth.step(1./120,moved));
    CHECK(!near(cloth.deform(moved).project({.75,.75}),still.project({.75,.75}),.1));
    // Exercise a long UI stall and abrupt multi-monitor movements.
    for (int i=0; i<24; ++i) {
        const Plane flat(992,352,{i%2 ? 1000. : -1300.,double(i*26)},
                         {.19*i,1.17*std::sin(.5*i),1.2*std::cos(.6*i),1});
        CHECK(cloth.step(i%5 ? .016 : .4,flat));
        verifyMesh(cloth.deform(flat),192,40);
    }
}

static void stressChecks() {
    Cloth cloth;
    std::vector<Vertex> list;
    unsigned state=78313;
    auto rnd=[&]() {
        state = state*1664525u + 1013904223u;
        return double(state & 0xffffff) / 16777216.;
    };
    size_t inverted=0, picks=0;
    // Reproducible pose sweep including the transition through a flip.
    for (int i=0; i<1024; ++i) {
        const Point c{rnd()*4500-2250,rnd()*3000-1500};
        const Pose pose{rnd()*6.28,(2*rnd()-1)*Plane::maxTilt,(2*rnd()-1)*Plane::maxTilt,
                        .2+rnd()*2.8,rnd()*3.141592653589793};
        const Plane p(64+rnd()*2200,64+rnd()*1600,c,pose);
        cloth.step(.005+rnd()*.04,p);
        const Plane mesh = i%3 ? cloth.deform(p) : p.accordion(rnd());
        mesh.triangles(mesh.bounds(),list);
        const double winding = std::cos(pose.yaw+pose.flip)<0 ? 1. : -1.;
        for (size_t j=0; j<list.size(); j+=3) {
            auto a=list[j],b=list[j+1],d=list[j+2];
            const double bx=b.x/b.w-a.x/a.w, by=b.y/b.w-a.y/a.w;
            const double dx=d.x/d.w-a.x/a.w, dy=d.y/d.w-a.y/a.w;
            if (winding*(bx*dy-by*dx)<=0) ++inverted;
        }
        const Point uv{rnd(),rnd()};
        Point hit{};
        if (!mesh.pick(mesh.project(uv),hit) || !near(uv,hit)) ++picks;
    }
    std::printf("Winding inversions=%zu, roundtrip errors=%zu\n",inverted,picks);
    CHECK(!inverted && !picks);
}

int main() {
    const Plane flat(801, 601, {-1100.5, 400.5}, {});
    const auto b = flat.bounds();
    CHECK(b.left == -1501 && b.right == -700 && b.top == 100 && b.bottom == 701);
    Point hit{};
    CHECK(!flat.pick({-600, 200}, hit));
    CHECK(flat.pick({-600, 200}, hit, true) && hit.x > 1);
    const Plane rolled(800, 600, {0,0}, {1.5707963267948966});
    CHECK(near(rolled.project({1, 0.5}), {0,400}));
    const Point center{-1510.25, 1035.5};
    for (double roll : {-2.9, 0.0, 1.5, 5.0})
        for (double yaw : {-1.6, -0.4, 0.0, 1.2, 1.6})
            for (double pitch : {-1.3, 0.0, 0.5, 1.3})
                for (double scale : {0.2, 1.0, 3.0})
                    verify(Plane(1365, 768, center, {roll, yaw, pitch, scale}), center);
    meshChecks();
    clothChecks();
    stressChecks();
    std::puts("Plane, flip, perspective mesh, fold and sleeping cloth tests passed.");
}
