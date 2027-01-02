#include "menu.h"
#include "app/config.h"

namespace spin {
namespace {
void item(HMENU m,UINT id,const wchar_t* label,bool check=false,bool enabled=true) {
    AppendMenuW(m,MF_STRING|(check?MF_CHECKED:0)|(enabled?MF_ENABLED:MF_GRAYED),id,label);
}
void sub(HMENU m,HMENU children,const wchar_t* label) {
    AppendMenuW(m,MF_POPUP,reinterpret_cast<UINT_PTR>(children),label);
}
void separator(HMENU m) { AppendMenuW(m,MF_SEPARATOR,0,nullptr); }

constexpr const wchar_t* modes[]{L"标准刚体",L"侧脸百叶窗",L"布料",L"图钉",L"手风琴折叠",L"重力与碰撞",L"向日葵",L"社恐",L"星轨"};
std::wstring name(Surface& view) {
    auto text=view.title();
    if (text.size()>34) {
        text.resize(33);
        if (IS_HIGH_SURROGATE(text.back())) text.pop_back();
        text+=L"…";
    }
    for (size_t i=0;(i=text.find(L'&',i))!=std::wstring::npos;i+=2) text.insert(i,1,L'&');
    auto& motion=view.motion();
    if (view.grouped()) text+=L"  ·  布局中";
    else if (motion.turned()) text+=L"  ·  背面";
    else if (motion.inertia) text+=L"  ·  惯性旋转";
    else if (motion.effect()!=Effect::None || (view.region().full() && view.region().l==0))
        text+=std::wstring(L"  ·  ")+modes[UINT(motion.effect())];
    if (view.pinned()) text+=L"  ·  置顶";
    if (view.pass()) text+=L"  ·  穿透";
    if (!view.region().full()) text+=L"  ·  裁片";
    if (view.region().r<view.region().l) text+=L"  ·  水平镜像";
    return text;
}
} // namespace

UINT chooseCommand(HWND owner,POINT p,Surface* selected,const std::vector<Surface*>& views,
                   Arrangement layout,MenuMode mode,bool arcRailEnabled) {
    HMENU m=CreatePopupMenu();
    if (!m) return 0;
    const bool recovery=mode==MenuMode::Recovery || mode==MenuMode::ManualPause;
    const bool active=!recovery && selected && layoutReady(*selected);
    const bool group=layout!=Arrangement::Free;
    if (recovery) {
        item(m,0,mode==MenuMode::ManualPause?L"手势已暂停":L"手势已自动暂停",false,false);
    } else if (active) {
        item(m,0,name(*selected).c_str(),false,false);
    } else {
        item(m,0,views.empty()?(L"在窗口上按 "+settings.modifier()+L" 轻点右键").c_str():L"正在接入或临时回正",false,false);
    }
    if (!recovery && std::any_of(views.begin(),views.end(),[&](Surface* v){
        return v!=selected && v->ready() && !v->peeking();
    })) {
        HMENU list=CreatePopupMenu();
        UINT id=selectBase;
        for (auto* v:views) {
            auto label=std::to_wstring(id-selectBase+1)+L"   "+name(*v);
            item(list,id++,label.c_str(),v==selected,v->ready() && !v->peeking());
        }
        sub(m,list,L"选择其他视图");
    }
    if (active) {
        separator(m);
        if (!selected->grouped()) {
            auto& motion=selected->motion();
            auto effect=motion.effect();
            HMENU edges=CreatePopupMenu();
            constexpr const wchar_t* sides[]{L"左侧",L"右侧",L"顶部",L"底部"};
            for (UINT i=0;i<4;++i)
                item(edges,dockBase+i,sides[i],selected->shutter() && motion.edge()==int(i));
            if (selected->shutter()) item(edges,effectBase,L"取消停靠");
            sub(m,edges,L"侧脸百叶窗");
            item(m,flipId,motion.turned()?L"翻回正面":L"翻到背面");
            item(m,uprightId,L"回到正面并复位姿态");
            separator(m);
            HMENU parts=CreatePopupMenu();
            item(parts,cropId,selected->cropping()?L"取消框选":L"框选区域…",false,!motion.turned());
            item(parts,fullId,L"显示完整画面",false,!selected->region().full());
            separator(parts);
            item(parts,splitVId,L"左右切开",false,motion.size.x>=32);
            item(parts,splitHId,L"上下切开",false,motion.size.y>=32);
            item(parts,cloneId,L"复制实时视图");
            item(parts,mirrorId,L"水平镜像",selected->region().l>selected->region().r);
            separator(parts);
            item(parts,removeId,L"移除此视图",false,std::count_if(views.begin(),views.end(),
                [&](Surface* v){return v->source()==selected->source();})>1);
            sub(m,parts,L"切割与镜像");
            if (selected->child()) {
                HMENU live=CreatePopupMenu(),levels=CreatePopupMenu();
                item(live,pinId,L"独立置顶",selected->pinned());
                item(live,passId,L"鼠标穿透 · 按住修饰键抓取",selected->pass());
                for (UINT i=30;i<=100;i+=10) item(levels,alphaBase+i,(std::to_wstring(i)+L"%").c_str());
                CheckMenuRadioItem(levels,alphaBase+30,alphaBase+100,alphaBase+selected->opacity(),MF_BYCOMMAND);
                sub(live,levels,L"不透明度");
                sub(m,live,L"实时贴图");
            }
            HMENU lab=CreatePopupMenu();
            item(lab,effectBase,L"无（标准刚体）");
            item(lab,inertiaId,L"惯性旋转");
            for (UINT i=2;i<ARRAYSIZE(modes);++i) item(lab,effectBase+i,modes[i]);
            CheckMenuRadioItem(lab,0,UINT(Effect::Orbit),motion.inertia?1:selected->shutter()?0:UINT(effect),MF_BYPOSITION);
            sub(m,lab,L"物理与实验玩法");
        } else {
            const auto hint=settings.modifier()+(layout==Arrangement::Cube ?
                L" + 右拖旋转 / 中拖移动 / 滚轮缩放" : L" + 左拖开合与旋转 / 中拖移动 / 滚轮缩放");
            item(m,0,hint.c_str(),false,false);
            if (layout==Arrangement::Fan) item(m,0,L"松开组合键，单击任意一面置前",false,false);
        }
        HMENU space=CreatePopupMenu();
        const bool canArrange=std::count_if(views.begin(),views.end(),[](const Surface* view){
            return layoutReady(*view);
        })>=2;
        item(space,cubeId,L"窗口魔方",layout==Arrangement::Cube,canArrange);
        item(space,fanId,L"折扇",layout==Arrangement::Fan,canArrange);
        item(space,arcRailId,L"侧边弧形任务轨",arcRailEnabled);
        item(space,recentId,L"一键收纳最近 3 窗");
        item(space,detachId,L"解散布局",false,group);
        sub(m,space,L"多窗空间布局");
        separator(m);
        item(m,restoreId,L"恢复此应用原窗\tCtrl+Alt+Backspace");
        if (views.size()>1) item(m,allId,L"全部恢复");
    } else if (!views.empty()) item(m,allId,L"全部恢复");
    if (mode!=MenuMode::View || !active) {
        separator(m);
        if (mode==MenuMode::General) item(m,pauseId,L"暂停手势并显示原窗");
        if (mode==MenuMode::ManualPause) item(m,pauseId,L"继续手势");
        if (mode!=MenuMode::View) item(m,reloadId,L"重新加载配置");
        item(m,helpId,L"操作指南");
        item(m,exitId,L"退出并全部恢复\tCtrl+Alt+End");
        if (!active) SetMenuDefaultItem(m,helpId,FALSE);
    }
    SetForegroundWindow(owner);
    const UINT chosen=TrackPopupMenuEx(m,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY|
        (mode!=MenuMode::View?TPM_BOTTOMALIGN:0),p.x,p.y,owner,nullptr);
    DestroyMenu(m);
    PostMessageW(owner,WM_NULL,0,0);
    return chosen;
}
} // namespace spin
