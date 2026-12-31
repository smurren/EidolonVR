#pragma once
#include "input-model.h"
#include "motion-choice.h"
#include "prompt-art.h"

namespace linkpad {
// Each verified family retains the device-handle and report checks in
// Ownership. An unplugged or noisy peer must not invalidate another family.
struct SonySource {
    Ownership devices{};
    Channel samples{};
    void remove(uintptr_t id,DWORD now){devices.remove(id,samples,now);}
    void clear(DWORD now){devices={};samples.send({},false,now);}
    bool feed(PadType family,uintptr_t id,const BYTE* bytes,unsigned size,DWORD now,Pad& p){
        if(!decode(family,bytes,size,p)){remove(id,now);return false;}
        devices.acceptReport(id,p,now,samples);
        return true;
    }
};
inline SonySource ds4,ds5;
}

namespace splitpad {
// Single consumer on WinDrv's game thread. Only this packet reaches UE3.
// The accepted neutral, stale-report, epoch and pause rules still apply.
struct Automatic : Choice {
    enum Source : unsigned { dualshock,dualsense,xbox,hands,total };
    Source active=total;
    Gate inputs[total]{};
    std::atomic<bool> crossBinding{false},frameLayout{false};

    prompts::Style artwork() const {
        using S=prompts::Style;
        switch(active){
        case dualshock:return S::dualshock4;
        case dualsense:return S::dualsense;
        case xbox:return S::xbox;
        case hands:
            if(crossBinding.load())return S::sense;
            return frameLayout.load()?S::xbox:S::authored;
        default:return S::authored;
        }
    }

    Result poll(linkpad::Snapshot stock,MotionSnapshot motion,bool eligible,DWORD now,unsigned context){
        linkpad::Snapshot samples[]={linkpad::ds4.samples.read(),linkpad::ds5.samples.read(),stock,motion.input};
        static_assert(_countof(samples)==total);
        bool ready[total]{},cancel=false;
        for(unsigned i=0;i<total;i++){
            auto& g=inputs[i];
            auto& s=samples[i];
            // A producer can publish between taking the WinDrv clock and reading the channel.
            if(s.tick-now<=16)s.tick=now;
            const bool changed=g.live&&g.epoch!=s.epoch;
            ready[i]=g.update(s,eligible,now);
            if(i==active&&(!ready[i]||changed))cancel=true;
        }
        if(motion.pauseSequence&&motion.pauseSequence!=consumedPause){
            consumedPause=motion.pauseSequence;
            if(ready[hands]&&inputs[hands].armed&&now-motion.pauseTick<=100&&motion.pauseContext==context)
                samples[hands].pad.wButtons|=linkpad::pause;
        }
        const auto old=active;
        if(cancel){active=total;++cancelled;}
        else if(active==total||linkpad::neutral(previous)||linkpad::neutral(samples[active].pad)){
            // Prefer a verified direct report over a simultaneous translated
            // XInput packet. No device claims a slot just by being connected.
            for(unsigned i=0;i<total;i++){
                if(ready[i]&&inputs[i].armed&&linkpad::deliberate(samples[i].pad)){
                    active=Source(i);
                    break;
                }
            }
        }
        linkpad::Pad out{};
        if(active!=total&&inputs[active].armed)out=samples[active].pad;
        if(!linkpad::neutral(out)){
            // An overlapping press (including a duplicate translated pad)
            // must release before it can claim control.
            for(unsigned i=0;i<total;i++)if(i!=active&&!linkpad::neutral(samples[i].pad))inputs[i].armed=false;
        }
        owner=active==total?Owner::none:active==hands?Owner::motion:Owner::conventional;
        if(old!=active){
            cancel=true;++switches;published.store(owner);
            if(owner==Owner::conventional)++conventionalClaims;
            if(owner==Owner::motion)++motionClaims;
        }
        conventionalBusy.store(owner==Owner::conventional&&!linkpad::neutral(out));
        if(owner==Owner::motion&&(out.wButtons&linkpad::pause))++pauses;
        if(memcmp(&previous,&out,sizeof(out))){++packet;previous=out;}
        return {{packet,out},cancel,owner};
    }
};
inline Automatic choice;
}
