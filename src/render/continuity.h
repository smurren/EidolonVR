#pragma once
#include <cmath>
namespace continuity {
// Identity-offset LOCAL. Event is oldFromNew. Do not alter capture metadata.
inline bool rebase(XrPosef origin,XrCompositionLayerProjectionView (&views)[2]){
    auto [x,y,z,w]=origin.orientation;
    auto [tx,ty,tz]=origin.position;
    const float n=sqrtf(x*x+y*y+z*z+w*w);
    if(!(fabsf(n-1)<.001f && std::isfinite(tx)&&std::isfinite(ty)&&std::isfinite(tz)))return false;
    x/=-n;y/=-n;z/=-n;w/=n;
    for(auto& view:views){
        auto& p=view.pose;
        auto [a,b,c,d]=p.orientation;
        p.orientation={w*a+x*d+y*c-z*b,w*b+y*d+z*a-x*c,w*c+z*d+x*b-y*a,w*d-x*a-y*b-z*c};
        auto [i,j,k]=p.position;
        i-=tx;j-=ty;k-=tz;
        float u=2*(y*k-z*j),v=2*(z*i-x*k),s=2*(x*j-y*i);
        p.position={i+w*u+y*s-z*v,j+w*v+z*u-x*s,k+w*s+x*v-y*u};
    }
    return true;
}
inline bool current(unsigned live,unsigned captured,bool blocked){
    return !blocked && (live&1) && live==captured;
}
}
