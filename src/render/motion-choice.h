#pragma once
#include "input-model.h"

namespace splitpad {
inline bool enabled(){
    static const bool value=[](){
        wchar_t opt[4]{};
        return GetEnvironmentVariableW(L"EIDOLONVR_MOTION_TRIAL",opt,4)==1 && opt[0]==L'1';
    }();
    return value;
}

// Preserve one release-triggered pause across a worker/game deadline mismatch.
// The game consumes its sequence at most once. Cancellation drops the event.
struct MotionSnapshot {
    linkpad::Snapshot input{};
    unsigned pauseSequence=0;
    DWORD pauseTick=0;
    unsigned pauseContext=0;
};
struct MotionChannel {
    SRWLOCK lock=SRWLOCK_INIT;
    MotionSnapshot value{};
    unsigned sequence=0;
    void send(linkpad::Pad p,bool live,DWORD now,unsigned context=0){
        AcquireSRWLockExclusive(&lock);
        if(value.input.live!=live)++value.input.epoch;
        if(!live){value.pauseSequence=0;p={};}
        else if(p.wButtons&linkpad::pause){
            value.pauseSequence=++sequence;
            value.pauseTick=now;
            value.pauseContext=context;
            p.wButtons&=~linkpad::pause;
        }
        value.input.pad=p;
        value.input.live=live;
        value.input.tick=now;
        ReleaseSRWLockExclusive(&lock);
    }
    MotionSnapshot read(){
        AcquireSRWLockShared(&lock);
        const auto s=value;
        ReleaseSRWLockShared(&lock);
        return s;
    }
};
inline MotionChannel motionChannel;

// One owner on the game thread. Both sources must be observed neutral before
// their first deliberate input. A source held during another owner's activity
// must release before taking over. The owner persists during neutral.
enum class Owner { none, conventional, motion };
struct Choice {
    struct Gate {
        bool armed=false,live=false;
        DWORD epoch=0;
        bool update(linkpad::Snapshot sample,bool eligible,DWORD now){
            const bool ready=eligible&&sample.live&&now-sample.tick<=250;
            if(!ready||!live||epoch!=sample.epoch)armed=false;
            live=ready;epoch=sample.epoch;
            if(ready&&!armed)armed=linkpad::neutral(sample.pad);
            return ready;
        }
    } gate[2]{};
    struct Result { XINPUT_STATE state{};bool cancel=false;Owner owner=Owner::none; };
    Owner owner=Owner::none;
    linkpad::Pad previous{};
    unsigned packet=0,consumedPause=0;
    std::atomic<unsigned> switches{},cancelled{},pauses{},conventionalClaims{},motionClaims{};
    std::atomic<Owner> published{Owner::none};
    std::atomic<bool> conventionalBusy{false};
    Result poll(linkpad::Snapshot conventional,MotionSnapshot motion,bool eligible,DWORD now,unsigned context){
        linkpad::Snapshot values[]={conventional,motion.input};
        bool ready[2]{},interrupted[2]{};
        for(unsigned i=0;i<2;++i){
            interrupted[i]=gate[i].live&&gate[i].epoch!=values[i].epoch;
            ready[i]=gate[i].update(values[i],eligible,now);
        }
        const auto old=owner;
        const unsigned current=old==Owner::motion?1:0;
        bool cancel=old!=Owner::none&&(!ready[current]||interrupted[current]);
        if(cancel){owner=Owner::none;++cancelled;}
        bool pulse=motion.pauseSequence&&motion.pauseSequence!=consumedPause;
        if(pulse){
            consumedPause=motion.pauseSequence;
            pulse=ready[1]&&gate[1].armed&&now-motion.pauseTick<=100&&motion.pauseContext==context;
            if(pulse)values[1].pad.wButtons|=linkpad::pause;
        }
        const bool busy=owner!=Owner::none&&!linkpad::neutral(values[current].pad);
        if(busy){
            unsigned other=1-current;
            if(ready[other]&&!linkpad::neutral(values[other].pad))gate[other].armed=false;
        }else if(!cancel){
            // A deliberate conventional action wins an idle simultaneous tie.
            for(unsigned i=0;i<2;++i)if(ready[i]&&gate[i].armed&&linkpad::deliberate(values[i].pad)){
                owner=i?Owner::motion:Owner::conventional;
                break;
            }
        }
        linkpad::Pad out{};
        if(owner!=Owner::none){
            unsigned i=owner==Owner::motion?1:0;
            if(ready[i]&&gate[i].armed)out=values[i].pad;
        }
        if(owner!=old){
            ++switches;cancel=true;published.store(owner);
            if(owner==Owner::conventional)++conventionalClaims;
            if(owner==Owner::motion)++motionClaims;
        }
        conventionalBusy.store(owner==Owner::conventional&&!linkpad::neutral(out));
        if(owner==Owner::motion && (out.wButtons&linkpad::pause))++pauses;
        if(memcmp(&previous,&out,sizeof(out))){++packet;previous=out;}
        return {{packet,out},cancel,owner};
    }
};

}
