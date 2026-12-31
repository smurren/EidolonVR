#pragma once
#include <algorithm>
#include "optics.h"
#include "residual.h"
#include "pose-link.h"

// One pinned UE3 build. Interpose only the original GameViewport stereo calls.
// All offsets are from the scene view, except for the renderer's TArray below.
namespace stereoVisibility {
inline uintptr_t image=0;
inline std::atomic<unsigned> projections{},invalid{},independent{},unsafeState{};

struct Args { uintptr_t before[15]; const float* view; const float* projection; uintptr_t after[15]; };
static_assert(sizeof(Args)==128);
using SceneView=void* (__thiscall*)(void*,Args);

// Only the pinned NMD camera can authorize departure from the title lens.
// Read it on the POV thread, once for the pair. Never infer zoom from input.
inline std::atomic<float> approved[8]{};
inline float previous=85;
inline bool binocular(float x,float y,float& power){
    static unsigned knownPC=0,knownCamera=0;
    static float held=85;
    const unsigned pc=rain::word(rain::pawnNow+0x1ec),camera=rain::word(pc+0x354);
    if(!pc || !camera)return false;
    if(pc!=knownPC || camera!=knownCamera){
        if(!rain::kind(pc,"NMDPlayerController") ||
           !rain::field(pc,"NMDPlayerController","usingNocs",0x6a8,0x20) ||
           !rain::field(pc,"NMDPlayerController","dFOV",0x728) ||
           !rain::field(pc,"NMDPlayerController","nocFOV",0x72c) ||
           !rain::field(pc,"PlayerController","PlayerCamera",0x354) ||
           !rain::field(camera,"Camera","LockedFOV",0x1e0))return false;
        knownPC=pc;knownCamera=camera;previous=held=85;
    }
    const auto flags=rain::word(pc+0x6a8);
    const bool active=flags&0x20;
    unsigned goal[2]{};
    float fov{};
    if(!(flags&2048) || !rain::get(pc+0x728,goal,sizeof(goal)) ||
       !rain::get(camera+0x1e0,&fov,4) || !(fov>=1.999f && fov<=85))return false;
    if(active){
        if(goal[0]!=goal[1] || goal[1]<2 || goal[1]>44)return false;
    }else if(goal[0]!=85 || previous>=85 || fov+.001f<previous)return false;
    const float fx=1/tanf(fov*.00872664626f);
    if(!optics::closeTo(x,fx) || !optics::closeTo(y,fx*extent::packed/extent::rows))return false;
    // Return to 1x on release. The stock artwork still fades for about
    // a quarter second. Open the field stop with UE's own FOV recovery
    // so the fading corners never jump back onto the small menu panel.
    previous=fov;
    const auto& axes=optics::plan.axes;
    const bool parallel=axes[0][2].z>.999999f && axes[1][2].z>.999999f &&
                        axes[0][0].x>.999999f && axes[1][0].x>.999999f;
    // A canted pair would need a separate optical relay. Preserve an
    // ordinary stereo image on profiles outside this experiment.
    power=active && parallel?1+.6f*logf(x/optics::stock[0].fx):1;
    if(active)held=fov;
    if(parallel && held<85)
        optics::aperture=1+3*std::clamp((fov-held)/(85-held),0.f,1.f);
    return power>=1 && power<3.4f;
}

// Consume the builder's eye token exactly once. Preserve UE depth, clip W and
// viewport. The normal constructor owns all inversion, frusta and history.
inline void* __fastcall construct(void* self,void*,Args args) {
    const auto original=reinterpret_cast<SceneView>(image+0xa3bf10);
    const unsigned eye=optics::pendingEye;
    optics::pendingEye=2;
    if(eye>=2)return original(self,args);
    const auto* v=args.view;
    const auto* p=args.projection;
    using optics::closeTo;
    const auto& stock=optics::stock[eye];
    bool valid=p&&v&&
               closeTo(p[8],0)&&closeTo(p[9],0)&&closeTo(p[11],1)&&closeTo(p[15],0);
    for(int a=0;valid&&a<3;a++)for(int b=a;b<3;b++)
        valid=valid&&closeTo(v[a]*v[b]+v[a+4]*v[b+4]+v[a+8]*v[b+8],float(a==b),.0001f);
    static thread_local float leftX=0,leftY=0;
    if(!eye){
        optics::viewPower=1;
        optics::aperture=0;
        leftX=leftY=0;
        if(valid && !(closeTo(p[0],stock.fx)&&closeTo(p[5],stock.fy)))
            valid=controls::stockLocation && !controls::expected && optics::roomTracking &&
                  binocular(p[0],p[5],optics::viewPower);
        else if(valid)previous=85;
        if(valid){leftX=p[0];leftY=p[5];}
    }else valid=valid && leftX==p[0] && leftY==p[5];
    if(!valid){
        ++invalid;
        return original(self,args); // receiver also checks the final lens
    }
    const auto power=optics::viewPower;
    if(eye && power>1){
        static unsigned next=0;
        approved[next++%8].store(power,std::memory_order_release);
    }
    const auto t=optics::telescope(optics::plan.target[eye],power);
    alignas(16) float view[16];
    if(power>1){
        // Optical relay. Counter the extra stereo disparity from the focal
        // gain. Leave the physical midpoint, lean, rotations and XR poses alone.
        std::memcpy(view,v,sizeof(view));
        const auto delta=optics::plan.eyeMetres[eye]*(optics::unitsPerMetre*(1-1/power));
        for(int j=0;j<3;j++){
            const float shift=delta.dot(optics::plan.axes[eye][j]);
            view[12+j]+=shift;
            precision::local[j]+=shift;
        }
        args.view=view;
    }
    alignas(16) float lens[16];
    std::memcpy(lens,p,sizeof(lens));
    lens[0]=t.fx; lens[5]=t.fy; lens[8]=t.ox; lens[9]=t.oy;
    args.projection=lens;
    ++projections;
    auto result=original(self,args);
    precision::adjust(self);
    return result;
}

template<typename T> inline T read(uintptr_t ptr){
    T value;std::memcpy(&value,reinterpret_cast<const void*>(ptr),sizeof(value));return value;
}
inline optics::Lens projection(uintptr_t view){
    return {read<float>(view+0xa0),read<float>(view+0xb4),read<float>(view+0xc0),read<float>(view+0xc4)};
}
struct Pair {
    uintptr_t left,right;
    bool contains(uintptr_t v) const {return v&&(v==left||v==right);}
};
inline thread_local Pair active{};
// Only the octree, primitive loop and relevance mirroring predicates call this.
// All other RealD functions, including the paired view builder, stay active.
inline int __cdecl shared(){
    if(active.left)return 0;
    return reinterpret_cast<int(__cdecl*)()>(image+0x406260)();
}
inline Pair identify(uintptr_t renderer){
    optics::renderPower=1;
    if(read<unsigned>(renderer+0x5c)!=2||!optics::enabled.load()||!optics::calibrated.load())return {};
    const uintptr_t left=read<uintptr_t>(renderer+0x58);
    const uintptr_t right=left+0x1110;
    if(!left)return {};
    const auto l=projection(left),r=projection(right);
    if(!optics::match(l,optics::plan.target[0])||!optics::match(r,optics::plan.target[1])){
        // No render-thread lock. Check both exact lens scales from a
        // validated pair. The existing pose link then verifies its actual
        // shader matrices against the corresponding game camera.
        for(auto& slot:approved){
            const float k=slot.load(std::memory_order_acquire);
            if(k>1 && k<3.4f && l.fx==optics::plan.target[0].fx*k &&
                              r.fx==optics::plan.target[1].fx*k &&
                              optics::match(l,optics::telescope(optics::plan.target[0],k)) &&
                              optics::match(r,optics::telescope(optics::plan.target[1],k))){
                optics::renderPower=k;break;
            }
        }
        if(optics::renderPower==1)return {};
    }
    const auto a=read<uintptr_t>(left+4), b=read<uintptr_t>(right+4);
    if(!a||!b||a==b){
        ++unsafeState;
        // A shared query slot cannot support two independent histories.
        // Keep the independent frusta, conservatively bypass temporal occlusion
        // on these transient view copies. Treat this as a qualification error.
        for(auto v:{left,right})*reinterpret_cast<unsigned*>(v+0xfb8)|=0x30;
    }
    ++independent;
    return {left,right};
}
inline void __fastcall traverse(uintptr_t renderer,void*){
    const Pair outer=active;
    active=identify(renderer);
    reinterpret_cast<void(__thiscall*)(uintptr_t)>(image+0xa3fdc0)(renderer);
    active=outer;
}
inline bool canGroup(uintptr_t view){
    return active.contains(view)&&read<unsigned>(view+0x10fc)==8&&read<unsigned>(view+0x10d4)==1;
}
}
