#pragma once
#ifndef XR_OFFLINE
#error "Mock action dispatch must not be linked into manual builds"
#endif
#include "split-actions.h"
namespace splitpad::sim {
inline linkpad::Channel intent{};
inline Values frame{};
inline unsigned created=0,suggestions=0,destroyed=0,reject=0,detached=0;
inline bool nonfocus=false,broken=false,connected=true,manualClock=false;
inline bool prior[count]{};
inline XrTime changed[count]{};
inline XrTime clockNs=1000000;
inline char paths[96][128]{};
inline XrPath bindings[2][count]{};
inline uint32_t used=0,menuSources=1;
inline bool ok(const XrActionStateGetInfo* q,XrActionType type){
    return !broken&&q&&q->type==XR_TYPE_ACTION_STATE_GET_INFO&&q->action>=1&&q->action<=count&&
        actions[q->action-1].type==type&&!q->subactionPath;
}
#define FUNC(name) inline XrResult XRAPI_CALL name
FUNC(path)(XrInstance,const char* name,XrPath* p){
    if(!name||strlen(name)>127||strstr(name,"system")||strstr(name,"options"))return XR_ERROR_PATH_INVALID;
    for(unsigned i=0;i<used;i++)if(!strcmp(paths[i],name)){*p=i+1;return XR_SUCCESS;}
    if(used>=96)return XR_ERROR_PATH_COUNT_EXCEEDED;
    strcpy(paths[used++],name);*p=used;return XR_SUCCESS;
}
FUNC(create)(XrInstance,const XrActionSetCreateInfo* a,XrActionSet* s){
    if(!a||a->type!=XR_TYPE_ACTION_SET_CREATE_INFO)return XR_ERROR_VALIDATION_FAILURE;
    created=0;suggestions=0;memset(bindings,0,sizeof(bindings));*s=71;return XR_SUCCESS;
}
FUNC(action)(XrActionSet set,const XrActionCreateInfo* a,XrAction* h){
    if(set!=71||!a||created>=count||a->type!=XR_TYPE_ACTION_CREATE_INFO||a->actionType!=actions[created].type||
        strcmp(a->actionName,actions[created].id)||!a->localizedActionName[0])return XR_ERROR_VALIDATION_FAILURE;
    *h=++created;return XR_SUCCESS;
}
FUNC(suggest)(XrInstance,const XrInteractionProfileSuggestedBinding* b){
    if(!b||b->type!=XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING||b->countSuggestedBindings!=menu+1||
        !b->interactionProfile||b->interactionProfile>used)return XR_ERROR_VALIDATION_FAILURE;
    bool index=strstr(paths[b->interactionProfile-1],"valve")!=nullptr;
    for(unsigned i=0;i<b->countSuggestedBindings;++i){
        auto item=b->suggestedBindings[i];
        if(item.action!=i+1||item.binding<1||item.binding>used)return XR_ERROR_PATH_INVALID;
        auto s=paths[item.binding-1];
        if(!strstr(s,actions[i].right?"/user/hand/right/input/":"/user/hand/left/input/"))return XR_ERROR_PATH_INVALID;
        if(index&&(strstr(s,"/x/")||strstr(s,"/y/")||strstr(s,"menu")))return XR_ERROR_PATH_UNSUPPORTED;
    }
    unsigned bit=index?2:1;
    if(reject&bit)return XR_ERROR_PATH_UNSUPPORTED;
    for(unsigned i=0;i<b->countSuggestedBindings;i++)bindings[index?1:0][i]=b->suggestedBindings[i].binding;
    suggestions|=bit;return XR_SUCCESS;
}
FUNC(attach)(XrSession,const XrSessionActionSetsAttachInfo* a){
    if(!a||a->type!=XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO||!suggestions||a->countActionSets!=1||a->actionSets[0]!=71)return XR_ERROR_VALIDATION_FAILURE;
    return XR_SUCCESS;
}
FUNC(sync)(XrSession,const XrActionsSyncInfo* i){
    if(nonfocus)return XR_SESSION_NOT_FOCUSED;
    if(!i||i->type!=XR_TYPE_ACTIONS_SYNC_INFO||i->countActiveActionSets!=1||i->activeActionSets[0].actionSet!=71)return XR_ERROR_VALIDATION_FAILURE;
    auto snapshot=intent.read();
    auto p=snapshot.pad;
    if(!manualClock)clockNs=1000000LL*GetTickCount64();
    frame={};
    if(!connected||!snapshot.live||(!manualClock&&GetTickCount()-snapshot.tick>200))return XR_SUCCESS;
    frame.mask=((1u<<(menu+1))-1)&~detached;
    auto norm=[](int v){return v<0?v/32768.f:v/32767.f;};
    frame.sticks[0]={norm(p.sThumbLX),norm(p.sThumbLY)};
    frame.sticks[1]={norm(p.sThumbRX),norm(p.sThumbRY)};
    frame.buttons[confirm]=(p.wButtons&4096)!=0;
    frame.buttons[back]=(p.wButtons&8192)!=0;
    frame.buttons[interact]=(p.wButtons&16384)!=0;
    frame.buttons[bag]=(p.wButtons&32)!=0;
    frame.buttons[run]=(p.wButtons&64)!=0;
    frame.buttons[otherThumb]=(p.wButtons&128)!=0;
    frame.buttons[menu]=(p.wButtons&16)!=0;
    if(sense::requested()){
        BYTE report[78]={0x31,1};
        report[10]=frame.buttons[menu]?2:0;
        sense::reports.feed(1,report,sizeof(report),GetTickCount());
        frame.buttons[menu]=false;
        frame.mask&=~(1u<<menu);
    }
    for(unsigned i=0;i<count;++i){
        frame.edge[i]=frame.buttons[i]!=prior[i];
        if(frame.edge[i])changed[i]=clockNs;
        prior[i]=frame.buttons[i];frame.changed[i]=changed[i];
    }
    frame.analog[use]=p.bLeftTrigger/255.f;frame.analog[tool]=p.bRightTrigger/255.f;
    frame.analog[previous]=(p.wButtons&256)?1.f:0.f;frame.analog[next]=(p.wButtons&512)?1.f:0.f;
    return XR_SUCCESS;
}
FUNC(vec)(XrSession,const XrActionStateGetInfo* q,XrActionStateVector2f* a){
    if(!ok(q,XR_ACTION_TYPE_VECTOR2F_INPUT)||a->type!=XR_TYPE_ACTION_STATE_VECTOR2F)return XR_ERROR_ACTION_TYPE_MISMATCH;
    auto n=q->action-1;a->currentState=n<2?frame.sticks[n]:XrVector2f{};a->isActive=(frame.mask>>n)&1;return XR_SUCCESS;
}
FUNC(analog)(XrSession,const XrActionStateGetInfo* q,XrActionStateFloat* a){
    if(!ok(q,XR_ACTION_TYPE_FLOAT_INPUT)||a->type!=XR_TYPE_ACTION_STATE_FLOAT)return XR_ERROR_ACTION_TYPE_MISMATCH;
    auto n=q->action-1;a->currentState=frame.analog[n];a->isActive=(frame.mask>>n)&1;return XR_SUCCESS;
}
FUNC(button)(XrSession,const XrActionStateGetInfo* q,XrActionStateBoolean* a){
    if(!ok(q,XR_ACTION_TYPE_BOOLEAN_INPUT)||a->type!=XR_TYPE_ACTION_STATE_BOOLEAN)return XR_ERROR_ACTION_TYPE_MISMATCH;
    auto n=q->action-1;a->currentState=frame.buttons[n];a->isActive=(frame.mask>>n)&1;
    a->changedSinceLastSync=frame.edge[n];a->lastChangeTime=frame.changed[n];return XR_SUCCESS;
}
FUNC(destroy)(XrActionSet set){if(set!=71)return XR_ERROR_HANDLE_INVALID;++destroyed;return XR_SUCCESS;}
FUNC(current)(XrSession,XrPath,XrInteractionProfileState* s){
    return path(1,(suggestions&1)?"/interaction_profiles/oculus/touch_controller":"/interaction_profiles/valve/index_controller",&s->interactionProfile);
}
FUNC(string)(XrInstance,XrPath p,uint32_t n,uint32_t* needed,char* out){
    if(!p||p>used)return XR_ERROR_PATH_INVALID;*needed=unsigned(strlen(paths[p-1])+1);
    if(n<*needed)return XR_ERROR_SIZE_INSUFFICIENT;memcpy(out,paths[p-1],*needed);return XR_SUCCESS;
}
FUNC(sources)(XrSession,const XrBoundSourcesForActionEnumerateInfo* e,uint32_t n,uint32_t* total,XrPath* out){
    if(!n||!e||e->action<1||e->action>count)return XR_ERROR_VALIDATION_FAILURE;
    *total=e->action==menu+1?menuSources:1;
    if(sense::requested()&&e->action==menu+1)*total=0;
    if(*total>n)return XR_ERROR_SIZE_INSUFFICIENT;
    if(sense::requested()&&e->action==confirm+1)return path(1,"/user/hand/right/input/cross/click",out);
    for(unsigned i=0;i<*total;++i)out[i]=bindings[(suggestions&1)?0:1][(e->action-1+i)%count];
    return XR_SUCCESS;
}
FUNC(localized)(XrSession,const XrInputSourceLocalizedNameGetInfo* q,uint32_t n,uint32_t* bytes,char* out){
    if(!q||!q->sourcePath||q->sourcePath>used||n<40)return XR_ERROR_VALIDATION_FAILURE;
    strcpy(out,strstr(paths[q->sourcePath-1],"/right/")?"Right hand fixture":"Left hand fixture");
    *bytes=unsigned(strlen(out)+1);return XR_SUCCESS;
}
FUNC(get)(XrInstance,const char* name,PFN_xrVoidFunction* ptr){
#define BIND(k,f) if(!strcmp(name,"xr" #k)){PFN_xr##k checked=f;*ptr=reinterpret_cast<PFN_xrVoidFunction>(checked);return XR_SUCCESS;}
    BIND(StringToPath,path) BIND(CreateActionSet,create) BIND(CreateAction,action)
    BIND(SuggestInteractionProfileBindings,suggest) BIND(AttachSessionActionSets,attach)
    BIND(SyncActions,sync) BIND(GetActionStateBoolean,button) BIND(GetActionStateFloat,analog)
    BIND(GetActionStateVector2f,vec) BIND(DestroyActionSet,destroy)
    BIND(GetCurrentInteractionProfile,current) BIND(PathToString,string)
    BIND(EnumerateBoundSourcesForAction,sources) BIND(GetInputSourceLocalizedName,localized)
#undef BIND
    *ptr=nullptr;return XR_ERROR_FUNCTION_UNSUPPORTED;
}
#undef FUNC
}
