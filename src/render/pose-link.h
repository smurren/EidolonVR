#pragma once
#include "optics.h"
#include "engine-clock.h"
#ifdef EIDOLON_CONTROLS
#include "level-reference.h"
#endif
#include "../native/hooks/hmd-orientation.h"

namespace tracking {
inline LONGLONG tick() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
struct Frame {
    float power,aperture;
    float absolute[3][4];
    LONGLONG sampled,entered;
    uint32_t sequence;
    DWORD cameraThread;
#ifdef EIDOLON_GAMEPLAY
    uint32_t worldUpdate;
    bool ambiguousLink;
    float eyeOrigin[2][3],forward[2][3];
#ifdef EIDOLON_CONTROLS
    controls::Rotation stock;
    float camera[3],displacement[3];
    int stickY,stickRX;
#endif
#endif
};
struct Record {
    float lens[2][4];
    Frame pose;
    uint32_t view[2][12]; // first three view rows, translation excluded
};
// Match the returned scene views to translated-world shader uploads. Do not
// infer a frame from the current worker pose or assume a fixed render lag.
inline SRWLOCK lock=SRWLOCK_INIT;
inline Record history[8]{};
inline unsigned count=0;
inline volatile LONG recorded=0, missed=0, unreadable=0;
struct CameraCadence {
    DWORD thread=0;
    unsigned intervals=0;
    LONGLONG previous=0,total=0,minimum=0,maximum=0;
    void record(DWORD owner,LONGLONG entered) {
        if (!thread) thread=owner;
        if (owner!=thread) return;
        if (previous && entered>previous) {
            const auto interval=entered-previous;
            if (!intervals || interval<minimum) minimum=interval;
            if (!intervals || interval>maximum) maximum=interval;
            total+=interval;
            ++intervals;
        }
        previous=entered;
    }
};
inline CameraCadence cadence;
#ifdef EIDOLON_GAMEPLAY
inline bool movementFixture=false;
inline bool automaticMovementSamples=false;
// For a row-vector world-to-eye transform, O * linear = -translation.
inline void measureEye(const uint32_t* rows,const uint32_t* translation,float* origin,float* forward) {
    float m[12],t[3];
    __builtin_memcpy(m,rows,sizeof(m));
    __builtin_memcpy(t,translation,sizeof(t));
    double inverseRows[3][3]{};
    for (int i=0;i<3;++i) {
        const auto* a=m+4*((i+1)%3);
        const auto* b=m+4*((i+2)%3);
        for (int j=0;j<3;++j)
            inverseRows[i][j]=double(a[(j+1)%3])*b[(j+2)%3]-double(a[(j+2)%3])*b[(j+1)%3];
    }
    double det=0;
    for (int j=0;j<3;++j) det+=m[j]*inverseRows[0][j];
    for (int i=0;i<3;++i) {
        origin[i]=float(-(t[0]*inverseRows[i][0]+t[1]*inverseRows[i][1]+t[2]*inverseRows[i][2])/det);
        forward[i]=m[i*4+2];
    }
}
#endif
inline EngineClockStats engineClockSnapshot() {
    AcquireSRWLockShared(&lock);
    const auto value=engineClock;
    ReleaseSRWLockShared(&lock);
    return value;
}
inline CameraCadence cadenceSnapshot() {
    AcquireSRWLockShared(&lock);
    const auto value=cadence;
    ReleaseSRWLockShared(&lock);
    return value;
}
inline void remember(const HmdSnapshot& h,LONGLONG entered,const uint32_t (&views)[2][12]
#ifdef EIDOLON_GAMEPLAY
                     ,const uint32_t (*translations)[4]=nullptr,const uint32_t (*projection)[16]=nullptr
#endif
                     ) {
    if (!TryAcquireSRWLockExclusive(&lock)) return;
    if (count==8) {
        __builtin_memmove(history,history+1,7*sizeof(Record));
        --count;
    }
    auto& dst=history[count++];
    dst.pose.power=optics::viewPower;
    dst.pose.aperture=optics::aperture;
#ifdef EIDOLON_GAMEPLAY
    dst.pose.ambiguousLink=false;
#endif
    __builtin_memcpy(dst.pose.absolute,h.absolute,sizeof(h.absolute));
    dst.pose.sampled=h.sampledQpc;
    dst.pose.entered=entered;
    dst.pose.sequence=h.sequence;
    dst.pose.cameraThread=GetCurrentThreadId();
#ifdef EIDOLON_GAMEPLAY
    dst.pose.worldUpdate=h.worldUpdate;
#ifdef EIDOLON_CONTROLS
    dst.pose.stock=controls::stock;
    __builtin_memcpy(dst.pose.camera,controls::camera,sizeof(dst.pose.camera));
    __builtin_memcpy(dst.pose.displacement,h.displacement,sizeof(h.displacement));
    dst.pose.stickY=controls::stickY; dst.pose.stickRX=controls::stickRX;
#endif
    if (translations) for (int i=0;i<2;++i)
        measureEye(views[i],translations[i],dst.pose.eyeOrigin[i],dst.pose.forward[i]);
#endif
    cadence.record(dst.pose.cameraThread,entered);
    if (engineImage && dst.pose.cameraThread==cadence.thread) engineClock.add(sampleEngineClock(),entered);
    __builtin_memcpy(dst.view,views,sizeof(dst.view));
#ifdef EIDOLON_GAMEPLAY
    if(projection)for(unsigned i=0;i<2;i++){
        const unsigned slots[]={0,5,8,9};
        for(unsigned k=0;k<4;k++)__builtin_memcpy(&dst.lens[i][k],projection[i]+slots[k],4);
    }
#endif
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&recorded);
}
}
