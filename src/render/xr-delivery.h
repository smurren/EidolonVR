#pragma once
#include "xr-copy.h"
namespace trial {
// Non-blocking producer. Wait once on an already queued image only when no
// completed candidate exists. Never block the runtime queue on late work.
struct Delivery {
    Copy readers[world::Capture::capacity],redraw[2];
    PaintPlan lastPaint{};
    unsigned refreshed=0,directTargets=0,directUploads=0,directClosures=0;
    unsigned forced=0,bakedParts=0,bakedRole=0,bakedKind=0,bakedWrite=0,bakedMask=0;
    bool bakedRefresh=false;
    XrCompositionLayerProjection layer{};
    XrCompositionLayerProjectionView views[2]{};
    bool retained=false;
    tracking::Frame lastImage{};
    Sample lastPose{};
    LONGLONG lastQueued=0,sampled=0,lastDequeued=0;
    unsigned misses=0,repeats=0,saved=0,late=0,superseded=0,stale=0;
    unsigned submitted=0,selectedBySlot[world::Capture::capacity]{};
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,2,TIMER_MODIFY_STATE|SYNCHRONIZE);
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    FILE* trace=nullptr;
    LONGLONG epoch=0;
    double ms=0;
    bool budget=true;
    Delivery(){
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        ms=1000./freq.QuadPart;
        epoch=tracking::tick();
        wchar_t dir[MAX_PATH]{};
        if(GetEnvironmentVariableW(L"EIDOLONVR_DESKTOP_EVIDENCE",dir,MAX_PATH) && wcslen(dir)<MAX_PATH-18){
            wcscat(dir,L"\\xr-frames.csv");
            trace=_wfopen(dir,L"wx");
            if(trace)fputs("frame,display_ns,period_ns,render,state,located,render_seq,render_prediction_ns,update,rx,yaw,enqueued_ms,selected_ms,end_ms,deadline_ms,kind,quad,baked_parts,baked_role,baked_kind,baked_write,baked_mask,baked_refresh\n",trace);
        }
    }
    ~Delivery(){
        if(trace)fclose(trace);
        if(timer)CloseHandle(timer);
        if(event)CloseHandle(event);
    }
    bool waitPending(Runtime& xr,world::TransferFrame& candidate,LONGLONG deadline){
        const auto room=(deadline-tracking::tick())*ms-2.0;
        const double limit=std::min(1.5,std::min(room,xr.frame.predictedDisplayPeriod/5000000.));
        if(limit<.10 || !timer || !event || !budget)return false;
        auto& slot=candidate.slot;
        LARGE_INTEGER due{};
        due.QuadPart=-LONGLONG(limit*10000.);
        if(!ResetEvent(event) || !SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE) ||
           FAILED(slot.fence->SetEventOnCompletion(slot.value,event)))return false;
        HANDLE events[]={event,timer};
        WaitForMultipleObjects(2,events,FALSE,3);
        return direct::done(slot.fence.Get(),slot.value);
    }
    world::TransferFrame* select(Runtime& xr,world::Capture& capture,LONGLONG deadline){
        using Frame=world::TransferFrame;
        Frame* best=nullptr;
        Frame* pending=nullptr;
        auto scan=[&](){
            best=pending=nullptr;
            for(auto& item:capture.frames){
                const auto state=item.state.load();
                if(state==Frame::failed){xr.error("world capture",item.slot.error);return false;}
                if(state!=Frame::ready)continue;
                const auto value=item.completed();
                if(value==UINT64_MAX || (value<item.slot.value && (tracking::tick()-item.queued)*ms>1000)){
                    xr.error("producer timeout or removal");
                    return false;
                }
                if(value<item.slot.value){
                    if(item.queued<=lastDequeued)continue;
                    if(!pending || pending->queued>item.queued)pending=&item;
                    continue;
                }
                if(item.queued<=lastDequeued || (best && best->queued>item.queued)){
                    item.slot.source.Reset();
                    item.state.store(Frame::idle);
                    ++superseded;
                }else{
                    if(best){
                        best->slot.source.Reset();
                        best->state.store(Frame::idle);
                        ++superseded;
                    }
                    best=&item;
                }
            }
            return true;
        };
        if(!scan())return nullptr;
        if(!best && pending){
            ++late;
            if(waitPending(xr,*pending,deadline)){
                ++saved;
                if(!scan())return nullptr;
            }
        }
        if(best)lastDequeued=best->queued;
        return best;
    }
    void prepare(Runtime& xr,const Sample& sample){
        for(unsigned i=0;i<2;++i){
            auto& v=views[i];
            v.type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            v.pose=sample.views[i].pose;
            v.fov=sample.views[i].fov;
            v.subImage=xr.chains[i].region;
        }
        layer={XR_TYPE_COMPOSITION_LAYER_PROJECTION,nullptr,0,xr.space,2,views};
    }
    bool upload(Runtime& xr,world::TransferFrame& item,unsigned index,const Sample& sample,
                EyePaint& paint,const PaintPlan& plan){
        auto& copy=readers[index];
        if(!copy.issue(xr,item.slot,0,2,item.frame.aperture,&paint,&plan,views))return false;
        item.copied=xr.finished;item.copyTicket=copy.value;
        lastPaint=plan;directUploads+=plan.count!=0;
        retained=true;
        lastImage=item.frame;
        lastPose=sample;
        lastQueued=item.queued;
        sampled=item.frame.sampled;
        ++submitted;++selectedBySlot[index];
        return true;
    }
    bool repaint(Runtime& xr,world::TransferFrame& item,EyePaint& paint,const PaintPlan& plan){
        if(plan.same(lastPaint))return true;
        if(item.state!=world::TransferFrame::held)return xr.error("repeat pristine owner");
        for(auto& copy:redraw){
            if(!direct::done(xr.finished.Get(),copy.value))continue;
            if(!copy.issue(xr,item.slot,0,2,lastImage.aperture,&paint,&plan,views))return false;
            item.copied=xr.finished;item.copyTicket=copy.value;
            ++refreshed;directClosures+=!plan.count && lastPaint.count;
            lastPaint=plan;
            return true;
        }
        return xr.error("repeat frame command lists occupied");
    }
    void record(Runtime& xr,unsigned sequence,const tracking::Frame* image,const Sample* sample,
                LONGLONG queued,LONGLONG picked,LONGLONG deadline,const char* kind,bool quad){
        if(!trace)return;
        if(!strcmp(kind,"repeat")){
            image=&lastImage;
            sample=&lastPose;
            queued=lastQueued;
        }
        fprintf(trace,"%u,%lld,%lld,%u,%d,%u,%u,%lld,%u,%d,%d,%.3f,%.3f,%.3f,%.3f,%s,%d,%u,%u,%u,%u,%u,%d\n",
                xr.waits,xr.frame.predictedDisplayTime,xr.frame.predictedDisplayPeriod,xr.frame.shouldRender,
                int(xr.state),sequence,image?image->sequence:0,sample?sample->predicted:0,image?image->worldUpdate:0,
                image?image->stickRX:0,image?int(short(image->stock.yaw)):0,queued?(queued-epoch)*ms:0.,
                (picked-epoch)*ms,(tracking::tick()-epoch)*ms,(deadline-epoch)*ms,kind,quad,bakedParts,bakedRole,bakedKind,bakedWrite,bakedMask,bakedRefresh);
    }
};
}
