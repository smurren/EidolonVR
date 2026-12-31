#pragma once
// Only for an already-effective notification. The old predictions and the
// second locations must straddle notification, NOT changeTime.
namespace continuity {
inline XrPosef oldFromNew(XrPosef prior,XrPosef revised){
    const auto [x,y,z,w]=prior.orientation;
    const auto [a,b,c,d]=revised.orientation;
    XrQuaternionf q{x*d-w*a-y*c+z*b,y*d-w*b-z*a+x*c,z*d-w*c-x*b+y*a,w*d+x*a+y*b+z*c};
    XrCompositionLayerProjectionView v[2]{};
    v[0].pose=revised;
    if(!rebase({{-q.x,-q.y,-q.z,q.w},{}},v))return {};
    auto t=v[0].pose.position,p=prior.position;
    return {q,{p.x-t.x,p.y-t.y,p.z-t.z}};
}
inline bool consistent(XrPosef delta,XrPosef before,XrPosef after,float tolerance,float angle){
    XrCompositionLayerProjectionView v[2]{};
    v[0].pose=before;
    if(!rebase(delta,v))return false;
    auto p=v[0].pose.position,t=after.position;
    auto q=v[0].pose.orientation,r=after.orientation;
    float x=p.x-t.x,y=p.y-t.y,z=p.z-t.z;
    const float dot=fabsf(q.x*r.x+q.y*r.y+q.z*r.z+q.w*r.w);
    return x*x+y*y+z*z<tolerance*tolerance && dot>cosf(angle*.5f) && dot<1.0001f;
}
template<class Runtime,class History>
bool recover(Runtime& xr,const History& history,unsigned seq,XrTime effective,const trial::Sample& now,XrPosef& delta,XrTime retainedTime=0){
    if(seq<3 || xr.overlap || effective<=0)return false;
    XrPosef first{};
    bool earlier=false;
    for(unsigned n=1;n<=(earlier?3u:2u);++n){
        const auto* old=history.find(seq-n);
        if(!old || old->predicted<effective || old->predicted>=now.predicted ||
           now.predicted-old->predicted>35000000)return false;
        XrViewLocateInfo at{XR_TYPE_VIEW_LOCATE_INFO,nullptr,trial::stereo,old->predicted,xr.space};
        XrViewState flags{};flags.type=XR_TYPE_VIEW_STATE;
        trial::Views v{};
        for(auto& eye:v)eye.type=XR_TYPE_VIEW;
        uint32_t count=0;
        auto res=xr.LocateViews(xr.session,&at,&flags,2,&count,v.data());
        fprintf(xr.log,"paired old=%lld effective=%lld status=%d flags=%llu\n",old->predicted,effective,int(res),flags.viewStateFlags);
        if(res!=XR_SUCCESS || count!=2 || (flags.viewStateFlags&trial::trackedMask)!=trial::trackedMask)return false;
        const auto local=oldFromNew(old->views[0].pose,v[0].pose);
        if(n==1)first=delta=local;
        bool matches=true;
        for(unsigned i=0;i<2;++i){
            const auto& prior=old->views[i];
            const auto revised=v[i].pose;
            const bool optics=!memcmp(&prior.fov,&v[i].fov,sizeof(XrFovf));
            const bool stereo=consistent(local,prior.pose,revised,.004f,.008f);
            const bool recent=consistent(trial::identity(),revised,now.views[i].pose,.08f,.22f);
            const bool aligned=consistent(delta,prior.pose,revised,.004f,.008f);
            const auto p=prior.pose.position,t=revised.position;
            fprintf(xr.log,"basis n=%u eye=%u old=%.6f,%.6f,%.6f new=%.6f,%.6f,%.6f delta=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f optics=%d stereo=%d recent=%d aligned=%d\n",
                n,i,p.x,p.y,p.z,t.x,t.y,t.z,local.orientation.x,local.orientation.y,local.orientation.z,local.orientation.w,
                local.position.x,local.position.y,local.position.z,optics,stereo,recent,aligned);
            if(!optics || !stereo || !recent)return false;
            matches=matches && aligned;
        }
        if(!matches){
            // A notification can follow the first locate in the new basis.
            // Only an older retained pair may use the preceding two agreements.
            if(n!=2 || !retainedTime || retainedTime>old->predicted ||
               !consistent(first,trial::identity(),trial::identity(),.0005f,.001f))return false;
            earlier=true;
            delta=local;
        }
    }
    fprintf(xr.log,"basis agreed=%s retained=%lld\n",earlier?"2+3":"1+2",retainedTime);
    return true;
}
}
