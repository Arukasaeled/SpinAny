#pragma once
#include "graphics/capture.h"
#include "input/input.h"
#include "scene/motion.h"
#include "graphics/render.h"
#include "veil.h"
#include <optional>
#include <string>
#include <vector>

namespace spin {

constexpr UINT frameReady = WM_APP + 1;
constexpr DWORD overlayStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;

inline Point xy(POINT p) { return {double(p.x),double(p.y)}; }
Bounds desktop();
Bounds workArea(Point p);
void stackBelow(HWND window, HWND above);

struct Region {
    double l=0,t=0,r=1,b=1;
    Point map(Point uv) const { return {l+(r-l)*uv.x,t+(b-t)*uv.y}; }
    bool full() const { return t==0 && b==1 && std::abs(r-l)==1; }
};

// A view owns its input, motion and swap chain. Split views share one Source,
// hence one captured texture, one original rectangle and one recovery record.
class Surface {
    struct Source;
    std::shared_ptr<Source> feed_;
    HWND overlay_;
    Renderer renderer_;
    Input input_;
    Motion motion_;
    Region region_;
    bool shown_{}, stageHidden_{}, dirty_{}, paintOnly_{}, grouped_{}, fitted_{}, reversed_{};
    bool cropping_{}, selecting_{}, backClick_{};
    bool rectangular_{};
    std::vector<Point> outlinePoints_;
    std::vector<POINT> regionPoints_;
    std::vector<POINT> appliedRegionPoints_;
    Bounds overlayBounds_{};
    bool overlayBoundsValid_{};
    std::optional<Bounds> clip_;
    bool copy_{},pinned_{},passthrough_{},transparent_{};
    int opacity_=100;
    double elapsed_{};
    std::optional<Plane> previous_;
    Point from_{}, to_{};
    float depth_{}, fit_{};
    std::optional<Plane> arranged_, displayed_;
    std::wstring lastTitle_;
    POINT last_{};
    int caption_{};
    bool captionMoved_{};
    DWORD captionClick_{};
    POINT captionPt_{},captionStart_{};

    void syncGeometry();
    bool moveDisplayed(const Plane& moved, Point delta, Bounds desk);
    void syncSize();
    void order();
    void invalidate() { dirty_=true; paintOnly_=false; }
    void repaint() {
        // A pending geometry update must still rebuild the hit region.
        if (!dirty_) paintOnly_=true;
        dirty_=true;
    }
    bool layout(const Plane& plane, Bounds viewport);
    HRESULT draw();
    void resetInput();
    bool selectPoint(UINT msg, Point uv, bool mapped);
public:
    explicit Surface(HWND overlay, bool activate=true) : overlay_(overlay), input_(activate) {}
    ~Surface() { close(); }
    HWND source() const;
    HWND overlay() const { return overlay_; }
    bool primary() const;
    bool ready() const;
    bool visible() const { return shown_ && !stageHidden_; }
    bool stageHidden() const { return stageHidden_; }
    bool peeking() const;
    bool grouped() const { return grouped_; }
    bool dragging() const { return caption_ || input_.dragging() || selecting_ || backClick_; }
    bool dirty() const { return dirty_ && (!grouped_ || arranged_.has_value()); }
    bool movingCaption() const { return caption_==HTCAPTION && captionMoved_; }
    bool cropping() const { return cropping_; }
    Region region() const { return region_; }
    const Motion& motion() const { return motion_; }
    bool animating() const;
    Plane plane() const { return arranged_ ? *arranged_ : motion_.plane(); }
    Point local(POINT cursor) const;
    std::wstring title() const;
    HRESULT open(HWND window);
    HRESULT share(const Surface& other);
    void close();
    HRESULT refresh(bool newFrame);
    HRESULT check();
    HRESULT native(bool show,bool activate=true);
    bool shutter() const { return !grouped_ && motion_.effect()==Effect::Shutter; }
    bool child() const { return copy_ || !region_.full(); }
    bool pinned() const { return !grouped_ && pinned_; }
    bool pass() const { return passthrough_; }
    int opacity() const { return opacity_; }
    void pin(bool value);
    void pass(bool value);
    void grab(bool held);
    void opacity(int value);
    bool nativeDock() const;
    void dock(Bounds work,int edge);
    void collapse() { motion_.returnCard(); invalidate(); }
    void transition();
    void raise();
    void arrange(Plane plane, float depth, bool fit, Point translation={},
                 std::optional<Bounds> clip={});
    void elevate();
    void stageVisible(bool visible);
    void shelve();
    void detach();
    void crop(Region local);
    void resetCrop();
    void selectCrop(bool enabled);
    void mirror();
    void offset(Point d);
    void flip();
    void upright();
    void inertia() {
        if (!motion_.inertia) experiment(Effect::None);
        motion_.toggleInertia();
    }
    void experiment(Effect effect, Point uv={.5,.07});
    void begin(Gesture mode, POINT p, DWORD now=GetTickCount());
    void drag(POINT p, DWORD now=GetTickCount());
    void end(DWORD now=GetTickCount());
    bool zoom(int delta,std::optional<Point> focus={});
    void tick(double dt, POINT cursor, bool over, bool chord);
    void wakeGravity() { if (motion_.effect()==Effect::Gravity) motion_.wake(); }
    void wakeShutter() { if (motion_.effect()==Effect::Shutter) motion_.wake(); }
    void collide(Surface& other);
    bool mouse(UINT message, WPARAM keys, POINT p, DWORD time);
    void leave();
    void interruptInput();
};
} // namespace spin
