#pragma once
// Included inside splitpad after the logical actions. OpenXR 1.0, with
// extension profiles only when enabled on this instance.
enum class Layout { touch, index, frame, wand, cosmos, wmr };
struct Profile {
    const char* name;
    Layout layout;
    const char* extension=nullptr;
};
constexpr Profile profiles[]={
    {"oculus/touch_controller",Layout::touch},
    {"valve/index_controller",Layout::index},
    {"htc/vive_controller",Layout::wand},
    {"microsoft/motion_controller",Layout::wmr},
    {"valve/frame_controller_valve",Layout::frame,"XR_VALVE_frame_controller_interaction"},
    {"htc/vive_cosmos_controller",Layout::cosmos,XR_HTC_VIVE_COSMOS_CONTROLLER_INTERACTION_EXTENSION_NAME},
    {"htc/vive_focus3_controller",Layout::touch,XR_HTC_VIVE_FOCUS3_CONTROLLER_INTERACTION_EXTENSION_NAME},
    {"hp/mixed_reality_controller",Layout::touch,XR_EXT_HP_MIXED_REALITY_CONTROLLER_EXTENSION_NAME},
    {"bytedance/pico_neo3_controller",Layout::touch,XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME},
    {"bytedance/pico4_controller",Layout::touch,XR_BD_CONTROLLER_INTERACTION_EXTENSION_NAME},
    {"bytedance/pico_ultra_controller_bd",Layout::touch,XR_BD_ULTRA_CONTROLLER_INTERACTION_EXTENSION_NAME}
};
constexpr unsigned profileCount=sizeof(profiles)/sizeof(Profile);

static_assert(profileCount<=32);
constexpr unsigned padsSupported(){
    unsigned bits=0;
    for(unsigned n=0;n<profileCount;++n){
        auto shape=profiles[n].layout;
        if(shape==Layout::wand||shape==Layout::wmr)bits|=1u<<n;
    }
    return bits;
}
constexpr unsigned padProfiles=padsSupported();

struct Component {
    bool right;
    const char* path;
};
inline Component component(Layout layout,Key k){
    const bool right=actions[k].right;
    switch(layout){
    case Layout::index:
        return {right,actions[k].index};
    case Layout::frame:
        switch(k){
        case interact:return {true,"x/click"};
        case bag:return {false,"view/click"};
        case menu:return {true,"menu/click"};
        case previous:case next:return {right,"bumper/click"};
        default:break;
        }
        break;
    case Layout::cosmos:
        if(k==previous||k==next)return {right,"shoulder/click"};
        break;
    case Layout::wand:
    case Layout::wmr:
        switch(k){
        case confirm:return {true,"squeeze/click"};
        case back:return {false,"squeeze/click"};
        case menu:return {true,"menu/click"};
        case previous:case next:return {right,nullptr};
        case interact:return {false,layout==Layout::wand?"menu/click":"trackpad/click"};
        case bag:return {false,layout==Layout::wand?nullptr:"menu/click"};
        case padClick:return {true,"trackpad/click"};
        default:break;
        }
        if(layout==Layout::wand){
            if(k==walkPad||k==aimPad)return {right,"trackpad"};
            if(k==move||k==look)return {right,nullptr};
            if(k==leftPress)return {false,"trackpad/click"};
            if(k==run||k==otherThumb)return {right,nullptr};
        }else if(k==toolPad)return {true,"trackpad"};
        break;
    case Layout::touch:break;
    }
    return {right,actions[k].touch};
}

// Snapshot the extension names once. The loader may list unrelated extensions.
struct ControllerExtensions {
    unsigned enabled=0;
    template<class Extensions>
    unsigned append(const Extensions& available,const char** names,unsigned used){
        enabled=0;
        for(unsigned i=0;i<profileCount;++i){
            auto ext=profiles[i].extension;
            if(!ext)continue;
            bool present=false;
            for(const auto& e:available)if(!strcmp(e.extensionName,ext)){present=true;break;}
            if(!present)continue;
            unsigned j=0;
            while(j<used && strcmp(names[j],ext))++j;
            if(j==used)names[used++]=ext;
            enabled|=1u<<i;
        }
        return used;
    }
};
