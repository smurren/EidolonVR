#pragma once
#include "Automatic.h"
#include "sense-options.h"
#include <cmath>
#include <algorithm>
#include "openxr/openxr.h"
namespace splitpad {
// Distinct action objects avoid assuming the same binding on both hands.
// Hardware paths end here. Game and GFx still consume the same WinDrv packet.
enum Key:unsigned {move,look,confirm,back,interact,bag,run,otherThumb,tool,use,previous,next,menu,leftPress,padClick,walkPad,aimPad,toolPad,count};
constexpr struct Action {
 const char *id,*description;
 XrActionType type;
 bool right;
 const char *touch,*index;
} actions[]={
 {"walk","Move or point",XR_ACTION_TYPE_VECTOR2F_INPUT,false,"thumbstick","thumbstick"},
 {"look","Turn and look",XR_ACTION_TYPE_VECTOR2F_INPUT,true,"thumbstick","thumbstick"},
 {"confirm","Confirm or jump",XR_ACTION_TYPE_BOOLEAN_INPUT,true,"a/click","a/click"},
 {"back","Back or posture",XR_ACTION_TYPE_BOOLEAN_INPUT,true,"b/click","b/click"},
 {"interact","Interact or wake",XR_ACTION_TYPE_BOOLEAN_INPUT,false,"x/click","a/click"},
 {"backpack","Backpack",XR_ACTION_TYPE_BOOLEAN_INPUT,false,"y/click","b/click"},
 {"run","Run or recenter left",XR_ACTION_TYPE_BOOLEAN_INPUT,false,"thumbstick/click","thumbstick/click"},
 {"chord","Recenter right",XR_ACTION_TYPE_BOOLEAN_INPUT,true,"thumbstick/click","thumbstick/click"},
 {"tool","Use equipped tool",XR_ACTION_TYPE_FLOAT_INPUT,true,"trigger/value","trigger/value"},
 {"use","Primary trigger",XR_ACTION_TYPE_FLOAT_INPUT,false,"trigger/value","trigger/value"},
 {"previous","Previous tool",XR_ACTION_TYPE_FLOAT_INPUT,false,"squeeze/value","squeeze/value"},
 {"next","Next tool",XR_ACTION_TYPE_FLOAT_INPUT,true,"squeeze/value","squeeze/value"},
 {"pause","Pause on short tap",XR_ACTION_TYPE_BOOLEAN_INPUT,false,"menu/click","trackpad/force"},
 {"wandpress","Left pad press",XR_ACTION_TYPE_BOOLEAN_INPUT,false,nullptr,nullptr},
 {"padclick","Right pad press",XR_ACTION_TYPE_BOOLEAN_INPUT,true,nullptr,nullptr},
 {"walkpad","Move or point on pad",XR_ACTION_TYPE_VECTOR2F_INPUT,false,nullptr,nullptr},
 {"aimpad","Look on pad",XR_ACTION_TYPE_VECTOR2F_INPUT,true,nullptr,nullptr},
 {"toolpad","Tool direction",XR_ACTION_TYPE_VECTOR2F_INPUT,true,nullptr,nullptr}
};
static_assert(sizeof(actions)/sizeof(Action)==count);
#include "ControllerProfiles.h"
struct Values {
 XrVector2f pad{},wandAxes[2]{};
 XrVector2f sticks[2]{};
 bool buttons[count]{};
 float analog[count]{};
 unsigned mask=0;
 XrTime changed[count]{};
 bool edge[count]{};
};
inline SHORT stick(float v){
 v=std::clamp(v,-1.f,1.f);
 return SHORT(std::lround(v<0?v*32768.f:v*32767.f));
}
inline BYTE trigger(float v){return BYTE(std::lround(std::clamp(v,0.f,1.f)*255));}
// Require observed held level and release. One-sync remapped pulses are ambiguous.
struct Tap {
 enum Decision { none, press, qualified, longHold, pulse, invalid, interrupted };
 bool armed=false,down=false,pending=false;
 XrTime pressed=0,duration=0;
 unsigned heldSamples=0,shortTaps=0,longHolds=0,pulses=0,invalidEdges=0,cancellations=0;
 Decision decision=none;
 void cancel(){
    if(pending){++cancellations;decision=interrupted;}
    armed=down=pending=false;pressed=0;
 }
 bool poll(bool held,bool edge,XrTime changed,bool permitted){
    if(!permitted){cancel();return false;}
    if(!armed){
        if(!held){armed=true;down=false;}
        return false;
    }
    if(held&&!down){
        pending=edge&&changed>0;pressed=changed;heldSamples=1;duration=0;
        decision=pending?press:invalid;
        if(!pending)++invalidEdges;
    }else if(held&&pending){
        if(edge||changed!=pressed){++invalidEdges;decision=invalid;pending=false;}
        else ++heldSamples;
    }
    bool fire=false;
    if(!held&&down){
        if(pending){
            duration=changed-pressed;
            if(!edge||duration<=0){++invalidEdges;decision=invalid;}
            else if(duration>350000000LL){++longHolds;decision=longHold;}
            else if(heldSamples<2){++pulses;decision=pulse;}
            else{++shortTaps;decision=qualified;fire=true;}
        }
        pending=false;
    }
    down=held;
    return fire;
 }
};
// A wand press selects a region once. Sliding out of the center on
// the right steers the camera, never changing a latched tool selection.
struct Trackpads {
    enum Region { idle, center, axis, west, east, north, ignored };
    Region left=idle,right=idle;
    static Region classify(XrVector2f v,bool wand){
        if(!std::isfinite(v.x)||!std::isfinite(v.y))return ignored;
        if(std::abs(v.x)<.28f && std::abs(v.y)<.28f)return center;
        if(std::abs(v.x)>=.5f && std::abs(v.x)>std::abs(v.y))return v.x<0?west:east;
        if(wand && v.y>=.5f && v.y>std::abs(v.x))return north;
        return ignored;
    }
    void apply(Values& v){
        auto held=[&](Key k){return (v.mask&(1u<<k)) && v.buttons[k];};
        auto set=[&](Key k){
            v.mask|=1u<<k;
            v.buttons[k]=true;
        };
        const bool wand=(v.mask&(1u<<aimPad))!=0;
        if(v.mask&(1u<<walkPad)){
            v.sticks[0]=v.wandAxes[0];
            auto& pos=v.sticks[0];
            if(!held(leftPress))left=idle;
            else if(left==idle)left=classify(pos,true)==center?center:axis;
            if(left==center)set(run);
            if(left!=axis)pos={};
        }else left=idle;
        if(wand)v.sticks[1]=v.wandAxes[1];
        if(!held(padClick))right=idle;
        else if(!wand && !(v.mask&(1u<<toolPad)))right=ignored;
        else if(right==idle)right=classify(wand?v.sticks[1]:v.pad,wand);
        if(wand){
            if(right==center){
                set(otherThumb);
                if(left==center||classify(v.sticks[1],true)==center)v.sticks[1]={};
            }
            else v.sticks[1]={};
            if(right==north)set(bag);
        }
        if(right==west||right==east){
            Key k=right==west?previous:next;
            v.mask|=1u<<k;
            v.analog[k]=1;
        }
    }
};

struct Output {
    Trackpads pads{};
    unsigned inhibited=0;
 bool neutralSeen=false,grip[2]{};
 Tap menuTap{};
 unsigned last=0;
 unsigned context=0;
 void clear(){
    pads={};inhibited=0;neutralSeen=false;grip[0]=grip[1]=false;last=0;menuTap.cancel();
 }
 bool poll(Values x,linkpad::Pad& p,unsigned generation=0,bool permitMenu=true){
    p={};
    // Disconnect invalidates the channel. Individual controls release
    // independently and rearm after one neutral reading.
    for(unsigned i=0;i<2;++i){
        const auto v=x.sticks[i];
        if(!std::isfinite(v.x)||!std::isfinite(v.y))x.mask&=~(1u<<i);
    }
    for(unsigned n=tool;n<=next;++n)if(!std::isfinite(x.analog[n]))x.mask&=~(1u<<n);
    if(!(x.mask&((1u<<(menu+1))-1))){clear();return false;}
    // A missing click position cannot authorize a held pad click on recovery.
    if(!(x.mask&(1u<<walkPad)))x.mask&=~(1u<<leftPress);
    if(!(x.mask&((1u<<aimPad)|(1u<<toolPad))))x.mask&=~(1u<<padClick);
    if(neutralSeen)inhibited|=x.mask&~last;
    last=x.mask;
    inhibited&=last;
    for(unsigned n=0;n<count;++n){
        if(!(inhibited&(1u<<n)))continue;
        bool quiet=!x.buttons[n] && x.analog[n]<=.08f;
        if(n<2)quiet=std::abs(x.sticks[n].x)<.18f && std::abs(x.sticks[n].y)<.18f;
        if(quiet)inhibited&=~(1u<<n);
        else x.mask&=~(1u<<n);
    }
    if(!(x.mask&(1u<<menu)))menuTap.cancel();
    for(unsigned n=0;n<2;++n)if(!(x.mask&(1u<<n)))x.sticks[n]={};
    pads.apply(x);
    linkpad::Pad q{};
    q.sThumbLX=stick(x.sticks[0].x);q.sThumbLY=stick(x.sticks[0].y);
    q.sThumbRX=stick(x.sticks[1].x);q.sThumbRY=stick(x.sticks[1].y);
    auto active=[&](Key key){return (x.mask&(1u<<key))!=0;};
    auto held=[&](Key key){return active(key)&&x.buttons[key];};
    if(held(confirm))q.wButtons|=linkpad::accept;
    if(held(back))q.wButtons|=linkpad::cancel;
    if(held(interact))q.wButtons|=linkpad::primary;
    if(held(bag))q.wButtons|=linkpad::pack;
    if(held(run))q.wButtons|=linkpad::ls;
    if(held(otherThumb))q.wButtons|=linkpad::rs;
    if(active(tool))q.bRightTrigger=trigger(x.analog[tool]);
    if(active(use))q.bLeftTrigger=trigger(x.analog[use]);
    for(unsigned i=0;i<2;++i){
        auto k=i?next:previous;
        grip[i]=active(k)&&x.analog[k]>=(grip[i]?.55f:.85f);
        if(grip[i])q.wButtons|=i?linkpad::next:linkpad::prev;
    }
    bool now=held(menu);
    if(!neutralSeen){
        neutralSeen=linkpad::neutral(q)&&!now;context=generation;
        if(neutralSeen)menuTap.poll(false,false,0,permitMenu&&active(menu));
        return false;
    }
    const bool sameContext=context==generation;
    if(!sameContext){menuTap.cancel();context=generation;}
    // R3 supplies only the stock thumb level for the game recenter chord.
    const bool isolated=!q.wButtons&&q.bLeftTrigger<=30&&q.bRightTrigger<=30;
    if(menuTap.poll(now,x.edge[menu],x.changed[menu],
                    permitMenu&&sameContext&&active(menu)&&isolated))
        q.wButtons|=linkpad::pause;
    p=q;return true;
 }
};
#define INPUT_CALLS(X) X(StringToPath) X(CreateActionSet) X(CreateAction) X(SuggestInteractionProfileBindings) \
 X(AttachSessionActionSets) X(SyncActions) X(GetActionStateVector2f) X(GetActionStateBoolean) \
 X(GetActionStateFloat) X(DestroyActionSet)
struct Driver {
#define ENTRY(name) PFN_xr##name name{};
 INPUT_CALLS(ENTRY)
#undef ENTRY
 PFN_xrGetCurrentInteractionProfile profile{};
 PFN_xrPathToString text{};
 PFN_xrEnumerateBoundSourcesForAction bound{};
 PFN_xrGetInputSourceLocalizedName label{};
 XrInstance instance{};
 XrSession session{};
 XrActionSet set{};
 XrAction handles[count]{};
 Output output{};
 unsigned suggested=0,syncs=0,valid=0,failures=0,reads=0,changes=0,labels=0;
 struct Edge {unsigned sync,mask,rawButtons;WORD buttons;bool options;};
 struct MenuEvent {unsigned sync,decision,held;long long durationNs;};
 MenuEvent menuEvents[256]{};
 unsigned menuCount=0,menuDropped=0,menuSourceCount=0;
 XrPath menuSource=0;
 sense::Gesture physical{};
 bool missingMenu=false,sonyRight=false,xboxLabels=false;
 unsigned physicalFrames=0;
 Edge edges[512]{};
 unsigned edgeCount=0,dropped=0,mask=0,rawButtons=0,activeUnion=0,activeIntersection=0;
 WORD buttons=0;
 bool optionLevel=false,rangeSeen=false;
 int minimum[8]{},maximum[8]{};
 XrTime optionPressed=0;
 unsigned optionPresses=0,optionReleases=0,optionShort=0,optionLong=0;
 long long optionMaxMs=0;
 bool attached=false,dirty=true;
 unsigned leftProfile=0,rightProfile=0;
 FILE* log=nullptr;
 template<class T>bool load(PFN_xrGetInstanceProcAddr get,const char* id,T& p){
    PFN_xrVoidFunction fn{};
    if(get(instance,id,&fn)!=XR_SUCCESS||!fn)return false;
    p=reinterpret_cast<T>(fn);return true;
 }
 bool suggest(const Profile& layout){
    char name[128];
    snprintf(name,sizeof(name),"/interaction_profiles/%s",layout.name);
    XrInteractionProfileSuggestedBinding s{};
    s.type=XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING;
    if(StringToPath(instance,name,&s.interactionProfile)!=XR_SUCCESS)return false;
    XrActionSuggestedBinding paths[count]{};
    for(unsigned n=0;n<count;++n){
        const auto input=component(layout.layout,Key(n));
        if(!input.path)continue;
        if(!handles[n])return false;
        char path[128];
        snprintf(path,sizeof(path),"/user/hand/%s/input/%s",input.right?"right":"left",input.path);
        auto& item=paths[s.countSuggestedBindings++];
        item.action=handles[n];
        if(StringToPath(instance,path,&item.binding)!=XR_SUCCESS)return false;
    }
    s.suggestedBindings=paths;
    const auto status=SuggestInteractionProfileBindings(instance,&s);
    if(log)fprintf(log,"xr-actions suggested %s status=%d\n",name,int(status));
    return status==XR_SUCCESS;
 }

