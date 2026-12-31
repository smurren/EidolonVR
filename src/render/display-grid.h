#pragma once
#include <algorithm>
#include <atomic>

// One writer in the XR worker. Use its predicted clock and a single measured
// lead to lock the existing desktop gate, without changing simulation time.
namespace displayGrid {
struct Sample { LONGLONG origin=0,period=0; unsigned epoch=0; };
inline SRWLOCK lock=SRWLOCK_INIT;
inline Sample published;
inline Sample read(){
    AcquireSRWLockShared(&lock);
    const auto s=published;
    ReleaseSRWLockShared(&lock);
    return s;
}
inline void write(Sample s){
    AcquireSRWLockExclusive(&lock);
    published=s;
    ReleaseSRWLockExclusive(&lock);
}
inline std::atomic<unsigned> waits{},late{},resync{},bypass{};
struct Calibration {
    LONGLONG offsets[31]{},lead=0,last=0,period=0,candidate=0;
    unsigned count=0,streak=0,epoch=1;
    void reset(){
        ++epoch;
        lead=last=period=candidate=0;
        count=streak=0;
        write({0,0,epoch});
    }
    // Compare within 1%. Do not follow isolated misses. Some runtimes
    // space targets by several nominal periods while throttling.
    static bool similar(LONGLONG a,LONGLONG b){return a>=b-b/100 && a<=b+b/100;}
    void publish(LONGLONG display,LONGLONG received,LONGLONG ns,LONGLONG hz){
        // Bound clock products and retain the pose freshness horizon.
        if(hz<=0 || hz>10000000000LL || ns<=0 || ns>100000000 ||
           received<=0 || display<=received || display-received>hz/10){
            reset();return;
        }
        const auto nominal=(ns*hz+500000000)/1000000000;
        if(!nominal){reset();return;}
        if(last && (display<=last || display-last>hz/10))reset();
        const auto delta=last?display-last:nominal;
        last=display;
        auto proposed=nominal;
        const auto stride=(delta+nominal/2)/nominal;
        if(stride>1 && similar(delta,stride*nominal))proposed=stride*nominal;
        if(!period)period=nominal;
        if(similar(proposed,period)){
            streak=0;
            period=proposed;
        }else{
            if(!streak || !similar(candidate,proposed)){candidate=proposed;streak=0;}
            if(++streak>=4){
                reset();
                period=proposed;
                last=display;
            }
        }
        if(!lead){
            offsets[count++]=display-received;
            if(count!=31)return;
            std::sort(offsets,offsets+31);
            lead=offsets[15];
        }
        write({display-lead,period,epoch});
    }
};
// Only the D3D9 thread owns the next return point. One call per successful
// Present. A late frame never waits for all the opportunities it missed.
// Bounded, append-only diagnostic of exceptional returns. No file I/O on Present.
struct Event{LONGLONG at,goal;unsigned reset,late;};
inline Event events[80000]{};
inline std::atomic<unsigned> eventCount{};
struct Gate {
    LONGLONG next=0;
    unsigned epoch=0;
    LONGLONG schedule(Sample s,LONGLONG now){
        const auto ref=s.origin,p=s.period;
        if(!ref || p<=0 || ref-now>p || now-ref>4*p){
            next=0;++bypass;return 0;
        }
        if(s.epoch!=epoch){epoch=s.epoch;next=0;}
        const bool reset=!next||next-now>2*p||now-next>3*p;
        if(reset){
            next=ref;
            while(next<=now)next+=p;
            ++resync;
        }else{
            auto e=(ref-next)%p;
            if(e>p/2)e-=p;
            if(e<-p/2)e+=p;
            next+=e;
        }
        const auto deadline=next;
        if(reset||now>=deadline){
            auto n=eventCount.load(std::memory_order_relaxed);
            if(n<80000){
                events[n]={now,deadline,unsigned(reset),unsigned(now>=deadline)};
                eventCount.store(n+1,std::memory_order_release);
            }
        }
        do { next+=p; } while(next<now-p/3);
        return deadline;
    }
    bool pace(HANDLE timer,LONGLONG now,LONGLONG hz,Sample s){
        const auto deadline=schedule(s,now);
        if(!timer || !deadline || hz<=0)return false;
        if(now<deadline){
            LARGE_INTEGER due{};due.QuadPart=-((deadline-now)*10000000+hz-1)/hz;
            if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)||
               WaitForSingleObject(timer,DWORD(50+(-due.QuadPart)/10000))!=WAIT_OBJECT_0){
                next=0;return false;
            }
            ++waits;
        }else ++late;
        return true;
    }
};
inline Gate gate;
}
