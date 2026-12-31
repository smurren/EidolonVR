#pragma once
#include "xr-runtime.h"
#include "eye-paint.h"
namespace trial {
// One allocator per retained producer slot. Its fence also guards the packed
// texture. The optional preview runs on a separate D3D11 timeline.
struct Copy {
    ComPtr<ID3D12DescriptorHeap> edge;
    // Use the existing render-target swapchain. Only the window needs
    // copying. Opaque black around it contains peripheral optical flow.
    bool border(Runtime& xr,ID3D12Device* gpu,ID3D12Resource* target,unsigned i,D3D12_BOX& box,float aperture){
        if(!edge){
            const D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
            if(FAILED(gpu->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&edge))))return xr.error("binocular RTV");
        }
        const auto handle=edge->GetCPUDescriptorHandleForHeapStart();
        D3D12_RENDER_TARGET_VIEW_DESC view{};view.Format=format;view.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        gpu->CreateRenderTargetView(target,&view,handle);
        const auto& lens=optics::plan.active[i];
        const auto eye=optics::plan.eyeMetres[i];
        const float x=lens.ox-lens.fx*eye.x/optics::windowDistance;
        const float y=lens.oy-lens.fy*eye.y/optics::windowDistance;
        const LONG w=box.right-box.left,h=box.bottom-box.top;
        const auto clamp=[](float a,LONG b){return LONG(std::clamp(a,0.f,float(b)));};
        const LONG l=clamp(.5f*w*(1+x-lens.fx*optics::windowX*aperture),w);
        const LONG r=clamp(.5f*w*(1+x+lens.fx*optics::windowX*aperture),w);
        const LONG t=clamp(.5f*h*(1-y-lens.fy*optics::windowY*aperture),h);
        const LONG b=clamp(.5f*h*(1-y+lens.fy*optics::windowY*aperture),h);
        if(!(l<r && t<b))return xr.error("binocular field");
        D3D12_RECT bars[4];unsigned n=0;
        if(t)bars[n++]={0,0,w,t};
        if(b<h)bars[n++]={0,b,w,h};
        if(l)bars[n++]={0,t,l,b};
        if(r<w)bars[n++]={r,t,w,b};
        const float black[]={0,0,0,1};
        if(n)list->ClearRenderTargetView(handle,black,n,bars);
        box={box.left+UINT(l),box.top+UINT(t),0,box.left+UINT(r),box.top+UINT(b),1};
        return true;
    }
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;

    UINT64 value=0;
    bool issue(Runtime& xr,world::Slot& source,unsigned first,unsigned count,float aperture=0,
               EyePaint* paint=nullptr,const PaintPlan* plan=nullptr,const XrCompositionLayerProjectionView* views=nullptr){
        const bool atlas=paint && first==2;
        auto gpu=source.gpu.Get();
        if(gpu!=world::engineDevice.Get() || !direct::done(xr.finished.Get(),value) ||
           !direct::done(source.fence.Get(),source.value))return xr.error("copy ownership");
        constexpr auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(!allocator){
            if(FAILED(gpu->CreateCommandAllocator(type,IID_PPV_ARGS(&allocator))) ||
               FAILED(gpu->CreateCommandList(0,type,allocator.Get(),nullptr,IID_PPV_ARGS(&list))))
                return xr.error("copy initialization");
        }else if(FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(),nullptr)))
            return xr.error("copy allocator busy");
        bool ok=true;
        for(unsigned i=first;!atlas && i<first+count;++i){
            if(!xr.acquire(xr.chains[i])){ok=false;break;}
        }
        if(ok){
            constexpr auto target=D3D12_RESOURCE_STATE_RENDER_TARGET;
            constexpr auto dst=D3D12_RESOURCE_STATE_COPY_DEST;
            constexpr auto src=D3D12_RESOURCE_STATE_COPY_SOURCE;
            constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
            direct::barrier(list.Get(),source.image.Get(),common,src);
            if(atlas)paint->upload(list.Get(),source.image.Get());
            for(unsigned i=first;!atlas && i<first+count;++i){
                auto& chain=xr.chains[i];
                const auto size=chain.region.imageRect.extent;
                const auto r=i<2?extent::layout.view[i]:viewLimits::Region{};
                const UINT x=i<2?i*extent::eye+r.x:0;
                D3D12_BOX box{x,r.y,0,x+UINT(size.width),r.y+UINT(size.height),1};
                D3D12_TEXTURE_COPY_LOCATION to{},from{};
                to.pResource=chain.writable;
                from.pResource=source.image.Get();
                if(aperture && !border(xr,gpu,to.pResource,i,box,aperture)){ok=false;break;}
                direct::barrier(list.Get(),to.pResource,target,dst);
                list->CopyTextureRegion(&to,box.left-x,box.top-r.y,0,&from,&box);
                direct::barrier(list.Get(),to.pResource,dst,target);
            }
            if(ok && plan && plan->count)ok=paint->draw(xr,list.Get(),*plan,views);
            direct::barrier(list.Get(),source.image.Get(),src,common);
            if(!ok)list->Close();
            else if(FAILED(list->Close()) || FAILED(xr.queue->Wait(source.fence.Get(),source.value)))
                ok=xr.error("copy ordering");
            else{
                ID3D12CommandList* lists[]={list.Get()};
                xr.queue->ExecuteCommandLists(1,lists);
                value=++xr.ticket;
                if(FAILED(xr.queue->Signal(xr.finished.Get(),value)))ok=xr.error("signal reader");
            }
        }
        // On partial failure release only images for which wait succeeded.
        for(unsigned i=first;!atlas && i<first+count;++i)if(!xr.release(xr.chains[i]))ok=false;
        return ok;
    }
};
inline vr::Transform transform(XrPosef pose){
    const auto [x,y,z,w]=pose.orientation;
    const auto p=pose.position;
    return {{{1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),p.x},
             {2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),p.y},
             {2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y),p.z}}};
}
// Define the centre from the two simultaneous eyes, including optical cant.
// The engine applies the neutral yaw and world scale to this basis only.
inline bool decompose(const Views& views,vr::Transform& head,Eye (&eyes)[2]){
    const auto& left=views[0].pose;
    const auto& right=views[1].pose;
    auto a=left.orientation,b=right.orientation;
    const float sign=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0?-1.f:1.f;
    XrQuaternionf q{a.x+sign*b.x,a.y+sign*b.y,a.z+sign*b.z,a.w+sign*b.w};
    const float norm=sqrtf(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    if(!(norm>1 && norm<=2.001f))return false;
    auto p=left.position,r=right.position;
    head=transform({{q.x/norm,q.y/norm,q.z/norm,q.w/norm},{(p.x+r.x)/2,(p.y+r.y)/2,(p.z+r.z)/2}});
    if(!rigid(head))return false;
    for(int i=0;i<2;++i){
        const auto eye=transform(views[i].pose);
        if(!rigid(eye))return false;
        for(int j=0;j<3;++j){
            auto axis=column(head,j);
            for(int k=0;k<3;++k)eyes[i].eyeToHead.m[j][k]=axis.dot(column(eye,k));
            eyes[i].eyeToHead.m[j][3]=axis.dot(column(eye,3)-column(head,3));
        }
        auto& m=eyes[i].projection.m;
        const auto f=views[i].fov;
        const float l=tanf(f.angleLeft),rightTan=tanf(f.angleRight),u=tanf(f.angleUp),d=tanf(f.angleDown);
        m[0][0]=2/(rightTan-l);
        m[1][1]=2/(u-d);
        m[0][2]=(rightTan+l)/(rightTan-l);
        m[1][2]=(u+d)/(u-d);
        m[3][2]=-1;
    }
    return true;
}
struct Predictions {
    Sample history[64]{};
    bool configured=false;
    bool locate(Runtime& xr,vr::Transform& head,Sample& sample,bool& valid){
        sample.predicted=xr.frame.predictedDisplayTime;
        XrViewLocateInfo at{XR_TYPE_VIEW_LOCATE_INFO,nullptr,stereo,sample.predicted,xr.space};
        XrViewState flags{};
        flags.type=XR_TYPE_VIEW_STATE;
        uint32_t n=0;
        for(auto& view:sample.views)view.type=XR_TYPE_VIEW;
        if(!xr.check(xr.LocateViews(xr.session,&at,&flags,2,&n,sample.views.data()),"locate") ||
           n!=2)return xr.error("stereo locate");
        valid=(flags.viewStateFlags & trackedMask)==trackedMask;
        if(!valid){++xr.invalid;return true;}
        Eye eyes[2]{};
        optics::Plan plan;
        if(!decompose(sample.views,head,eyes) || !plan.configure(eyes))return xr.error("invalid eye geometry");
        if(!configured){
            optics::plan=plan;
            configured=true;
        }else for(int i=0;i<2;++i){
            const auto delta=plan.eyeMetres[i]-optics::plan.eyeMetres[i];
            if(delta.dot(delta)>1e-10f || !optics::match(plan.target[i],optics::plan.target[i]))
                return xr.error("optics changed during trial");
            for(int j=0;j<3;++j){
                const auto d=plan.axes[i][j]-optics::plan.axes[i][j];
                if(d.dot(d)>1e-10f)return xr.error("cant changed during trial");
            }
        }
        return true;
    }
    void publish(Sample& sample,uint32_t sequence){
        sample.sequence=sequence;
        history[sequence%_countof(history)]=sample;
    }
    const Sample* find(uint32_t sequence)const{
        const auto& sample=history[sequence%_countof(history)];
        return sequence && sample.sequence==sequence?&sample:nullptr;
    }
};
}
