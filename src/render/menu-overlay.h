#pragma once
#include "xr-copy.h"
#include "continuity.h"

namespace world::ui {
// +Z of the panel faces back toward the viewer. Use the raw standing pose,
// independently of the heading used by the in-game camera.
inline bool panelPose(const vr::Transform& head,vr::Transform& result) {
    const float x=head.m[0][2],z=head.m[2][2],length=std::sqrt(x*x+z*z);
    if (!(length>.01f)) return false;
    const float a=x/length,b=z/length;
    result={{{b,0,a,head.m[0][3]-2*a},{0,1,0,head.m[1][3]},{-a,0,b,head.m[2][3]-2*b}}};
    return true;
}

struct MenuOverlay {
    FILE* log;
    Channel transfer;
    trial::Copy copy;
    trial::EyePaint paint;
    bool atlasImage=false,closureQuad=false,lastModal=false;
    unsigned atlasWrite=0,lastQuadSubmitted=0;
    struct Presentation {
        const XrCompositionLayerQuad* panel=nullptr;
        const XrCompositionLayerQuad* hud=nullptr;
        const XrCompositionLayerQuad* selector=nullptr;
        trial::PaintPlan plan{};
    };
    XrCompositionLayerQuad quad{};
    XrCompositionLayerQuad eyepiece{};
    bool mask=false,bowImage=false; XrCompositionLayerQuad bowLayer{};
    // Keep the persistent menu anchor intact. The authored binocular movie
    // travels with the exact projection sample, including a rebased repeat.
    const XrCompositionLayerQuad* alignMask(const XrCompositionLayerQuad* panel,
                                           const XrCompositionLayerProjectionView* eyes,float aperture,const XrView* current=nullptr){
        hud=selector=nullptr;
        if(split && panel && visible && (eyes || current) && foreground.kind!=Foreground::none && !mask && !aperture)
            return place(*panel,eyes?eyes[0].pose:current[0].pose,eyes?eyes[1].pose:current[1].pose);
        if(!split && panel && visible && eyes && bowImage && !mask && !aperture){
            // Align the current noninteractive drawing to the cyclopean pose.
            // Leave the persistent UI anchor, art and physical size unchanged.
            const auto& l=eyes[0].pose;const auto& r=eyes[1].pose;
            const auto a=l.orientation,b=r.orientation;
            const float sign=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0?-1.f:1.f;
            XrQuaternionf q{a.x+sign*b.x,a.y+sign*b.y,a.z+sign*b.z,a.w+sign*b.w};
            const float n=sqrtf(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
            if(!(n>1 && n<=2.001f))return panel;
            bowLayer=*panel;
            bowLayer.pose.orientation={q.x/n,q.y/n,q.z/n,q.w/n};
            const auto m=trial::transform(bowLayer.pose);
            bowLayer.pose.position={(l.position.x+r.position.x)*.5f-2*m.m[0][2],
                (l.position.y+r.position.y)*.5f-2*m.m[1][2],(l.position.z+r.position.z)*.5f-2*m.m[2][2]};
            return &bowLayer;
        }
        if(!panel || !visible || !eyes || !aperture || (!mask && (aperture==1 || lastRole!=rain::fieldView)))return panel;
        eyepiece=*panel;
        const auto a=eyes[0].pose,b=eyes[1].pose;
        const auto& m=trial::transform(a).m;
        constexpr float d=optics::windowDistance;
        eyepiece.pose={a.orientation,{(a.position.x+b.position.x)*.5f-d*m[0][2],
            (a.position.y+b.position.y)*.5f-d*m[1][2],(a.position.z+b.position.z)*.5f-d*m[2][2]}};
        eyepiece.size={2*d*optics::windowX*aperture,2*d*optics::windowY*aperture};
        return &eyepiece;
    }
    Drawing foreground{};
    XrCompositionLayerQuad tool{},status{},icons{};
    const XrCompositionLayerQuad *hud=nullptr,*selector=nullptr;
    bool split=false;
    unsigned counts[4]{},choices=0;
    // One released texture. Re-express a crop in the original plane's
    // coordinates, preserving both texel density and the position of its edges.
    static void crop(XrCompositionLayerQuad& layer,int x,int y,int w,int h){
        auto& r=layer.subImage.imageRect;
        r={{x,y},{w,h}};
        const float dx=layer.size.width*((x+.5f*w)/2560-.5f);
        const float dy=layer.size.height*(.5f-(y+.5f*h)/1440);
        const auto m=trial::transform(layer.pose);
        auto& p=layer.pose.position;
        p.x+=dx*m.m[0][0]+dy*m.m[0][1];
        p.y+=dx*m.m[1][0]+dy*m.m[1][1];
        p.z+=dx*m.m[2][0]+dy*m.m[2][1];
        layer.size.width*=w/2560.f;
        layer.size.height*=h/1440.f;
    }
    const XrCompositionLayerQuad* place(const XrCompositionLayerQuad& base,
                                        const XrPosef& l,const XrPosef& r){
        const auto a=l.orientation,b=r.orientation;
        const float sign=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0?-1.f:1.f;
        XrQuaternionf q{a.x+sign*b.x,a.y+sign*b.y,a.z+sign*b.z,a.w+sign*b.w};
        const float n=sqrtf(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
        if(!(n>1 && n<=2.001f))return &base;
        tool=base;
        tool.pose.orientation={q.x/n,q.y/n,q.z/n,q.w/n};
        // The tool texture is already cropped by the game at the canvas
        // boundaries. Selector and status keep the independent panel anchor.
        const auto k=foreground.kind;
        tool.subImage.imageRect=k==Foreground::compass
            ? XrRect2Di{{1856,704},{704,736}}
            : XrRect2Di{{960,0},{foreground.selector?1376:1600,1440}};
        if(k==Foreground::rod){
            // Same live crop. Rotate about local X so the top recedes.
            // Full canvas height 1.65 m = 0.99 m up and 1.32 m forward.
            const auto t=tool.pose.orientation;
            constexpr float s=-.4472135955f,c=.894427191f;
            tool.pose.orientation={t.x*c+t.w*s,t.y*c+t.z*s,t.z*c-t.y*s,t.w*c-t.x*s};
            const auto rect=tool.subImage.imageRect;
            constexpr float pixel=.00046f;
            const float cx=.105f+pixel*(rect.offset.x+.5f*rect.extent.width-1280);
            const auto offset=trial::EyePaint::rotate(t,{cx,-.205f,-1.14f});
            tool.pose.position={(l.position.x+r.position.x)*.5f+offset.x,
                (l.position.y+r.position.y)*.5f+offset.y,(l.position.z+r.position.z)*.5f+offset.z};
            tool.size={pixel*rect.extent.width,1.65f};
        }else{
            const auto t=tool.pose.orientation;
            const auto rect=tool.subImage.imageRect;
            const float mid=rect.offset.x+.5f*rect.extent.width;
            XrVector3f center{};
            XrQuaternionf tilt{};
            if(k==Foreground::bow){
                // Yaw toward the string. Anchor the live tip to the original
                // cyclopean aim ray, including the early-draw pivot correction.
                constexpr float depth=1.12f,pixel=.00130f;
                const float dx=50.5f+13*foreground.early,dy=22.5f+21*foreground.early;
                const float across=(mid-1280-dx)*pixel;
                center={depth*dx/3200+.8f*across,dy*(.00125f-depth/3200),-depth+.6f*across};
                tilt={0,-.316227766f,0,.948683298f};
                tool.size={pixel*rect.extent.width,3.36f};
            }else{
                // Pitch the top away so the dial faces upward.
                constexpr float pixel=.000335f;
                tilt={-.222520934f,0,0,.974927912f};
                center={.20f+pixel*(mid-2248),-.165f,-.68f};
                tool.size={pixel*rect.extent.width,pixel*rect.extent.height};
            }
            const auto& a=tilt;
            tool.pose.orientation={t.w*a.x+t.x*a.w-t.z*a.y,t.w*a.y+t.y*a.w+t.z*a.x,
                                   t.z*a.w+t.x*a.y-t.y*a.x,t.w*a.w-t.x*a.x-t.y*a.y};
            const auto offset=trial::EyePaint::rotate(t,center);
            tool.pose.position={(l.position.x+r.position.x)*.5f+offset.x,
                (l.position.y+r.position.y)*.5f+offset.y,(l.position.z+r.position.z)*.5f+offset.z};
        }
        status=base;
        crop(status,0,0,960,1440);
        hud=&status;
        if(foreground.selector){
            icons=base;crop(icons,2336,0,224,704);
            selector=&icons;++choices;
        }
        ++counts[unsigned(k)];
        return &tool;
    }
    bool reading=false;
    ComPtr<ID3D11Texture2D> reader;
    struct Image {
        ComPtr<ID3D11Texture2D> texture;
    } images[2];
    Image *current=nullptr;
    ComPtr<ID3D11Query> copied;
    bool visible=false,disabled=false;
    unsigned shown=0,hidden=0,updates=0,dashboardEntries=0,anchor=0;
    bool wasDashboard=false;
    DWORD freshAfter=0,lastUpdate=0;
    Timing publication,activePublication,drawToPublish;
    LONGLONG lastSet=0,lastAction=0;
    unsigned lastGen=0;
    Timing age[2],interval[2];

    explicit MenuOverlay(FILE* file):log(file) {}
    void fail(const char* stage,HRESULT hr) {
        fprintf(log,"error overlay %s hr=0x%08lx\n",stage,hr);
        disabled=true;
    }
    bool start(trial::Runtime& runtime,Renderer& output,double ms) {
        fprintf(log,"closure once=%d mode=fixed\n",finishOnce);
        split=runtime.layersAvailable>=4;
        if(!paint.setup(runtime))return false;
        quad.type=XR_TYPE_COMPOSITION_LAYER_QUAD;
        quad.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        quad.space=runtime.space;
        quad.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
        quad.subImage=runtime.chains[2].region;
        quad.size={1.6f,.9f};
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=extent::outW();
        desc.Height=extent::outH();
        fprintf(log,"UI texture=%ux%u transfer=%u source=%u\n",desc.Width,desc.Height,extent::transferW(),extent::panelWidth);
        desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        const D3D11_QUERY_DESC event{D3D11_QUERY_EVENT,0};
        HRESULT hr=output.device->CreateQuery(&event,&copied);
        for (auto& image:images) {
            if (SUCCEEDED(hr)) hr=output.device->CreateTexture2D(&desc,nullptr,&image.texture);
        }
        if (FAILED(hr)) { fail("D3D11 resources",hr); return false; }
        transfer.ms=ms;
#ifdef EIDOLON_CONTROLS
#endif
        AcquireSRWLockExclusive(&gate);
        channel=&transfer;
        ReleaseSRWLockExclusive(&gate);
        fprintf(log,"XR quad LOCAL 1.6x0.9m distance=2m premultiplied sRGB\n");
        return true;
    }
    unsigned imageGen=0,repositions=0,defers=0,events=0,lastSubmitted=0;
    bool moved=false;
    bool place(const vr::Transform& head,unsigned generation){
        vr::Transform location{};
        if(!panelPose(head,location))return false;
        const auto& m=location.m;
        const float half=.5f*atan2f(m[0][2],m[2][2]);
        quad.pose={{0,sinf(half),0,cosf(half)},{m[0][3],m[1][3],m[2][3]}};
        anchor=generation;
        return true;
    }
    const XrCompositionLayerQuad* submit(trial::Runtime& xr,const vr::Transform& head){
        const unsigned live=transfer.generation.load();
        if(!continuity::current(live,imageGen,transfer.blocked))hide();
        else if(!visible){
            // At a lifetime boundary prove the new texture is complete. Never
            // wait on the CPU. Within the same lifetime use normal queue order.
            if(!direct::done(xr.finished.Get(),copy.value))++defers;
            else if(place(head,live)){
                ++shown;visible=true;controls::shownGeneration=live;
            }
        }
        const unsigned submitted=visible?anchor:0;
        // A submitted panel may finish with a still-visible movie. End that
        // lifetime with one zero-alpha target. A replacement or active
        // re-anchor always wins. No input ownership while finishing.
        bool transparent=false;
        const unsigned quadSubmitted=visible && !atlasImage?anchor:0;
        if(lastQuadSubmitted && !quadSubmitted && live!=lastQuadSubmitted)ending=lastQuadSubmitted;
        if(quadSubmitted || (imageGen && !atlasImage) || transfer.blocked || xr.state!=XR_SESSION_STATE_FOCUSED ||
           xr.panelSerial!=ending || !allowEnd)ending=0;
        // HUD <-> book can close and reopen in one visible() call. Retire
        // only the last presented owner, even if the next owner is already
        // live. Its first release, if available, wins above.
        if(ending && live!=ending && transfer.generation.load()==live &&
           direct::done(xr.finished.Get(),copy.value) && direct::done(xr.finished.Get(),blank.ticket)){
            transparent=blank.publish(xr);
            if(transparent){
                if(++clears<=100)
                    fprintf(log,"transparent release=%u write=%u index=%u fence=%llu ended=%u live=%u\n",
                        xr.waits,xr.panelWrite,xr.chains[2].lastIndex,blank.ticket,ending,live);
                ++clearFrames;
                ending=0;
            }
        }
        if((submitted!=lastSubmitted || moved) && events++<128)
            fprintf(log,"continuity panel frame=%u live=%u submitted=%u moved=%d ticket=%llu index=%u update=%u role=%u age_ms=%lu\n",
                xr.waits,live,submitted,moved,copy.value,xr.chains[xr.panelChain].lastIndex,updates,lastRole,GetTickCount()-lastUpdate);
        lastSubmitted=submitted;lastQuadSubmitted=quadSubmitted;closureQuad=transparent;
        return (visible || transparent)?&quad:nullptr;
    }
    Presentation presentation(trial::Runtime& xr,const vr::Transform& head,
                              const XrCompositionLayerProjectionView* eyes,float aperture,const XrView* current=nullptr){
        const auto basePanel=submit(xr,head);
        const auto panel=alignMask(basePanel,eyes,aperture,current);
        Presentation p{};
        if(atlasImage && visible){
            if(eyes && panel){
                p.plan.add(panel);p.plan.add(hud);p.plan.add(selector);
                p.plan.bowEdges = panel==&tool && foreground.kind==Foreground::bow;
                p.plan.write=atlasWrite;p.plan.generation=imageGen;
            }
            if(closureQuad)p.panel=&quad;
        }else {p.panel=panel;p.hud=hud;p.selector=selector;}
        return p;
    }
    unsigned lastRole=0,launchGen=0;
    // One release on closure. Never publish a new logical generation by
    // reinterpreting an old texture. Blank has its own non-interactive state.
    struct Transparent {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12DescriptorHeap> view;
        UINT64 ticket=0;
        bool publish(trial::Runtime& xr){
            auto dev=engineDevice.Get();
            if(!dev || !direct::done(xr.finished.Get(),ticket))return false;
            constexpr auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
            if(!allocator){
                D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;heap.NumDescriptors=1;
                if(FAILED(dev->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&view))) ||
                   FAILED(dev->CreateCommandAllocator(type,IID_PPV_ARGS(&allocator))) ||
                   FAILED(dev->CreateCommandList(0,type,allocator.Get(),nullptr,IID_PPV_ARGS(&list))))
                    return xr.error("empty setup");
            }else if(FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(),nullptr)))return xr.error("empty reset");
            auto& chain=xr.chains[2];
            if(!xr.acquire(chain))return false;
            const auto handle=view->GetCPUDescriptorHandleForHeapStart();
            D3D12_RENDER_TARGET_VIEW_DESC desc{};
            desc.Format=trial::format;
            desc.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
            dev->CreateRenderTargetView(chain.writable,&desc,handle);
            constexpr float zero[4]{};
            list->ClearRenderTargetView(handle,zero,0,nullptr);
            bool ok=SUCCEEDED(list->Close());
            if(ok){
                ID3D12CommandList* work[]={list.Get()};
                xr.queue->ExecuteCommandLists(1,work);
                ticket=++xr.ticket;
                ok=SUCCEEDED(xr.queue->Signal(xr.finished.Get(),ticket));
            }
            if(!xr.release(chain) || !ok)return xr.error("empty release");
            ++xr.panelWrite;xr.panelSource=0;xr.panelSerial=0;
            return true;
        }
    } blank;
    static constexpr bool finishOnce=true;
    bool allowEnd=false;
    unsigned ending=0;
    unsigned clears=0,clearFrames=0;

    void hide(){
        imageGen=0;
        controls::shownGeneration=0;
        if(visible)++hidden;
        visible=false;
        anchor=0;
    }
    bool update(trial::Runtime& xr,Renderer& output,const vr::Transform& head,bool valid,
                DWORD now,bool dashboard,bool reset,bool origin){
        allowEnd=finishOnce && valid && !dashboard && !reset && !origin;
        if(dashboard && !wasDashboard)++dashboardEntries;
        wasDashboard=dashboard;
        const bool blocked=dashboard || !valid;
        const bool wasBlocked=transfer.blocked.exchange(blocked);
        if(blocked || wasBlocked)freshAfter=now;
        const auto generation=transfer.generation.load();

        const bool open=(generation&1) && !blocked;
        moved=false;
        if(!open || (imageGen && (imageGen!=generation || now-lastUpdate>350)))hide();
        else if(reset && visible){
            if(place(head,generation)){
                moved=true;++repositions;
                fprintf(log,"anchor frame=%u origin=%d gen=%u last=%u idx=%u complete=%d xyz=%.5f,%.5f,%.5f yw=%.6f,%.6f\n",
                    xr.waits,origin,generation,xr.panelWrite,xr.chains[2].lastIndex,direct::done(xr.finished.Get(),copy.value),
                    quad.pose.position.x,quad.pose.position.y,quad.pose.position.z,quad.pose.orientation.y,quad.pose.orientation.w);
            }
            else hide();
        }
        if(transfer.state==Channel::failedCopy)return xr.error("movie producer",transfer.slot.error);
        if(transfer.state!=Channel::ready)return true;
        auto& slot=transfer.slot;
        auto ctx=output.context.Get();
        const auto elapsed=GetTickCount()-transfer.queued;
        if(elapsed>1000)return xr.error("panel transfer timeout");
        if(reading){
            const auto status=ctx->GetData(copied.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(FAILED(status))return xr.error("preview panel",status);
            if(status==S_OK && direct::done(xr.finished.Get(),copy.value)){
                reading=false;
                transfer.state=Channel::idle;
            }
            return true;
        }
        if(!direct::done(slot.fence.Get(),slot.value))return true;
        slot.source.Reset();
        if(!open || transfer.serial!=generation || elapsed>=200 ||
           (freshAfter && LONG(transfer.queued-freshAfter)<=0)){
            transfer.state=Channel::idle;
            return true;
        }

        // A native origin jump may coincide with a pending new write. Keep
        // the last released texture on this target. Move its anchor immediately.
        if(origin && moved && visible && imageGen==generation){
            fprintf(log,"origin pin pending frame=%u gen=%u prior=%u\n",xr.waits,generation,xr.panelWrite);
            return true;
        }
        if(!direct::done(xr.finished.Get(),blank.ticket))return true;
        if(launchGen!=generation){
            launchGen=generation;
            if(events<128)fprintf(log,"route frame=%u gen=%u persistent=%d modal=%d chain=2\n",
                xr.waits,generation,false,transfer.modal);
        }
        const bool inEyes=!transfer.modal &&
            (transfer.role==rain::fieldView || transfer.role==rain::tooltip || transfer.role==rain::tutorial);
        if(!copy.issue(xr,slot,2,1,0,inEyes?&paint:nullptr))return false;
        atlasImage=inEyes;lastModal=transfer.modal;

        if(inEyes)++atlasWrite;
        else {
            ++xr.panelWrite;
            xr.panelSerial=transfer.serial;xr.panelSource=transfer.transfers;
        }
        if(!reader && !slot.openReader(output,reader,extent::outW(),extent::outH()))return xr.error("panel shared view");
        current=current==images?images+1:images;
        ctx->CopyResource(current->texture.Get(),reader.Get());
        ctx->End(copied.Get());
        ctx->Flush();
        reading=true;
        const auto setAt=tracking::tick();
        if(lastGen==generation)publication.add((setAt-lastSet)*transfer.ms);
        if(transfer.action && transfer.action!=lastAction && lastGen==generation &&
           (transfer.action-lastAction)*transfer.ms<90.)
            activePublication.add((setAt-lastSet)*transfer.ms);
        drawToPublish.add((setAt-transfer.capturedAt)*transfer.ms);
        lastGen=generation;
        lastAction=transfer.action;
        lastSet=setAt;
        lastUpdate=now;
        ++updates;
        imageGen=transfer.serial;
        lastRole=transfer.role;
        mask=transfer.binocular;bowImage=transfer.bow;foreground=transfer.drawingInfo;
        return true;
    }
    void stop(Renderer& output) {
        fprintf(log,"foreground enabled=%u compass=%u bow=%u rod=%u selector=%u\n",unsigned(split),counts[1],counts[2],counts[3],choices);
#ifdef EIDOLON_CONTROLS
        controls::menuGeneration=0;
        controls::centerGeneration=0;
        fprintf(log,"menu centers=%u start_closes=%u\n",controls::centers.load(),controls::toggles.load());
        fprintf(log,"menu viewport reads xy=%u A_edges=%u\n",
            controls::readsXY.load(),controls::presses.load());
        AcquireSRWLockExclusive(&controls::fixtureGate);
        controls::fixturePad=nullptr;
        controls::fixtureFocus=nullptr;
        ReleaseSRWLockExclusive(&controls::fixtureGate);
        fprintf(log,"title input unfocused=%u eligible=%u moving_buttons=0x%04x\n",
            controls::titleBlocked.load(),controls::titleEligible.load(),controls::titleMotion.load());
        fprintf(log,"controls installed=%d level=%u/%u differing_stock_yaw=%u cursor=%u clicks=%u backs=%u\n",
            int(controls::installed.load()),controls::leveled[0].load(),controls::leveled[1].load(),
            controls::changedYaw.load(),controls::cursorSteps.load(),controls::clicks.load(),controls::backs.load());
#endif
        AcquireSRWLockExclusive(&gate);
        channel=nullptr;
        ReleaseSRWLockExclusive(&gate);
        hide();
        auto& slot=transfer.slot;
        if (slot.image) {
            const auto desc=slot.image->GetDesc();
            const auto bytes=slot.gpu->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
            std::fprintf(log,"size panel=%llux%u bytes=%llu\n",desc.Width,desc.Height,bytes);
        }
        if (slot.value && slot.fence) {
            const auto start=GetTickCount();
            while (slot.fence->GetCompletedValue()<slot.value && GetTickCount()-start<1000) Sleep(1);
            if (slot.fence->GetCompletedValue()!=slot.value) fail("drain",E_FAIL);
        }
        const auto start=GetTickCount();
        auto drain=[&](ID3D11Query* event) {
            HRESULT hr;
            while ((hr=output.context->GetData(event,nullptr,0,0))==S_FALSE && GetTickCount()-start<1000) Sleep(1);
            if (hr!=S_OK) fail("D3D11 drain",hr);
        };
        if (reading) drain(copied.Get());

        fprintf(log,"transparent totals clears=%u frames=%u\n",clears,clearFrames);
        fprintf(log,"continuity reposition=%u defers=%u\n",repositions,defers);
        fprintf(log,"overlay shown=%u hidden=%u updates=%u dashboard=%u transfers=%u rejected=%u\n",
            shown,hidden,updates,dashboardEntries,transfer.transfers,transfer.rejected);
        auto report=[&](const Timing& t,const char* name) {
            if (t.n) fprintf(log,"UI %s us n=%u mean=%.2f max=%.2f\n",name,t.n,1000*t.total/t.n,1000*t.maximum);
        };
        report(transfer.closed,"closed draws elapsed");
        report(transfer.open,"stock menu draws elapsed");
        report(transfer.captured,"captured menu draws elapsed");
        report(transfer.enqueue,"enqueue elapsed");
        publication.report(log,"panel interval");
        activePublication.report(log,"panel moving interval");
        drawToPublish.report(log,"panel draw to texture");
        interval[0].report(log,"UI closed pair interval");
        interval[1].report(log,"UI open pair interval");
        age[0].report(log,"UI closed pose age");
        age[1].report(log,"UI open pose age");
    }
};
}
