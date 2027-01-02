#include "surface.h"
#include <dwmapi.h>

namespace spin {
namespace {
// The projection is an unredirected DirectComposition visual. DWM already
// composites the exposed desktop. Invalidating underlying GDI windows along
// every scanline of a rotating polygon can stall SetWindowPos for a whole frame.
constexpr UINT moveFlags=SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_NOREDRAW;
bool sameBounds(Bounds a,Bounds b) {
    return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
}
bool samePoints(const std::vector<POINT>& a,const std::vector<POINT>& b) {
    return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),[](POINT x,POINT y) {
        return x.x==y.x && x.y==y.y;
    });
}
Point midpoint(RECT r) { return {(r.left+r.right)*.5,(r.top+r.bottom)*.5}; }
RECT sourceRect(HWND window,int w,int h) {
    RECT raw{},frame{};
    GetWindowRect(window,&raw);
    if (FAILED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof frame)))
        return raw;
    auto error=[=](RECT r) { return std::abs(r.right-r.left-w)+std::abs(r.bottom-r.top-h); };
    return w && error(raw)<error(frame) ? raw : frame;
}
} // namespace

Bounds desktop() {
    int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
    return {x,y,x+GetSystemMetrics(SM_CXVIRTUALSCREEN),y+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

Bounds workArea(Point p) {
    MONITORINFO info{sizeof info};
    POINT screen{std::lround(p.x),std::lround(p.y)};
    if (!GetMonitorInfoW(MonitorFromPoint(screen,MONITOR_DEFAULTTONEAREST),&info))
        return desktop();
    auto r=info.rcWork;
    return {r.left,r.top,r.right,r.bottom};
}

void stackBelow(HWND window,HWND above) {
    if (!above || window==above) return;
    bool top=(GetWindowLongW(above,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
    bool proxyTop=(GetWindowLongW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
    constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    // Adjacent windows can straddle the topmost boundary. Match the band
    // even when the projection is already the next HWND in the Z order.
    if (top!=proxyTop)
        SetWindowPos(window,top?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,flags);
    if (GetWindow(above,GW_HWNDNEXT)==window) return;
    SetWindowPos(window,above,0,0,0,0,flags);
}

struct Surface::Source {
    HWND window{};
    DWORD pid{};
    ULONGLONG started{};
    Capture capture;
    Veil veil;
    RECT rect{};
    int width{},height{};
    bool active{};
    Surface* receiver{};
    std::vector<Surface*> views;
};

HWND Surface::source() const { return feed_ ? feed_->window : nullptr; }
bool Surface::primary() const { return feed_ && feed_->receiver==this; }
bool Surface::ready() const { return feed_ && feed_->active; }
bool Surface::peeking() const { return feed_ && feed_->veil.peeking(); }

std::wstring Surface::title() const {
    wchar_t label[160]{};
    if (source()) GetWindowTextW(source(),label,160);
    if (!*label && source()) GetClassNameW(source(),label,160);
    return label;
}

HRESULT Surface::open(HWND window) {
    if (source() && window==source()) return S_OK;
    close();
    DWORD id{};
    if (!GetWindowThreadProcessId(window,&id) || id==GetCurrentProcessId() ||
        !IsWindowVisible(window) || !IsWindowEnabled(window) || IsIconic(window) ||
        window==GetShellWindow() || window==GetDesktopWindow() ||
        (GetWindowLongW(window,GWL_EXSTYLE)&WS_EX_NOACTIVATE))
        return E_INVALIDARG;
    feed_=std::make_shared<Source>();
    auto& s=*feed_;
    s.window=window;
    s.pid=id;
    s.receiver=this;
    s.views.push_back(this);
    s.started=GetTickCount64();
    s.rect=sourceRect(window,0,0);
    motion_.place.center=midpoint(s.rect);
    syncSize();
    HRESULT hr=renderer_.start(overlay_);
    if (SUCCEEDED(hr)) hr=s.capture.start(window,renderer_.device(),overlay_,frameReady);
    if (FAILED(hr)) close();
    return hr;
}

HRESULT Surface::share(const Surface& other) {
    if (this==&other || !other.ready() || other.peeking()) return E_INVALIDARG;
    close();
    HRESULT hr=renderer_.start(overlay_);
    if (FAILED(hr)) return hr;
    copy_=true;
    feed_=other.feed_;
    feed_->views.push_back(this);
    region_=other.region_;
    motion_.place=other.motion_.place;
    motion_.place.pose.flip=0;
    syncSize();
    return S_OK;
}

void Surface::resetInput() {
    input_.reset();
    caption_=0;
    cropping_=selecting_=backClick_=false;
    if (motion_.gesture()!=Gesture::None) end();
}

void Surface::interruptInput() {
    input_.reset();
    caption_=0;
    captionClick_=0;
    captionMoved_=backClick_=false;
    if (selecting_) {
        selecting_=false;
        repaint();
    }
    if (motion_.gesture()!=Gesture::None)
        motion_.interrupt(workArea(motion_.place.center),GetTickCount());
}

void Surface::close() {
    if (!feed_) return;
    resetInput();
    auto& s=*feed_;
    const bool notify=primary();
    std::erase(s.views,this);
    if (s.views.empty()) s.veil.restore();
    else if (notify) {
        s.receiver=s.views.front();
        s.capture.redirect(s.receiver->overlay_);
    }
    ShowWindow(overlay_,SW_HIDE);
    grab(true);
    if (GetWindowLongW(overlay_,GWL_EXSTYLE)&WS_EX_TOPMOST)
        SetWindowPos(overlay_,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    copy_=pinned_=passthrough_=false;
    opacity_=100;
    previous_.reset();
    feed_.reset(); // Close the last capture before releasing its D3D device.
    renderer_.stop();
    motion_=Motion{};
    region_={};
    arranged_.reset();
    displayed_.reset();
    clip_.reset();
    lastTitle_.clear();
    shown_=stageHidden_=dirty_=paintOnly_=grouped_=fitted_=reversed_=rectangular_=false;
    overlayBoundsValid_=false;
    depth_=fit_=0;
    captionClick_=0;
}

void Surface::syncSize() {
    const auto& s=*feed_;
    int w=s.width?s.width:s.rect.right-s.rect.left;
    int h=s.height?s.height:s.rect.bottom-s.rect.top;
    motion_.resize({std::max(1.,std::abs(region_.r-region_.l)*w),
                    std::max(1.,std::abs(region_.b-region_.t)*h)});
    invalidate();
}

void Surface::syncGeometry() {
    auto& s=*feed_;
    RECT r=sourceRect(s.window,s.width,s.height);
    if (EqualRect(&s.rect,&r) || IsRectEmpty(&r)) return;
    auto a=midpoint(s.rect), b=midpoint(r);
    s.rect=r;
    for (auto* v:s.views) {
        if (v->pinned()) continue;
        if (v->nativeDock()) v->motion_.nativeTarget(b);
        else if (v->shutter()) continue;
        else v->offset({b.x-a.x,b.y-a.y});
    }
}

void Surface::order() {
    HWND last=source();
    for (auto* v:feed_->views) {
        if (v->grouped_ || !v->shown_ || v->shutter() || v->pinned()) continue;
        stackBelow(v->overlay_,last);
        last=v->overlay_;
    }
}

void Surface::pin(bool value) {
    pinned_=value && child();
    if (pinned()) SetWindowPos(overlay_,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    else order();
}
void Surface::pass(bool value) {
    passthrough_=value && child();
    grab(false);
}
void Surface::grab(bool held) {
    const bool transparent=passthrough_ && !held && !grouped_;
    if (transparent_==transparent) return;
    const auto style=GetWindowLongW(overlay_,GWL_EXSTYLE);
    constexpr DWORD flags=WS_EX_TRANSPARENT|WS_EX_LAYERED;
    SetWindowLongW(overlay_,GWL_EXSTYLE,transparent?style|flags:style&~flags);
    if (transparent) SetLayeredWindowAttributes(overlay_,0,255,LWA_ALPHA);
    transparent_=transparent;
    invalidate();
}
void Surface::opacity(int value) {
    const int next=child()?std::clamp(value,30,100):100;
    if (next==opacity_) return;
    opacity_=next;
    repaint();
}
bool Surface::nativeDock() const {
    return shutter() && !child() && region_.l==0 && feed_->views.size()==1;
}
void Surface::dock(Bounds work,int edge) {
    experiment(Effect::Shutter);
    motion_.dockAt(work,edge);
}
void Surface::transition() {
    previous_=displayed_;
    elapsed_=0;
    invalidate();
}

void Surface::raise() {
    if (!feed_ || grouped_) return;
    if (pinned()) pin(true);
    auto& views=feed_->views;
    auto at=std::find(views.begin(),views.end(),this);
    std::rotate(views.begin(),at,at+1);
    order();
}

bool Surface::layout(const Plane& flat, Bounds vp) {
    // The default hit rectangle follows a resize for free. Clear any polygon
    // left by a previous rotation or a previous user of the spare HWND.
    if (flat.rectangular()) {
        if (!rectangular_) {
            if (!SetWindowRgn(overlay_,nullptr,FALSE)) return false;
            appliedRegionPoints_.clear();
        }
        rectangular_=true;
    } else {
        flat.outline(outlinePoints_);
        regionPoints_.clear();
        for (auto v:outlinePoints_)
            regionPoints_.push_back({std::lround(v.x)-vp.left,std::lround(v.y)-vp.top});
        if (!samePoints(regionPoints_,appliedRegionPoints_)) {
            HRGN shape=CreatePolygonRgn(regionPoints_.data(),int(regionPoints_.size()),WINDING);
            if (!shape || !SetWindowRgn(overlay_,shape,FALSE)) {
                if (shape) DeleteObject(shape);
                return false;
            }
            appliedRegionPoints_=regionPoints_;
        }
        rectangular_=false;
    }
    if (!overlayBoundsValid_ || !sameBounds(overlayBounds_,vp)) {
        if (!SetWindowPos(overlay_,nullptr,vp.left,vp.top,vp.right-vp.left,vp.bottom-vp.top,
            moveFlags|SWP_NOCOPYBITS)) return false;
        overlayBounds_=vp;
        overlayBoundsValid_=true;
    }
    return true;
}

HRESULT Surface::draw() {
    if (peeking() || (grouped_ && !arranged_)) return S_FALSE;
    const bool back=!grouped_ && motion_.back();
    if (!dirty_ && back && shown_ && reversed_) return S_FALSE;
    bool reshape=!displayed_ || (dirty_ && !paintOnly_);
    if (reshape) {
        displayed_=plane();
        if (previous_) displayed_=previous_->tween(*displayed_,1-std::pow(1-elapsed_/.2,3));
    }
    auto vp=displayed_->bounds(), clip=clip_.value_or(desktop());
    // A split near the desktop edge can put a whole tile outside the monitors.
    // Recover that tile without tearing down its siblings and shared capture.
    RECT bounds{vp.left,vp.top,vp.right,vp.bottom};
    if (reshape && !grouped_ && !MonitorFromRect(&bounds,MONITOR_DEFAULTTONULL)) {
        auto c=motion_.place.center;
        auto work=workArea(c);
        offset({std::clamp(c.x,work.left+24.,work.right-24.)-c.x,
                std::clamp(c.y,work.top+24.,work.bottom-24.)-c.y});
        displayed_=plane();
        vp=displayed_->bounds();
    }
    const auto& flat=*displayed_;
    vp={std::max(vp.left,clip.left),std::max(vp.top,clip.top),
        std::min(vp.right,clip.right),std::min(vp.bottom,clip.bottom)};
    if (vp.left>=vp.right || vp.top>=vp.bottom) {
        if (!grouped_) return E_BOUNDS;
        if (shown_) ShowWindow(overlay_,SW_HIDE);
        shown_=dirty_=false;
        return S_FALSE;
    }
    Paint paint{float(region_.l),float(region_.t),float(region_.r),float(region_.b)};
    paint.opacity=grouped_?1.f:opacity_*.01f;
    paint.depth=grouped_ ? depth_ : float(motion_.depth());
    paint.aspect=float(motion_.size.x/motion_.size.y);
    paint.fit=grouped_ && fitted_ ? paint.aspect : 0;
    if (back) {
        paint.back=source();
        if (!reversed_ || lastTitle_.empty()) lastTitle_=title();
    } else if (!grouped_) {
        if (motion_.effect()==Effect::Pin) paint.pin={float(motion_.pin.x),float(motion_.pin.y)};
        if (cropping_) {
            if (!selecting_) paint.selection={0,0,1,1};
            else paint.selection={float(std::min(from_.x,to_.x)),float(std::min(from_.y,to_.y)),
                                  float(std::max(from_.x,to_.x)),float(std::max(from_.y,to_.y))};
        }
    }
    const auto& pose=motion_.place.pose;
    // Crops keep the per-tap clamp so adjacent regions never bleed together.
    FrameView texture{};
    if (!back) {
        const bool mips=region_.full() && (grouped_ || pose.scale<.78 ||
            std::abs(pose.yaw)>.65 || std::abs(pose.pitch)>.65);
        const HRESULT sampled=feed_->capture.sample(mips,texture);
        if (sampled!=S_OK) return sampled;
    }
    HRESULT hr=renderer_.draw(texture,flat,vp,paint);
    if (FAILED(hr)) return hr;
    if (reshape && !layout(flat,vp)) return E_FAIL;
    dirty_=paintOnly_=false;
    reversed_=back;
    fit_=paint.fit;
    if (!shown_) {
        if (!feed_->active) {
            // Never touch the original before presentation and guard acknowledgement.
            if (!feed_->veil.hide(source())) return E_ACCESSDENIED;
            feed_->active=true;
        }
        shown_=true;
        if (!grouped_) order();
        if (!stageHidden_) ShowWindow(overlay_,SW_SHOWNA);
    }
    return S_OK;
}

HRESULT Surface::refresh(bool newFrame) {
    if (!feed_ || (newFrame ? !primary() : !dirty_)) return S_FALSE;
    auto& s=*feed_;
    if (!newFrame) return s.capture.hasFrame()?draw():S_FALSE;
    int w{},h{};
    HRESULT hr=s.capture.next(w,h);
    if (hr!=S_OK) return hr;
    if (w!=s.width || h!=s.height) {
        s.width=w;
        s.height=h;
        syncGeometry();
        for (auto* view:s.views) view->syncSize();
    }
    bool presented=false;
    for (auto* view:s.views) {
        hr=view->draw();
        if (FAILED(hr)) return hr;
        presented|=hr==S_OK;
    }
    return presented?S_OK:S_FALSE;
}

HRESULT Surface::check() {
    if (!primary()) return S_FALSE;
    auto& s=*feed_;
    DWORD pid{},cloaked{};
    GetWindowThreadProcessId(source(),&pid);
    DwmGetWindowAttribute(source(),DWMWA_CLOAKED,&cloaked,sizeof cloaked);
    if (pid!=s.pid || !IsWindowVisible(source()) || IsIconic(source()) ||
        !IsWindowEnabled(source()) || cloaked || (s.active && !s.veil.intact()))
        return RO_E_CLOSED;
    if (!s.active && GetTickCount64()-s.started>3500) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if (s.active) {
        syncGeometry();
        order();
        for (auto* v:s.views) {
            if (!v->reversed_ || !v->shown_) continue;
            auto name=v->title();
            if (name!=v->lastTitle_) {
                v->lastTitle_=std::move(name);
                v->repaint();
            }
        }
    }
    return S_OK;
}

HRESULT Surface::native(bool show,bool activate) {
    if (!ready() || peeking()==show) return S_FALSE;
    if (show) {
        if (!feed_->veil.peek()) return E_FAIL;
        for (auto* v:feed_->views) {
            v->resetInput();
            ShowWindow(v->overlay_,SW_HIDE);
            v->shown_=false;
        }
        if (activate) SetForegroundWindow(source());
    } else {
        if (!IsWindowEnabled(source()) || IsIconic(source()) || !IsWindowVisible(source()))
            return RO_E_CLOSED;
        syncGeometry();
        // During a pool resize there may be no frame yet. Leave the native
        // window intact if there is nothing for the proxy to present.
        if (!feed_->capture.hasFrame()) return RO_E_CLOSED;
        if (!feed_->veil.unpeek()) return E_FAIL;
        for (auto* v:feed_->views) {
            v->invalidate();
            HRESULT hr=v->refresh(false);
            if (FAILED(hr)) return hr;
        }
    }
    return S_OK;
}

void Surface::arrange(Plane flat,float depth,bool fit,Point translation,std::optional<Bounds> clip) {
    const bool moved=(translation.x || translation.y) && grouped_ && arranged_ &&
                     moveDisplayed(flat,translation,desktop());
    if (!grouped_) resetInput();
    grouped_=true;
    grab(true);
    arranged_=std::move(flat);
    depth_=depth;
    fitted_=fit;
    clip_=clip;
    if (!moved) invalidate();
}

void Surface::elevate() {
    SetWindowPos(overlay_,HWND_TOPMOST,0,0,0,0,
        SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOOWNERZORDER);
}

void Surface::stageVisible(bool visible) {
    if (stageHidden_==!visible) return;
    stageHidden_=!visible;
    if (!visible) {
        ShowWindow(overlay_,SW_HIDE);
        return;
    }
    shown_=false;
    invalidate();
}

void Surface::shelve() {
    previous_.reset();
    if (!grouped_ || shown_) resetInput();
    arranged_.reset();
    grouped_=true;
    if (shown_) ShowWindow(overlay_,SW_HIDE);
    shown_=dirty_=false;
}

void Surface::detach() {
    if (!grouped_) return;
    resetInput();
    grouped_=false;
    grab(false);
    if (pinned_) pin(true);
    arranged_.reset();
    clip_.reset();
    invalidate();
    order();
}

void Surface::offset(Point d) {
    motion_.translate(d);
    invalidate();
}

void Surface::crop(Region part) {
    const auto a=region_.map({part.l,part.t}),b=region_.map({part.r,part.b});
    const auto at=motion_.plane().project({(part.l+part.r)*.5,(part.t+part.b)*.5});
    offset({at.x-motion_.place.center.x,at.y-motion_.place.center.y});
    region_={a.x,a.y,b.x,b.y};
    syncSize();
}

void Surface::resetCrop() {
    region_=region_.r<region_.l ? Region{1,0,0,1}:Region{};
    if (!child()) { pin(false); pass(false); opacity(100); }
    syncSize();
}

void Surface::mirror() {
    std::swap(region_.l,region_.r);
    repaint();
}

void Surface::selectCrop(bool enabled) {
    resetInput();
    cropping_=enabled;
    repaint();
}

Point Surface::local(POINT cursor) const {
    Point uv{};
    if (displayed_ && displayed_->pick(xy(cursor),uv)) return uv;
    return {.5,.07};
}

bool Surface::selectPoint(UINT msg, Point uv,bool mapped) {
    if (msg==WM_RBUTTONDOWN) {
        selectCrop(false);
        return true;
    }
    if (msg==WM_LBUTTONDOWN && mapped) {
        from_=to_=uv;
        selecting_=true;
    }
    if (selecting_) {
        if (mapped) to_={std::clamp(uv.x,0.,1.),std::clamp(uv.y,0.,1.)};
        repaint();
        if (msg==WM_LBUTTONUP) {
            selectCrop(false);
            if (std::abs(from_.x-to_.x)*motion_.size.x>=16 &&
                std::abs(from_.y-to_.y)*motion_.size.y>=16) {
                crop({std::min(from_.x,to_.x),std::min(from_.y,to_.y),
                      std::max(from_.x,to_.x),std::max(from_.y,to_.y)});
            }
        }
    }
    return true;
}

void Surface::flip() {
    selectCrop(false);
    motion_.flip();
}

void Surface::upright() {
    resetInput();
    motion_=Motion{};
    motion_.place.center=midpoint(feed_->rect);
    syncSize();
}

void Surface::experiment(Effect effect,Point uv) {
    previous_.reset();
    resetInput();
    motion_.select(effect,workArea(motion_.place.center),uv);
    invalidate();
}

void Surface::begin(Gesture mode,POINT p,DWORD now) {
    if (cropping_) selectCrop(false);
    if (previous_) { previous_.reset(); invalidate(); }
    motion_.begin(mode,xy(p),now);
}
// Rigid translation preserves the composition surface and hit region only
// while the desktop clip is unchanged. Keep picking on the same geometry.
bool Surface::moveDisplayed(const Plane& moved,Point delta,Bounds desk) {
    if (dirty_ || !shown_ || !displayed_) return false;
    const auto a=displayed_->bounds(), b=moved.bounds();
    auto contained=[&](Bounds box) {
        return box.left>=desk.left && box.right<=desk.right &&
               box.top>=desk.top && box.bottom<=desk.bottom;
    };
    if (!contained(a) || !contained(b) || b.left-a.left!=delta.x || b.top-a.top!=delta.y ||
        b.right-a.right!=delta.x || b.bottom-a.bottom!=delta.y ||
        !SetWindowPos(overlay_,nullptr,b.left,b.top,0,0,moveFlags|SWP_NOSIZE)) return false;
    overlayBounds_=b;
    overlayBoundsValid_=true;
    displayed_=moved;
    return true;
}
void Surface::drag(POINT p,DWORD now) {
    const auto desk=desktop();
    const auto old=motion_.place.center;
    if (!motion_.drag(xy(p),desk,now)) return;
    if (motion_.gesture()==Gesture::Move && motion_.effect()!=Effect::Cloth && !grouped_) {
        const auto c=motion_.place.center;
        if (moveDisplayed(motion_.plane(),{c.x-old.x,c.y-old.y},desk)) return;
    }
    invalidate();
}
void Surface::end(DWORD now) {
    motion_.end(workArea(motion_.place.center),now);
}
bool Surface::zoom(int delta,std::optional<Point> focus) {
    if (!motion_.zoom(delta,focus)) return false;
    invalidate();
    return true;
}

bool Surface::animating() const {
    if (previous_ && (!grouped_ || arranged_)) return true;
    return !grouped_ && !cropping_ && !peeking() && !input_.dragging() && !backClick_ &&
        (motion_.gesture()==Gesture::None || motion_.effect()==Effect::Cloth) && motion_.awake();
}
void Surface::tick(double dt,POINT cursor,bool over,bool chord) {
    if (previous_) {
        elapsed_+=dt;
        if (elapsed_>=.2) previous_.reset();
        invalidate();
    }
    if (shutter()) motion_.nativeTarget(midpoint(feed_->rect),nativeDock());
    if (grouped_ || peeking() || cropping_ || input_.dragging() || backClick_ ||
        (!motion_.awake() && !motion_.continuous())) return;
    // An expanding shutter can travel away from the monitor it docks to.
    const auto work=workArea(shutter()?motion_.dockMonitorPoint():motion_.place.center);
    if (motion_.tick(dt,work,xy(cursor),over,chord)) invalidate();
}
void Surface::collide(Surface& other) {
    auto active=[](const Surface& v) {
        return v.ready() && !v.grouped_ && !v.peeking() && !v.dragging() && !v.cropping_;
    };
    if (motion_.effect()!=Effect::Gravity || other.motion_.effect()!=Effect::Gravity) return;
    if (active(*this) && active(other) && motion_.collide(other.motion_,workArea(motion_.place.center))) {
        invalidate();
        other.invalidate();
    }
}

void Surface::leave() {
    if (shown_) input_.forward(source(),{},WM_MOUSELEAVE,0,0);
}

bool Surface::mouse(UINT msg,WPARAM keys,POINT p,DWORD time) {
    if (!shown_ || !displayed_) return false;
    const bool held=dragging();
    Point uv{};
    auto r=feed_->rect;
    bool mapped=displayed_->pick({p.x+.5,p.y+.5},uv,held);
    if (cropping_) return selectPoint(msg,uv,mapped);
    if (reversed_ || backClick_) {
        if (msg==WM_LBUTTONDOWN && mapped) backClick_=true;
        if (msg==WM_LBUTTONUP && backClick_) {
            backClick_=false;
            if (motion_.turned() && mapped && uv.x>=0 && uv.x<=1 && uv.y>=0 && uv.y<=1) flip();
        }
        return true;
    }
    if (mapped && fit_>0) {
        if (fit_>1) uv.y=(uv.y-.5)*fit_+.5;
        else uv.x=(uv.x-.5)/fit_+.5;
        if (!held && (uv.x<0 || uv.x>1 || uv.y<0 || uv.y>1)) mapped=false;
    }
    if (mapped) {
        uv=region_.map(uv);
        const auto pixel=[held](double f,int size) {
            if (!held) return std::clamp(int(f*size),0,size-1);
            return int(std::clamp(std::floor(f*size),-32767.,32767.));
        };
        last_={r.left+pixel(uv.x,r.right-r.left),r.top+pixel(uv.y,r.bottom-r.top)};
    } else if (!held) {
        leave();
        return false;
    }
    if (!held && msg==WM_LBUTTONDOWN) {
        caption_=Input::captionHit(source(),last_);
        if (caption_) {
            captionStart_=p;
            captionMoved_=false;
            if (caption_==HTCAPTION && !grouped_) begin(Gesture::Move,p,time);
            return true;
        }
    }
    if (caption_) {
        if (caption_==HTCAPTION && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            // Keep the original grab point and remember a drag even if it
            // comes back to the press position before release.
            if (!captionMoved_)
                captionMoved_=std::abs(p.x-captionStart_.x)>=GetSystemMetrics(SM_CXDRAG) ||
                              std::abs(p.y-captionStart_.y)>=GetSystemMetrics(SM_CYDRAG);
            if (captionMoved_ && !grouped_) drag(p,time);
        }
        if (msg==WM_LBUTTONUP) {
            const int hit=caption_;
            caption_=0;
            end(time);
            UINT command=0;
            if (hit==HTCAPTION) {
                if (!captionMoved_ && captionClick_ && time-captionClick_<=GetDoubleClickTime() &&
                    std::abs(captionPt_.x-p.x)<=GetSystemMetrics(SM_CXDOUBLECLK)/2 &&
                    std::abs(captionPt_.y-p.y)<=GetSystemMetrics(SM_CYDOUBLECLK)/2)
                    command=IsZoomed(source())?SC_RESTORE:SC_MAXIMIZE;
                captionClick_=!captionMoved_ && !command ? time : 0;
                captionPt_=p;
            } else if (mapped && PtInRect(&r,last_) && Input::captionHit(source(),last_)==hit) {
                if (hit==HTCLOSE) command=SC_CLOSE;
                if (hit==HTMINBUTTON) command=SC_MINIMIZE;
                if (hit==HTMAXBUTTON) command=IsZoomed(source())?SC_RESTORE:SC_MAXIMIZE;
            }
            if (command) PostMessageW(source(),WM_SYSCOMMAND,command,0);
        }
        return true;
    }
    return input_.forward(source(),last_,msg,keys,time);
}
} // namespace spin
