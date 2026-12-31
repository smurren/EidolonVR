#pragma once
#include "level-reference.h"

// UE3 build 489887. Preserve the precision of camera-relative coordinates.
// View rows are world -> eye. The source eye translation already includes
// the head displacement and eye offset in leveled camera coordinates.
namespace precision {
inline thread_local float local[3];

inline std::atomic<unsigned> applied{};
inline void adjust(void* view) {
    if (!view || !controls::stockLocation || controls::expected || !optics::roomTracking) return;
    auto a = static_cast<unsigned char*>(view);
    auto matrix = [a](unsigned offset){ return reinterpret_cast<float*>(a + offset); };
    auto v=matrix(0x190), p=matrix(0xa0), vp=matrix(0x1d0);
    auto inverse=matrix(0x210), pre=matrix(0x250);
    float target[3], shift[3]{};
    for (int j=0;j<3;++j) {
        double residual=local[j];
        for (int k=0;k<3;++k)
            residual-=(double(controls::camera[k])+pre[k])*v[k*4+j];
        target[j]=float(residual);
        float delta=target[j]-v[12+j];
        // Decline unexpected camera modes, invalid inputs and large relocations.
        if (!(std::fabs(delta)<.15f)) return;
        for (int k=0;k<3;++k) shift[k]+=v[k*4+j]*delta;
    }
    applied.fetch_add(1,std::memory_order_relaxed); // For a rigid basis, changing translated V by a view-space delta
    // is equivalent to pre-multiplying VP by T(delta * R^T).
    // Right-multiply its inverse by the opposite translation.
    for (int j=0;j<3;++j) v[12+j]=target[j];
    for (int j=0;j<4;++j) {
        vp[12+j]=target[0]*p[j]+target[1]*p[j+4]+target[2]*p[j+8]+p[j+12];
        for (int k=0;k<3;++k) inverse[4*j+k]-=inverse[4*j+3]*shift[k];
    }
}
}
