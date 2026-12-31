#pragma once
// Offline oracle. The path and action expectations below are deliberately
// independent of the table compiled into the player.
namespace coverage {
using namespace splitpad;
namespace mock=splitpad::sim;
struct Route {
    const char *family,*profile,*extension;
    const char *bindings[18];
};
#define STICKS "Lthumbstick","Rthumbstick"
#define CLICKS "Lthumbstick/click","Rthumbstick/click"
#define TRIGGERS "Rtrigger/value","Ltrigger/value"
#define STANDARD STICKS,"Ra/click","Rb/click","Lx/click","Ly/click",CLICKS,TRIGGERS
#define GRIPS "Lsqueeze/value","Rsqueeze/value"
#define TOUCH STANDARD,GRIPS,"Lmenu/click"
constexpr Route expected[]={
    {"Sense","oculus/touch_controller","",{TOUCH}},
    {"Quest","oculus/touch_controller","",{TOUCH}},
    {"Index","valve/index_controller","",{STICKS,"Ra/click","Rb/click","La/click","Lb/click",CLICKS,TRIGGERS,GRIPS,"Ltrackpad/force"}},
    {"Frame","valve/frame_controller_valve","XR_VALVE_frame_controller_interaction",
        {STICKS,"Ra/click","Rb/click","Rx/click","Lview/click",CLICKS,TRIGGERS,"Lbumper/click","Rbumper/click","Rmenu/click"}},
    {"Wands","htc/vive_controller","",{nullptr,nullptr,"Rsqueeze/click","Lsqueeze/click","Lmenu/click",nullptr,
        nullptr,nullptr,TRIGGERS,nullptr,nullptr,"Rmenu/click","Ltrackpad/click","Rtrackpad/click","Ltrackpad","Rtrackpad"}},
    {"Cosmos","htc/vive_cosmos_controller","XR_HTC_vive_cosmos_controller_interaction",
        {STANDARD,"Lshoulder/click","Rshoulder/click","Lmenu/click"}},
    {"Focus3","htc/vive_focus3_controller","XR_HTC_vive_focus3_controller_interaction",{TOUCH}},
    {"WMR","microsoft/motion_controller","",{STICKS,"Rsqueeze/click","Lsqueeze/click","Ltrackpad/click","Lmenu/click",
        CLICKS,TRIGGERS,nullptr,nullptr,"Rmenu/click",nullptr,"Rtrackpad/click",nullptr,nullptr,"Rtrackpad"}},
    {"WMR","hp/mixed_reality_controller","XR_EXT_hp_mixed_reality_controller",{TOUCH}},
    {"Pico","bytedance/pico_neo3_controller","XR_BD_controller_interaction",{TOUCH}},
    {"Pico","bytedance/pico4_controller","XR_BD_controller_interaction",{TOUCH}},
    {"Pico","bytedance/pico_ultra_controller_bd","XR_BD_ultra_controller_interaction",{TOUCH}}
};
#undef TOUCH
#undef STANDARD
#undef STICKS
#undef CLICKS
#undef TRIGGERS
#undef GRIPS
constexpr const char* ids[]={"walk","look","confirm","back","interact","backpack","run","chord","tool","use",
                            "previous","next","pause","wandpress","padclick","walkpad","aimpad","toolpad"};
struct Submission {
    const char* profile;
    const char* path[18];
};
inline Submission submitted[12]{};
inline unsigned calls=0;
inline const char* rejectProfile="";
inline bool matches(const Route& route,const Submission& actual){
    if(!actual.profile||strcmp(route.profile,actual.profile))return false;
    for(unsigned i=0;i<18;i++){
        const auto spec=route.bindings[i];
        auto source=actual.path[i];
        if(!spec){if(source)return false;continue;}
        char path[128];
        snprintf(path,sizeof(path),"/user/hand/%s/input/%s",spec[0]=='L'?"left":"right",spec+1);
        if(!source||strcmp(path,source))return false;
    }
    return true;
}
inline bool complete(const Submission* list,unsigned size){
    for(auto& route:expected){
        unsigned found=0;
        for(unsigned i=0;i<size;i++)if(matches(route,list[i]))++found;
        if(found!=1)return false;
    }
    return size==11;
}
static XrResult XRAPI_CALL record(XrInstance,const XrInteractionProfileSuggestedBinding* b){
    assert(calls<12 && b->interactionProfile && b->interactionProfile<=mock::used);
    auto& row=submitted[calls++];
    row={};
    auto path=mock::paths[b->interactionProfile-1];
    assert(!strncmp(path,"/interaction_profiles/",22));
    row.profile=path+22;
    for(unsigned i=0;i<b->countSuggestedBindings;++i){
        auto item=b->suggestedBindings[i];
        assert(item.action && item.action<=18 && item.binding && item.binding<=mock::used);
        auto& slot=row.path[item.action-1];
        assert(!slot);
        for(auto other:row.path)assert(other!=mock::paths[item.binding-1]);
        slot=mock::paths[item.binding-1];
    }
    if(!strcmp(row.profile,rejectProfile))return XR_ERROR_PATH_UNSUPPORTED;
    mock::suggestions|=1;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL dispatch(XrInstance i,const char* name,PFN_xrVoidFunction* out){
    if(!strcmp(name,"xrSuggestInteractionProfileBindings")){
        PFN_xrSuggestInteractionProfileBindings fn=record;
        *out=reinterpret_cast<PFN_xrVoidFunction>(fn);
        return XR_SUCCESS;
    }
    if(!strcmp(name,"xrCreateAction")&&!strcmp(rejectProfile,"wandpress")){
        PFN_xrCreateAction fn=[](XrActionSet s,const XrActionCreateInfo* a,XrAction* h) XRAPI_PTR -> XrResult{
            // Simulate an unavailable auxiliary action. Keep a gap in the
            // mock's action numbers so subsequent identities stay observable.
            if(!strcmp(a->actionName,"wandpress")){++mock::created;return XR_ERROR_LIMIT_REACHED;}
            return mock::action(s,a,h);
        };
        *out=reinterpret_cast<PFN_xrVoidFunction>(fn);
        return XR_SUCCESS;
    }
    return mock::get(i,name,out);
}
inline void inventory(){
    static_assert(count==18);
    for(auto family:{"Sense","Quest","Index","Frame","Wands","Cosmos","Focus3","WMR","Pico"}){
        unsigned seen=0;
        for(const auto& r:expected)if(!strcmp(r.family,family))++seen;
        assert(seen==(!strcmp(family,"WMR")?2u:!strcmp(family,"Pico")?3u:1u));
    }
    for(unsigned n=0;n<count;n++){
        assert(!strcmp(ids[n],splitpad::actions[n].id));
        auto type=n<2||n>=15?XR_ACTION_TYPE_VECTOR2F_INPUT:
                  n>=8&&n<=11?XR_ACTION_TYPE_FLOAT_INPUT:XR_ACTION_TYPE_BOOLEAN_INPUT;
        assert(splitpad::actions[n].type==type);
    }
    XrExtensionProperties available[6]{};
    unsigned supplied=0;
    for(auto& row:expected){
        if(!*row.extension)continue;
        bool seen=false;
        for(unsigned j=0;j<supplied;++j)if(!strcmp(available[j].extensionName,row.extension))seen=true;
        if(!seen){assert(supplied<6);strcpy(available[supplied++].extensionName,row.extension);}
    }
    const char* names[16]={"graphics","clock"};
    ControllerExtensions options;
    for(auto& ext:available){
        XrExtensionProperties only[]={ext};
        assert(options.append(only,names,2)==3 && !strcmp(names[2],ext.extensionName));
        for(unsigned j=0;j<profileCount;++j){
            bool match=profiles[j].extension&&!strcmp(ext.extensionName,profiles[j].extension);
            assert(bool(options.enabled&(1u<<j))==match);
        }
    }
    assert(options.append(available,names,2)==8);
    Driver d;
    assert(d.start(dispatch,1,1,nullptr,options.enabled));
    assert(complete(submitted,calls));
    for(auto& row:expected)printf("PASS submitted %s %s\n",row.family,row.profile);
    assert(!complete(submitted,calls-1));
    submitted[calls]=submitted[0];
    assert(!complete(submitted,calls+1));
    auto saved=submitted[0];
    for(auto bad:{"","/user/hand/left/input/a/click","/user/hand/right/input/system/click"}){
        submitted[0].path[2]=bad;
        assert(!complete(submitted,calls));
    }
    submitted[0]=saved;
    for(unsigned k=0;k<13;++k){
        submitted[0].path[k]=nullptr;
        assert(!complete(submitted,calls));
        submitted[0]=saved;
    }
    d.stop();
    calls=0;
    assert(d.start(dispatch,1,1,nullptr)&&calls==4);
    d.stop();
    calls=0;
    rejectProfile="htc/vive_controller";
    assert(d.start(dispatch,1,1,nullptr,options.enabled)&&calls==11);
    assert(!(d.suggested&4)&&(d.suggested&1));
    d.stop();
    calls=0;
    rejectProfile="wandpress";
    assert(d.start(dispatch,1,1,nullptr,options.enabled)&&calls==10);
    assert(!d.handles[leftPress] && !(d.suggested&4) && (d.suggested&1));
    d.stop();
    rejectProfile="";
    puts("PASS independent nine families, absent extensions, isolated rejection, omitted profile/action, duplicate and wrong hand");
}
inline void pads(){
    Output out;
    linkpad::Pad p{};
    Values v{};
    v.mask=(1u<<confirm)|(1u<<back)|(1u<<leftPress)|(1u<<padClick)|(1u<<walkPad)|(1u<<aimPad);
    auto update=[&](){return out.poll(v,p);};
    v.wandAxes[0]={.4f,0};
    v.wandAxes[1]={.8f,0};
    assert(!update()&&update()&&!p.sThumbLX&&!p.sThumbRX);
    v.buttons[leftPress]=true;
    v.buttons[padClick]=true;
    assert(update()&&p.sThumbLX>9000&&!p.sThumbRX&&p.wButtons==linkpad::next);
    v.wandAxes[1]={-.9f,0};
    assert(update()&&p.wButtons==linkpad::next&&!p.sThumbRX);
    v.buttons[padClick]=v.buttons[leftPress]=false;
    assert(update()&&linkpad::neutral(p));
    v.buttons[padClick]=true;
    assert(update()&&p.wButtons==linkpad::prev);
    v.buttons[padClick]=false;
    assert(update());
    v.wandAxes[1]={0,.85f};
    v.buttons[padClick]=true;
    assert(update()&&p.wButtons==linkpad::pack&&!p.sThumbRY);
    v.buttons[padClick]=false;
    assert(update());
    v.wandAxes[1]={};
    v.buttons[padClick]=true;
    assert(update()&&p.wButtons==linkpad::rs);
    v.wandAxes[1]={.8f,0};
    assert(update()&&p.sThumbRX>20000&&p.wButtons==linkpad::rs);
    v.wandAxes[0]={};
    v.buttons[leftPress]=true;
    assert(update()&&!p.sThumbRX&&!p.sThumbLX);
    controls::ThumbChord chord;
    auto click=[&](DWORD t){auto w=p.wButtons;auto pulse=chord.poll(w,t,true);assert(!w);return pulse;};
    assert(!click(1)&&!click(650)&&click(651)&&!click(750));
    v.buttons[leftPress]=v.buttons[padClick]=false;
    assert(update()&&linkpad::neutral(p)&&!click(800));
    v.mask=(1u<<move)|(1u<<look)|(1u<<confirm)|(1u<<padClick)|(1u<<toolPad);
    v.pad={-.7f,0};
    assert(update()&&!p.wButtons);
    v.sticks[1]={.6f,0};
    v.buttons[padClick]=true;
    assert(update()&&p.wButtons==linkpad::prev&&p.sThumbRX>16000);
    v.mask&=~(1u<<toolPad);
    assert(update()&&!p.wButtons);
    puts("PASS wand press zones, release, drag, chord suppression and WMR independent pad");
}
inline void faults(){
    Driver d;
    mock::detached=0;
    assert(d.start(mock::get,1,1,nullptr));
    linkpad::Pad p{};
    auto step=[&](WORD w){
        linkpad::Pad sample{};
        sample.wButtons=w;
        sample.sThumbLX=w?19000:0;
        mock::intent.send(sample,true,GetTickCount());
        return d.sample(true,p);
    };
    assert(!step(0)&&step(0));
    mock::detached=1u<<confirm;
    assert(step(linkpad::accept|linkpad::primary) && p.wButtons==linkpad::primary && p.sThumbLX);
    mock::detached=0;
    assert(step(linkpad::accept)&&!p.wButtons);
    assert(step(0)&&step(linkpad::accept)&&p.wButtons==linkpad::accept);
    auto read=d.GetActionStateFloat;
    d.GetActionStateFloat=[](XrSession s,const XrActionStateGetInfo* q,XrActionStateFloat* f) XRAPI_PTR -> XrResult {
        if(q->action==previous+1)return XR_ERROR_PATH_UNSUPPORTED;
        return mock::analog(s,q,f);
    };
    assert(step(linkpad::accept|linkpad::prev|linkpad::next)&&p.wButtons==(linkpad::accept|linkpad::next));
    d.GetActionStateFloat=read;
    assert(step(linkpad::prev)&&!p.wButtons);
    assert(step(0)&&step(linkpad::prev)&&p.wButtons==linkpad::prev);
    // A single action read can report a session failure even after a valid sync.
    d.GetActionStateFloat=[](XrSession,const XrActionStateGetInfo*,XrActionStateFloat*) XRAPI_PTR -> XrResult {
        return XR_ERROR_SESSION_LOST;
    };
    assert(!step(linkpad::accept)&&linkpad::neutral(p));
    d.GetActionStateFloat=read;
    assert(!step(linkpad::accept)&&!step(0)&&step(0));
    mock::nonfocus=true;
    assert(!step(linkpad::accept)&&!p.wButtons);
    mock::nonfocus=false;
    assert(!step(linkpad::accept)&&!step(0)&&step(linkpad::accept));
    mock::connected=false;
    assert(!step(0)&&!p.wButtons);
    mock::connected=true;
    assert(!step(linkpad::accept)&&!step(0)&&step(0));
    // Keep the Sony report stream running while swapping the effective Cross source.
    d.bound=[](XrSession s,const XrBoundSourcesForActionEnumerateInfo* e,uint32_t n,uint32_t* used,XrPath* out) XRAPI_PTR -> XrResult {
        if(e->action==confirm+1){*used=1;return mock::path(1,"/user/hand/right/input/a/click",out);}
        return mock::sources(s,e,n,used,out);
    };
    d.describe();
    assert(!d.sonyRight&&d.missingMenu);
    assert(step(linkpad::pause)&&!p.wButtons);
    Sleep(35);
    assert(step(0)&&!p.wButtons);
    d.bound=[](XrSession,const XrBoundSourcesForActionEnumerateInfo*,uint32_t,uint32_t*,XrPath*) XRAPI_PTR -> XrResult {
        return XR_ERROR_RUNTIME_FAILURE;
    };
    d.describe();
    assert(!d.sonyRight&&!d.missingMenu);
    d.stop();
    puts("PASS action read failure, missing confirm, held recovery, disconnect, focus and generic Touch isolation");
}
inline void packets(){
    for(auto& r:expected){
        Output router;
        linkpad::Pad p{};
        Values v{};
        for(unsigned n=0;n<18;++n)if(r.bindings[n])v.mask|=1u<<n;
        auto poll=[&](){return router.poll(v,p);};
        assert(!poll()&&poll());
        const bool wand=!strcmp(r.family,"Wands");
        const bool pad=r.bindings[padClick]!=nullptr;
        auto axes=wand?v.wandAxes:v.sticks;
        axes[0]={-.4f,.6f};
        if(wand)v.buttons[leftPress]=true;
        assert(poll()&&p.sThumbLX<0&&p.sThumbLY>0);
        v.buttons[leftPress]=false;
        axes[0]={};
        if(wand)v.buttons[padClick]=true;
        assert(poll());
        axes[1]={-.5f,.8f};
        assert(poll()&&p.sThumbRX<0&&p.sThumbRY>0);
        v.buttons[padClick]=false;
        axes[1]={};
        assert(poll());
        for(auto key:{confirm,back,interact,bag,run,otherThumb}){
            if(wand && (key==bag || key==run || key==otherThumb))continue;
            constexpr WORD bits[]={linkpad::accept,linkpad::cancel,linkpad::primary,linkpad::pack,linkpad::ls,linkpad::rs};
            v.buttons[key]=true;
            assert(poll()&&p.wButtons==bits[key-confirm]);
            v.buttons[key]=false;
            assert(poll()&&!p.wButtons);
        }
        v.analog[tool]=.75f;
        v.analog[use]=.25f;
        assert(poll()&&p.bRightTrigger==191&&p.bLeftTrigger==64);
        v.analog[tool]=v.analog[use]=0;
        if(!pad){
            v.analog[previous]=1;
            assert(poll()&&p.wButtons==linkpad::prev);
            v.analog[previous]=0;
            v.analog[next]=1;
            assert(poll()&&p.wButtons==linkpad::next);
            v.analog[next]=0;
        }
        assert(poll()&&linkpad::neutral(p));
        v.buttons[menu]=v.edge[menu]=true;
        v.changed[menu]=1000000;
        assert(poll()&&!p.wButtons);
        v.edge[menu]=false;
        assert(poll()&&!p.wButtons);
        v.buttons[menu]=false;
        v.edge[menu]=true;
        v.changed[menu]+=90000000;
        assert(poll()&&p.wButtons==linkpad::pause);
        assert(poll()&&!p.wButtons);
        // An isolated one-sync pulse carries no reliable hold duration.
        v.buttons[menu]=true;
        v.changed[menu]+=100000000;
        assert(poll());
        v.buttons[menu]=false;
        v.changed[menu]+=10000000;
        assert(poll()&&!p.wButtons);
    }
    puts("PASS per-layout stick signs, buttons, analog levels, short release and ambiguous pulse");
}
inline void check(){
    packets();
    inventory();
    pads();
    faults();
}
}
