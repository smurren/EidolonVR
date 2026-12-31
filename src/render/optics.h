#pragma once
#include "../graphics/scene.h"
#include "../native/hooks/hmd-orientation.h"
#include <atomic>
#include "dimensions.h"
#include <cstring>

namespace optics {
inline thread_local unsigned pendingEye=2;
inline thread_local float viewPower=1,renderPower=1;
inline thread_local float aperture=0;
constexpr float windowX=.72f, windowY=windowX*9/16, windowDistance=2.f;
// 16-unit pawn half-height + 12-unit POV above centre, provisionally 1.65 m.
constexpr float unitsPerMetre=17.f;
inline bool roomTracking=false; // fixed before the worker publishes enabled
// Clip columns of the translated-world VP. For a rigid eye, W is forward,
// X = fx*right + ox*forward, Y = fy*up + oy*forward.
struct Lens { float fx,fy,ox,oy; };
inline Lens telescope(Lens p,float power){
    p.fx*=power;p.fy*=power;
    return p;
}
struct Measurement { Lens lens; Vec axis[3]; };
inline bool closeTo(float a,float b,float tolerance=.002f) { return std::fabs(a-b)<tolerance; }
inline bool measure(const float* m,Measurement& out) {
    Vec f{m[3],m[7],m[11]}, x{m[0],m[4],m[8]}, y{m[1],m[5],m[9]};
    if (!closeTo(f.dot(f),1) || !closeTo(m[14]-.999f*m[15],-4.995f,.06f)) return false;
    for (int i=0;i<3;++i) if (!closeTo(m[i*4+2],.999f*m[i*4+3])) return false;
    float ox=x.dot(f),oy=y.dot(f);
    x=x-f*ox; y=y-f*oy;
    float fx=std::sqrt(x.dot(x)),fy=std::sqrt(y.dot(y));
    if (!(fx>0 && fy>0) || !closeTo(x.dot(y),0)) return false;
    out={{fx,fy,ox,oy},{x*(1/fx),y*(1/fy),f}};
    return true;
}
inline bool match(Lens actual,Lens expected) {
    return closeTo(actual.fx,expected.fx) && closeTo(actual.fy,expected.fy) &&
           closeTo(actual.ox,expected.ox) && closeTo(actual.oy,expected.oy);
}
struct Plan {
    Lens target[2]{},active[2]{};
    Vec axes[2][3]{}; // eye-local unit axes in head space, both expressed with +Z forward
    Vec offset[2]{};
    Vec eyeMetres[2]{};
    bool configure(const Eye (&eyes)[2]) {
        Vec baseline=column(eyes[1].eyeToHead,3)-column(eyes[0].eyeToHead,3);
        float separation=std::sqrt(baseline.dot(baseline));
        if (!(baseline.x>0 && separation>0 && std::isfinite(separation))) return false;
        for (int i=0;i<2;++i) {
            auto& p=eyes[i].projection.m;
            if (!eyes[i].valid() || !closeTo(p[0][1],0) || !closeTo(p[1][0],0) ||
                !closeTo(p[0][3],0) || !closeTo(p[1][3],0) || !closeTo(p[3][3],0) ||
                std::fabs(p[0][2])>=1 || std::fabs(p[1][2])>=1) return false;
            const auto lens=active[i]={p[0][0],p[1][1],-p[0][2],-p[1][2]};
            const auto r=extent::layout.view[i];
            const float sx=float(r.w)/extent::eye,sy=float(r.h)/extent::rows;
            target[i]={sx*lens.fx,sy*lens.fy,sx*lens.ox+(2.f*r.x+r.w-extent::eye)/extent::eye,
                       sy*lens.oy+(extent::rows-2.f*r.y-r.h)/extent::rows};
            for (int j=0;j<3;++j) {
                Vec v=column(eyes[i].eyeToHead,j);
                axes[i][j]=Vec{v.x,v.y,-v.z}*(j==2?-1.f:1.f);
            }
            auto& a=axes[i];
            Vec cross{a[0].y*a[1].z-a[0].z*a[1].y,a[0].z*a[1].x-a[0].x*a[1].z,
                      a[0].x*a[1].y-a[0].y*a[1].x};
            if (!closeTo(cross.dot(a[2]),1)) return false;
            offset[i]=Vec{baseline.x,baseline.y,-baseline.z}*((i?1.f:-1.f)/separation);
            const auto pos=column(eyes[i].eyeToHead,3);
            eyeMetres[i]={pos.x,pos.y,-pos.z};
        }
        return true;
    }
    bool matches(const Measurement (&m)[2],float power=1) const {
        for (int i=0;i<2;++i) if (!match(m[i].lens,telescope(target[i],power))) return false;
        // Cancel the common game anchor and yaw. Compare all relative axes,
        // including any real optical cant, rather than forcing parallel eyes.
        for (int a=0;a<3;++a) for (int b=0;b<3;++b)
            if (!closeTo(m[0].axis[a].dot(m[1].axis[b]),axes[0][a].dot(axes[1][b]),.001f)) return false;
        return true;
    }
};
inline Plan plan;
inline Lens stock[2]{};
inline std::atomic<bool> calibrated{false}, enabled{false};
inline std::atomic<unsigned> built{0}, matched{0}, rejected{0};
inline std::atomic<unsigned> bypassed{0}, inactiveCameras{0};
inline Measurement firstPair[2]{};
// Render thread only. Worker reads after disconnecting under the capture lock.
inline Lens lastObserved[2]{};
inline unsigned inspected=0;
inline bool accept(const Measurement (&m)[2]) {
    ++inspected;
    for (int i=0;i<2;++i) lastObserved[i]=m[i].lens;
    if (!calibrated.load()) {
        // Confirm the captured title projection and opposite RealD shears
        // before using these measured scales to cancel the stock projection.
        for (int i=0;i<2;++i)
            if (!match(m[i].lens,{1.09131f,1.09131f*extent::packed/extent::rows,i?.009613f:-.009613f,0})) return false;
        for (int j=0;j<3;++j)
            if (!closeTo(m[0].axis[j].dot(m[1].axis[j]),1,.00001f)) return false;
        for (int i=0;i<2;++i) stock[i]=m[i].lens;
        calibrated.store(true);
        return false;
    }
    if (!enabled.load()) return false;
    if (!plan.matches(m,renderPower)) {
        // A failed pose latch intentionally leaves both stock cameras intact.
        // Never publish those views. Distinguish the calibrated stock pair
        // from any malformed attempted XR projection, including mixed eyes.
        bool original=match(m[0].lens,stock[0]) && match(m[1].lens,stock[1]);
        for(int j=0;j<3;++j)
            original &= closeTo(m[0].axis[j].dot(m[1].axis[j]),1,.00001f);
        if(original)++bypassed;
        else {
            ++rejected;
        }
        return false;
    }
    if (!matched.load()) std::memcpy(firstPair,m,sizeof(firstPair));
    ++matched;
    return true;
}

// Rigid eye transform only. Apply optics at scene view construction.
inline bool build(const uint32_t* l,const uint32_t* r,const HmdSnapshot& pose,uint32_t (*out)[16]) {
    float left[16],right[16];
    std::memcpy(left,l,64); std::memcpy(right,r,64);
    if (!(left[12]>0 && right[12]<0 && left[8]<0 && right[8]>0) ||
        !closeTo(left[12],-right[12],.00001f) || !closeTo(left[8],-right[8],.00001f) ||
        !pose.valid) return false;
    float half=(left[12]-right[12])*.5f;
    for (int i=0;i<2;++i) {
        // Base game view, inverse head rotation, then one head-local eye offset.
        const auto& r=pose.rotation;
        Vec rows[]={{r[0][0],r[0][1],r[0][2]},{r[1][0],r[1][1],r[1][2]},
                    {r[2][0],r[2][1],r[2][2]},plan.offset[i]*(-half)};
        if (roomTracking) {
            // (world - base - displacement) * inverseHead - eyeLocal.
            // Body rotation is already in the engine view. Never orbit the
            // displacement about the neutral point when the head rotates.
            const auto& d=pose.displacement;
            rows[3]=(rows[0]*d[0]+rows[1]*d[1]+rows[2]*d[2]+plan.eyeMetres[i])*(-unitsPerMetre);
        }
        float copy[16]{};
        for (int j=0;j<4;++j) {
            float x=rows[j].dot(plan.axes[i][0]), y=rows[j].dot(plan.axes[i][1]);
            float z=rows[j].dot(plan.axes[i][2]);
            copy[j*4]=x;
            copy[j*4+1]=y;
            copy[j*4+2]=z;
        }
        copy[15]=1;
        for (float v:copy) if (!std::isfinite(v)) return false;
        std::memcpy(out[i],copy,64);
    }
    ++built;
    return true;
}
}