 bool start(PFN_xrGetInstanceProcAddr get,XrInstance i,XrSession s,FILE* file,unsigned enabled=0){
    if(!get||!i||!s||set)return false;
    instance=i;session=s;log=file;
#define RESOLVE(name) if(!load(get,"xr" #name,name))return false;
    INPUT_CALLS(RESOLVE)
#undef RESOLVE
    load(get,"xrGetCurrentInteractionProfile",profile);
    load(get,"xrPathToString",text);
    load(get,"xrEnumerateBoundSourcesForAction",bound);
    load(get,"xrGetInputSourceLocalizedName",label);
    XrActionSetCreateInfo a{};a.type=XR_TYPE_ACTION_SET_CREATE_INFO;
    strcpy(a.actionSetName,"gameplay");strcpy(a.localizedActionSetName,"Eidolon");
    if(CreateActionSet(i,&a,&set)!=XR_SUCCESS)return false;
    for(unsigned n=0;n<count;++n){
        XrActionCreateInfo desc{};desc.type=XR_TYPE_ACTION_CREATE_INFO;
        desc.actionType=actions[n].type;
        strcpy(desc.actionName,actions[n].id);strcpy(desc.localizedActionName,actions[n].description);
        const auto result=CreateAction(set,&desc,&handles[n]);
        if(result!=XR_SUCCESS){
            handles[n]=XR_NULL_HANDLE;
            if(log)fprintf(log,"xr-actions create %s status=%d\n",actions[n].id,int(result));
            // Reject layouts requiring this action before submission. All other
            // layouts are still suggested as a complete set.
            if(result==XR_ERROR_INSTANCE_LOST||result==XR_ERROR_SESSION_LOST)return false;
        }
    }
    for(unsigned n=0;n<profileCount;++n){
        if(profiles[n].extension && !(enabled&(1u<<n)))continue;
        if(suggest(profiles[n]))suggested|=1u<<n;
    }
    if(!suggested)return false;
    if(log)fprintf(log,"xr-actions extension_profiles=%x accepted_profiles=%x\n",enabled,suggested);
    XrSessionActionSetsAttachInfo info{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO,nullptr,1,&set};
    attached=AttachSessionActionSets(s,&info)==XR_SUCCESS;
    return attached;
 }
 void describeMenu(){
    XrBoundSourcesForActionEnumerateInfo e{XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO,nullptr,handles[menu]};
    XrPath sources[8]{};uint32_t used=0;
    const auto status=bound&&handles[menu]?bound(session,&e,8,&used,sources):XR_ERROR_FUNCTION_UNSUPPORTED;
    missingMenu=status==XR_SUCCESS&&!used;
    if(status!=XR_SUCCESS)used=0;
    const XrPath source=used==1?sources[0]:0;
    if(menuSource!=source)output.menuTap.cancel();
    menuSource=source;menuSourceCount=used;
    if(log&&changes<=16)fprintf(log,"xr-actions menu sync=%u query=%d bound_sources=%u single=%d\n",
        syncs,int(status),used,int(source!=0));
 }
 void recordMenu(){
    auto& tap=output.menuTap;
    if(tap.decision==Tap::none)return;
    if(menuCount<_countof(menuEvents))menuEvents[menuCount++]={syncs,unsigned(tap.decision),tap.heldSamples,tap.duration};
    else ++menuDropped;
    tap.decision=Tap::none;
 }
 void describe(){
    dirty=false;++changes;describeMenu();
    // Confirm a physical Sony source independently of the emulated profile.
    XrBoundSourcesForActionEnumerateInfo info{XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO,nullptr,handles[confirm]};
    XrPath cross{};uint32_t used=0,bytes=0;
    char path[XR_MAX_PATH_LENGTH]{};
    sonyRight=handles[confirm]&&bound&&text&&bound(session,&info,1,&used,&cross)==XR_SUCCESS&&used==1&&
        text(instance,cross,sizeof(path),&bytes,path)==XR_SUCCESS&&
        !strcmp(path,"/user/hand/right/input/cross/click");
    physical.cancel();
    // Resolve only on binding or focus transitions. Keep a stable family
    // index, avoiding localized source strings in player diagnostics.
    auto currentProfile=[&](const char* side){
        XrPath hand{};
        XrInteractionProfileState state{};
        state.type=XR_TYPE_INTERACTION_PROFILE_STATE;
        if(!profile||!text||StringToPath(instance,side,&hand)!=XR_SUCCESS ||
           profile(session,hand,&state)!=XR_SUCCESS || !state.interactionProfile ||
           text(instance,state.interactionProfile,sizeof(path),&bytes,path)!=XR_SUCCESS)return profileCount;
        if(log&&changes<=8)fprintf(log,"xr-actions active %s %s\n",side,path);
        constexpr char prefix[]="/interaction_profiles/";
        if(!strncmp(path,prefix,sizeof(prefix)-1)){
            for(unsigned n=0;n<profileCount;++n)if(!strcmp(path+sizeof(prefix)-1,profiles[n].name))return n;
        }
        return profileCount;
    };
    leftProfile=currentProfile("/user/hand/left");
    rightProfile=currentProfile("/user/hand/right");
    xboxLabels=leftProfile==rightProfile && rightProfile<profileCount && profiles[rightProfile].layout==Layout::frame;
    if(!log||changes>8)return;
    if(bound&&label)for(unsigned n=0;n<count;++n){
        if(!handles[n])continue;
        XrBoundSourcesForActionEnumerateInfo e{XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO,nullptr,handles[n]};
        XrPath sources[8]{};uint32_t used=0;
        const auto status=bound(session,&e,8,&used,sources);
        if(status!=XR_SUCCESS||!used||used>8){
            fprintf(log,"xr-actions unbound %s status=%d count=%u\n",actions[n].id,int(status),used);
            continue;
        }
        for(unsigned j=0;j<used;++j){
            XrInputSourceLocalizedNameGetInfo info{XR_TYPE_INPUT_SOURCE_LOCALIZED_NAME_GET_INFO,nullptr,sources[j],
                XR_INPUT_SOURCE_LOCALIZED_NAME_USER_PATH_BIT|XR_INPUT_SOURCE_LOCALIZED_NAME_COMPONENT_BIT};
            char name[256]{};uint32_t bytes=0;
            char path[XR_MAX_PATH_LENGTH]{};uint32_t pathBytes=0;
            if(text&&text(instance,sources[j],sizeof(path),&pathBytes,path)==XR_SUCCESS &&
               (!strncmp(path,"/user/hand/left/input/",22)||!strncmp(path,"/user/hand/right/input/",23))){
                fprintf(log,"xr-actions source %s %s\n",actions[n].id,path);
            }
            if(label(session,&info,sizeof(name),&bytes,name)==XR_SUCCESS){
                ++labels;
                for(auto& c:name)if(c>0&&c<32)c=' ';
                fprintf(log,"xr-actions binding %s %s\n",actions[n].id,name);
            }
        }
    }
 }
 void cancel(){physical.cancel();output.clear();recordMenu();optionPressed=0;}
 void observe(const Values& x,const linkpad::Pad& p){
    activeUnion|=x.mask;
    activeIntersection=rangeSeen?activeIntersection&x.mask:x.mask;
    auto safeAxis=[](float v){return std::isfinite(v)?int(stick(v)):0;};
    auto safeAnalog=[](float v){return std::isfinite(v)?int(trigger(v)):0;};
    int values[]={safeAxis(x.sticks[0].x),safeAxis(x.sticks[0].y),safeAxis(x.sticks[1].x),safeAxis(x.sticks[1].y),
                  safeAnalog(x.analog[use]),safeAnalog(x.analog[tool]),safeAnalog(x.analog[previous]),safeAnalog(x.analog[next])};
    for(unsigned i=0;i<8;++i){
        minimum[i]=rangeSeen?std::min(minimum[i],values[i]):values[i];
        maximum[i]=rangeSeen?std::max(maximum[i],values[i]):values[i];
    }
    rangeSeen=true;
    bool option=(x.mask&(1u<<menu))&&x.buttons[menu];
    if(option!=optionLevel&&x.edge[menu]){
        if(option){++optionPresses;optionPressed=x.changed[menu];}
        else{
            ++optionReleases;
            if(optionPressed>0&&x.changed[menu]>optionPressed){
                long long ms=(x.changed[menu]-optionPressed)/1000000LL;
                optionMaxMs=std::max(optionMaxMs,ms);
                if(ms<350)++optionShort;else ++optionLong;
            }
            optionPressed=0;
        }
    }
    unsigned levels=0;
    for(unsigned i=0;i<count;++i)if((x.mask&(1u<<i))&&x.buttons[i])levels|=1u<<i;
    if(x.mask!=mask||levels!=rawButtons||p.wButtons!=buttons||option!=optionLevel){
        if(edgeCount<_countof(edges))edges[edgeCount++]={syncs,x.mask,levels,p.wButtons,option};
        else ++dropped;
        mask=x.mask;rawButtons=levels;buttons=p.wButtons;optionLevel=option;
    }
 }
 bool sample(bool usable,linkpad::Pad& p,unsigned generation=0,bool permitMenu=true){
    p={};
    if(!usable||!attached){cancel();return false;}
    XrActiveActionSet active{set,XR_NULL_PATH};
    XrActionsSyncInfo info{XR_TYPE_ACTIONS_SYNC_INFO,nullptr,1,&active};
    ++syncs;
    const auto syncResult=SyncActions(session,&info);
    if(syncResult!=XR_SUCCESS){
        if(log&&failures<8)fprintf(log,"xr-actions sync=%u status=%d\n",syncs,int(syncResult));
        ++failures;cancel();return false;
    }
    if(dirty)describe();
    Values x{};
    bool menuError=false;
    // Skip the pad-specific state calls where neither pad layout was accepted.
    const unsigned limit=(suggested&padProfiles)?count:menu+1;
    for(unsigned n=0;n<limit;++n){
        if(!handles[n])continue;
        XrActionStateGetInfo q{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,handles[n],XR_NULL_PATH};
        XrResult r;bool live=false;
        ++reads;
        if(actions[n].type==XR_ACTION_TYPE_VECTOR2F_INPUT){
            XrActionStateVector2f a{};a.type=XR_TYPE_ACTION_STATE_VECTOR2F;
            r=GetActionStateVector2f(session,&q,&a);live=a.isActive;
            if(live){
                auto v=a.currentState;
                if(!std::isfinite(v.x)||!std::isfinite(v.y))live=false;
                else if(n==toolPad)x.pad=v;
                else if(n==walkPad||n==aimPad)x.wandAxes[n-walkPad]=v;
                else x.sticks[n]=v;
            }
        }else if(actions[n].type==XR_ACTION_TYPE_FLOAT_INPUT){
            XrActionStateFloat a{};a.type=XR_TYPE_ACTION_STATE_FLOAT;
            r=GetActionStateFloat(session,&q,&a);live=a.isActive;
            if(live && std::isfinite(a.currentState))x.analog[n]=a.currentState;
            else live=false;
        }else{
            XrActionStateBoolean a{};a.type=XR_TYPE_ACTION_STATE_BOOLEAN;
            r=GetActionStateBoolean(session,&q,&a);live=a.isActive;
            if(live)x.buttons[n]=a.currentState;
            x.edge[n]=a.changedSinceLastSync;x.changed[n]=a.lastChangeTime;
        }
        if(r!=XR_SUCCESS){
            if(log&&failures<8)fprintf(log,"xr-actions read %s status=%d\n",actions[n].id,int(r));
            ++failures;
            if(r==XR_ERROR_INSTANCE_LOST || r==XR_ERROR_SESSION_LOST || r==XR_SESSION_LOSS_PENDING ||
               r==XR_SESSION_NOT_FOCUSED || r==XR_ERROR_ACTIONSET_NOT_ATTACHED){
                cancel();
                return false;
            }
            if(n==menu)menuError=true;
            continue;
        }
        if(live)x.mask|=1u<<n;
    }
    // A live binding edit may leave the emulated interaction profile unchanged.
    if((x.mask^mask)&(1u<<menu)){
        if(mask)describe();
        else if(!menuSource)describeMenu();
    }
    if(menuError){missingMenu=false;menuSource=0;dirty=true;}
    const bool sameContext=output.context==generation;
    auto ok=output.poll(x,p,generation,permitMenu&&menuSource!=0);if(ok)++valid;
    // OpenXR owns any available menu binding. Raw Input never drives axes or other buttons.
    if(!menuError&&sense::requested()&&sonyRight&&missingMenu&&x.mask==((1u<<menu)-1)){
        ++physicalFrames;
        bool allowed=ok&&sameContext&&permitMenu&&!p.wButtons&&p.bLeftTrigger<=30&&p.bRightTrigger<=30;
        if(physical.poll(sense::reports.read(),GetTickCount(),allowed))p.wButtons|=linkpad::pause;
    }else physical.cancel();
    recordMenu();
    observe(x,p);
    return ok;
 }
 void stop(){
    if(log)fprintf(log,"xr-actions attached=%u suggested=%u sync=%u reads=%u valid=%u failed=%u labels=%u\n",
        unsigned(attached),suggested,syncs,reads,valid,failures,labels);
    if(log){
        fprintf(log,"xr-actions availability union=%x intersection=%x\n",activeUnion,activeIntersection);
        fprintf(log,"xr-actions axes lx=%d,%d ly=%d,%d rx=%d,%d ry=%d,%d lt=%d,%d rt=%d,%d lgrip=%d,%d rgrip=%d,%d\n",
            minimum[0],maximum[0],minimum[1],maximum[1],minimum[2],maximum[2],minimum[3],maximum[3],minimum[4],maximum[4],minimum[5],maximum[5],
            minimum[6],maximum[6],minimum[7],maximum[7]);
        fprintf(log,"xr-actions physical frames=%u taps=%u holds=%u cancelled=%u last_ms=%lu\n",
            physicalFrames,physical.taps,physical.holds,physical.cancelled,physical.lastDuration);
        auto& tap=output.menuTap;
        fprintf(log,"xr-actions options down=%u up=%u short=%u long=%u max_ms=%lld qualified=%u long_qualified=%u ambiguous_pulse=%u invalid=%u cancelled=%u\n",
            optionPresses,optionReleases,optionShort,optionLong,optionMaxMs,
            tap.shortTaps,tap.longHolds,tap.pulses,tap.invalidEdges,tap.cancellations);
        fprintf(log,"xr-actions menu events=%u overflow=%u source_count=%u\n",menuCount,menuDropped,menuSourceCount);
        // Decisions: 1 press, 2 qualified, 3 long, 4 ambiguous pulse, 5 invalid, 6 interrupted.
        for(unsigned n=0;n<menuCount;++n)fprintf(log,"xr-actions menu event sync=%u decision=%u held=%u duration_ns=%lld\n",
            menuEvents[n].sync,menuEvents[n].decision,menuEvents[n].held,menuEvents[n].durationNs);
        fprintf(log,"xr-actions edges=%u overflow=%u\n",edgeCount,dropped);
        for(unsigned n=0;n<edgeCount;++n)fprintf(log,"xr-actions edge sync=%u mask=%x raw=%x buttons=%u options=%d\n",
            edges[n].sync,edges[n].mask,edges[n].rawButtons,unsigned(edges[n].buttons),int(edges[n].options));
    }
    if(set&&DestroyActionSet)DestroyActionSet(set);
    *this={};
 }
};
#undef INPUT_CALLS
}
