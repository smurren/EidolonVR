#pragma once
#include "input-model.h"

namespace sense {
inline bool requested(){
    static const bool on=[]{
        wchar_t option[4]{};
        return GetEnvironmentVariableW(L"EIDOLONVR_SENSE_OPTIONS",option,4)==1&&option[0]==L'1';
    }();
    return on;
}
inline bool right(DWORD vendor,DWORD product){
    return vendor==0x054c&&product==0x0e46;
}
// Only the right controller's extended Bluetooth Options bit crosses threads.
struct Sample {
    DWORD tick=0,edge=0;
    unsigned epoch=0,changes=0;
    bool live=false,down=false;
};
struct Reports {
    SRWLOCK lock=SRWLOCK_INIT;
    Sample current{};
    uintptr_t owner=0;
    unsigned valid=0,invalid=0,downs=0,ups=0;
    void clear(uintptr_t key=0){
        AcquireSRWLockExclusive(&lock);
        if(!key||owner==key){owner=0;current.live=false;++current.epoch;}
        ReleaseSRWLockExclusive(&lock);
    }
    void feed(uintptr_t key,const BYTE* data,unsigned size,DWORD timestamp){
        if(size!=78||data[0]!=0x31||(data[1]&15)!=1){
            ++invalid;clear(key);return;
        }
        const bool down=(data[10]&2)!=0;
        AcquireSRWLockExclusive(&lock);
        ++valid;
        if(!current.live||timestamp-current.tick>100){
            owner=key;++current.epoch;current.live=true;current.down=down;current.edge=timestamp;
        }
        if(owner==key){
            current.tick=timestamp;
            if(current.down!=down){
                current.down=down;current.edge=timestamp;++current.changes;
                if(down)++downs;else ++ups;
            }
        }
        ReleaseSRWLockExclusive(&lock);
    }
    Sample read(){
        AcquireSRWLockShared(&lock);
        auto copy=current;
        ReleaseSRWLockShared(&lock);
        return copy;
    }
};
inline Reports reports;
struct Gesture {
    Sample last{};
    bool armed=false,pending=false;
    unsigned taps=0,holds=0,cancelled=0;
    DWORD lastDuration=0;
    void cancel(){
        if(pending)++cancelled;
        armed=pending=false;
    }
    bool poll(Sample s,DWORD now,bool allowed){
        const auto prior=last;
        last=s;
        if(!allowed||!s.live||now-s.tick>100){cancel();return false;}
        if(s.epoch!=prior.epoch||s.changes-prior.changes>1)cancel();
        if(!armed){armed=!s.down;return false;}
        if(s.down==prior.down)return false;
        if(s.down){pending=true;return false;}
        if(!pending)return false;
        pending=false;
        lastDuration=s.edge-prior.edge;
        if(lastDuration>350){++holds;return false;}
        if(!lastDuration||now-s.edge>100){++cancelled;return false;}
        ++taps;return true;
    }
};
}
