#pragma once
#include "capture.h"
#include "weather.h"
#include "world-update.h"
#include "launch.h"
#ifdef EIDOLON_CONTROLS
#include <psapi.h>
#include <dxgi1_4.h>
namespace world {
inline void memorySample(FILE* log,const char* stage) {
    PROCESS_MEMORY_COUNTERS_EX p{};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p))) return;
    MEMORY_BASIC_INFORMATION m{};
    UINT64 total=0,largest=0;
    for (UINT64 pos=0;pos<0x100000000ull;) {
        if (!VirtualQuery(reinterpret_cast<void*>(uintptr_t(pos)),&m,sizeof(m))) break;
        if (m.State==MEM_FREE) { total+=m.RegionSize; if (largest<m.RegionSize) largest=m.RegionSize; }
        const UINT64 next=UINT64(uintptr_t(m.BaseAddress))+m.RegionSize;
        if (next<=pos) break;
        pos=next;
    }
    std::fprintf(log,"memory %s private=%.2f working=%.2f free=%.2f largest=%.2f MiB\n",
        stage,p.PrivateUsage/1048576.,p.WorkingSetSize/1048576.,total/1048576.,largest/1048576.);
}
}
#endif
#ifdef EIDOLON_MENU
#include "menu-overlay.h"
#ifdef EIDOLON_CONTROLS
#include "gpu-preview.h"
#include "xr-delivery.h"
#include "continuity.h"
#include "paired.h"
#include "sony.h"
#endif
#endif

#include "../native/hooks/steamvr-worker.h"
#ifdef EIDOLON_GAMEPLAY
#include "world-update.h"
#include "movement-sample.h"
#endif

namespace world {
inline bool directFrame(trial::Runtime& xr,trial::Delivery& delivery,ui::MenuOverlay& menu,
                        const ui::MenuOverlay::Presentation& p,TransferFrame* world,bool fresh,bool repainted){
    if(p.plan.count && (p.hud || p.selector || (p.panel && !menu.closureQuad) || !world))
        return xr.error("direct gameplay layer");
    if(p.plan.count)++delivery.directTargets;
    delivery.bakedParts=p.plan.count;delivery.bakedRole=menu.visible?menu.lastRole:0;
    delivery.bakedKind=p.plan.count?unsigned(menu.foreground.kind):0;
    delivery.bakedWrite=p.plan.write;delivery.bakedMask=menu.mask;delivery.bakedRefresh=repainted;
    (void)fresh;
    return true;
}
inline HANDLE dimensionsReady=nullptr;
inline void run(const wchar_t* path,HANDLE stop,HANDLE recenter,FILE* log) {
    trial::Runtime runtime(log);
    if(!runtime.open(path)){
        fputs("error OpenXR startup or frame log\n",log);
        runtime.close();
        return;
    }
    struct CloseSession {
        trial::Runtime& runtime;
        ~CloseSession(){if(runtime.loader)runtime.close();}
    } cleanup{runtime};
    SetEvent(dimensionsReady);
    while (!armed()) {
        if (WaitForSingleObject(stop,10)!=WAIT_TIMEOUT) return;

    }
    welcome::activateAtTitle();
#ifdef EIDOLON_CONTROLS
    if (!controls::installed) { std::fputs("error gameplay control sites failed authentication\n",log); return; }
    struct HudEvent {
        HANDLE value=nullptr;
        ~HudEvent() { if (value) CloseHandle(value); }
    } hud;
    if (controls::atTitle) {
        optics::roomTracking=controls::trackingTrial.load();
        wchar_t name[96]{};
        const auto n=GetEnvironmentVariableW(L"EIDOLONVR_TITLE",name,_countof(name));
        if (!n || n>=_countof(name) || !(hud.value=OpenEventW(SYNCHRONIZE,FALSE,name))) {
            std::fputs("error missing title handoff event\n",log);
            return;
        }
    }
#endif
#ifdef EIDOLON_GAMEPLAY
    if (gameplay::requested && !gameplay::currentWorld) {
        std::fputs("error gameplay world tick sites could not be authenticated\n",log);
        return;
    }
    displayGrid::Calibration calibration;
    bool comparisonStarted=false;
    bool marked=false;
    bool movementSampleDown=false;
    unsigned automaticSamples=0;
    DWORD nextInputSample=0;
    LONGLONG markedAt=0;
    unsigned markedTicks=0,markedPairs=0,linkedPairs=0,lastUpdate=0,reusedUpdates=0;
#endif
    Renderer output;
    Capture capture;
    // Keep the last unpainted world available for a UI-only refresh.
    // It remains owned until replaced or explicitly invalidated.
    TransferFrame* pristine=nullptr;
    fprintf(log,"producer capacity=%u\n",Capture::capacity);
    ui::MenuOverlay menu(log);
    trial::Predictions predictions;
    trial::Delivery delivery;
    if(!deviceReady.load() || !viewportReady.load()) {runtime.error("image viewport");return;}
    if(!runtime.bind())return;
    runtime.milestone("session and chains ready"); runtime.connectHands();
    const int adapter=runtime.adapter;
    if (adapter<0 || !output.createOnAdapter(adapter,eyeWidth,height)) {
        runtime.error("image preview",adapter);
        return;
    }
    std::fprintf(log,"OpenXR scene DXGI=%d classic devices=%u create=0x%08lx\n",
        adapter,devices.load(),creation.load());
    std::fprintf(log,"desktop swap-chain interval=0x%08lx desktop_fallback_hz=%u enabled_fallback_hz=%u\n",
                 desktopInterval.load(),requestedPresentHz,activePresentHz.load());
    std::fflush(log);
    unsigned pairs=0,invalid=0,focus=0;
    ComPtr<ID3D11DeviceContext4> timeline;
    if (GetEnvironmentVariableW(L"EIDOLONVR_SPLIT_FENCE",nullptr,0)) {
        ComPtr<ID3D11Device5> dev;
        if (SUCCEEDED(output.device.As(&dev)) && SUCCEEDED(output.context.As(&timeline))) {
            for (auto& f:capture.frames)
                if (FAILED(dev->CreateFence(0,D3D11_FENCE_FLAG_NONE,IID_PPV_ARGS(&f.released)))) timeline.Reset();
        }

    }
    if (!timeline || !extent::smallPanel()){runtime.error("preview fence or panel profile");return;}
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const double ms=1000./frequency.QuadPart;
    Cost splitCycles, submitCycles;
#ifdef EIDOLON_CONTROLS
    unsigned turning=0,straight=0,still=0;
    GpuPreview monitor;
    Timing byActivity[9],byAge[9],byFence[9];
    unsigned ambiguousLinks=0,lostLink[7]{}, links[7]{};
#endif
    Timing waitTime,atEntry,toCapture,offer,readyDelay,splitTime,toSubmit,age,interval,submitCost,cameraInterval,copyGpu;
    LONGLONG previous=0,discontinuity=0,previousCamera=0;
    unsigned stale=0;
    DWORD firstCameraThread=0;
    bool homeDown=false;
    const char* referenceReason="startup";
#ifdef EIDOLON_MENU
    if (!menu.start(runtime,output,ms)) { menu.stop(output); return; }
#endif
#ifdef EIDOLON_CONTROLS
    const auto started=tracking::tick();
    DWORD nextLean=0,memStage=0;
    const DWORD memTimes[]={3400,9130,11900,17700,55000,115000,175000,235000,295000,334000};
    const char* memNames[]={"title","walk","pause","turn","m55","m115","m175","m235","m295","m334"};
    unsigned leanSamples=0;
    constexpr BOOL (__cdecl* fixtureEnd)()=nullptr;
#endif
    rain::begin();
    connect(&capture);
    linkpad::service.start();
    while(WaitForSingleObject(stop,0)==WAIT_TIMEOUT && armed()){
        if(!runtime.poll())break;
        if(runtime.stopped){
            if(runtime.requested)break;
            calibration.reset();
            delivery.retained=false;
            discontinuity=tracking::tick();
            controls::inputReady=false;
            for(auto& old:predictions.history)old={};
            runtime.frame={};
            runtime.stopped=false;
        }
        if(!runtime.running){
            if(!runtime.waits && (tracking::tick()-started)*ms>30000){runtime.error("READY timeout");break;}
            Sleep(5);
            continue;
        }
        const bool endDown=(fixtureEnd && fixtureEnd());
        if (endDown) {
            std::fputs("Stopped by maintainer (End)\n",log);
            break;
        }
#ifdef EIDOLON_GAMEPLAY
        // The title path keeps the same renderer, tracking reference and
        // overlay alive. Begin counting gameplay only after the stock HUD.
        auto beforeWait=tracking::tick();
        if(!runtime.begin())break;
        auto received=tracking::tick();
        waitTime.add((received-beforeWait)*ms);
        LARGE_INTEGER predicted{};
        if(!runtime.check(runtime.ConvertTimeToWin32PerformanceCounterKHR(runtime.instance,
                runtime.frame.predictedDisplayTime,&predicted),"display clock"))break;
        bool playable=true;
#ifdef EIDOLON_CONTROLS
        if (controls::atTitle) {
            playable=WaitForSingleObject(hud.value,0)==WAIT_OBJECT_0;
            if (playable) {
                std::fprintf(log,"title pairs=%u overlay_updates=%u\n",pairs,menu.updates);
                controls::atTitle=false;
            }
        }
#endif
        if (gameplay::requested && playable && !marked) {
            marked=true;
            markedAt=received;
            markedTicks=gameplay::updates.completed.load();
            std::fprintf(log,"gameplay marker completed_ticks=%u\n",markedTicks);
            std::fflush(log);
        }
#endif
        if(marked && !comparisonStarted){
            comparisonStarted=true;
            calibration.reset();
            fprintf(log,"comparison frame=%u grid=%u switches=0\n",runtime.waits,1u);
        }
        const auto wasLead=calibration.lead;
        if(!runtime.visible() || !runtime.frame.shouldRender)calibration.reset();
        else calibration.publish(predicted.QuadPart,received,runtime.frame.predictedDisplayPeriod,frequency.QuadPart);
        if(calibration.lead && !wasLead){
            char label[100];
            snprintf(label,sizeof(label),"schedule QPC=%lld period=%lld lead=%lld",frequency.QuadPart,
                     calibration.period,calibration.lead);
            if(calibration.epoch<=16)runtime.milestone(label);
        }
        if(calibration.lead!=wasLead)fprintf(log,"grid calibration wait=%u lead=%lld period=%lld\n",runtime.waits,calibration.lead,runtime.frame.predictedDisplayPeriod);
        const DWORD now=GetTickCount();
#ifdef EIDOLON_CONTROLS
        if (controls::fixturePad && memStage<_countof(memTimes) && (received-started)*ms>=memTimes[memStage]) {
            memorySample(log,memNames[memStage++]);
        }
#endif
        bool valid=false;
        trial::Sample sample{};
        vr::Transform head{};
        const bool render=runtime.visible() && runtime.frame.shouldRender;
        if(render && !predictions.locate(runtime,head,sample,valid))break;
        const auto effective=runtime.changeAt;
        const bool originChanged=runtime.changeAt && runtime.frame.predictedDisplayTime>=runtime.changeAt;
        if(originChanged){
            runtime.changeAt=runtime.logOverlapUntil>runtime.frame.predictedDisplayTime?runtime.logOverlapUntil:0;
            runtime.logOverlapUntil=0;
        }
        bool focused=runtime.state==XR_SESSION_STATE_FOCUSED;
        if(!focused)++focus;
        bool home=runtime.loader && (GetAsyncKeyState(VK_HOME)&0x8000);
        if (optics::roomTracking) {
            DWORD owner=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&owner);
            home=owner==GetCurrentProcessId() && (home || (GetAsyncKeyState(VK_F3)&0x8000));
        }
        bool resetHeading=(home && !homeDown) || WaitForSingleObject(recenter,0)==WAIT_OBJECT_0;
        homeDown=home;
        const bool manual=controls::recenterRequest.exchange(false);
        resetHeading=originChanged || (focused && (manual || resetHeading));
        if(resetHeading)referenceReason=originChanged?"origin":manual?"chord":"key";
        const auto current=steamVrOrientation.Update(head.m,valid,now,resetHeading);
        valid=current.valid;
        controls::inputReady=focused && valid;
        if(runtime.usingHands){
            bool foreground=true;
            DWORD pid=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&pid);
            foreground=pid==GetCurrentProcessId();
            runtime.readHands(focused&&valid&&foreground&&!originChanged,
                              controls::menuGeneration.load());
        }
        if(valid)predictions.publish(sample,current.sequence);
        if(current.anchored){
            std::fprintf(log,"reference anchor seq=%u heading=%.2f xyz=%.4f,%.4f,%.4f scale=%.2f reason=%s\n",
                current.sequence,current.rawDegrees,current.absolute[0][3],current.absolute[1][3],
                current.absolute[2][3],optics::unitsPerMetre,referenceReason);
        }
        if(!valid || resetHeading || current.anchored){
            discontinuity=received;
            // A local heading reset keeps the same runtime space. Retain only
            // the previously submitted image and its actual pose until the
            // first new-anchor pair. Normal age and validity checks still apply.
            const bool localReset=valid && focused && resetHeading && current.anchored && !originChanged;
            if(!localReset){
                const bool eligible=delivery.retained && originChanged && valid && focused && current.anchored;
                XrPosef delta=runtime.origin;
                const bool paired=eligible && !runtime.canBridge &&
                    continuity::recover(runtime,predictions,current.sequence,effective,sample,delta,delivery.lastPose.predicted);
                delivery.retained=eligible && (runtime.canBridge || paired) && continuity::rebase(delta,delivery.views);
                if(originChanged)fprintf(log,"paired seq=%u via=%d overlap=%d q=%.6f,%.6f,%.6f,%.6f t=%.5f,%.5f,%.5f\n",
                    current.sequence,paired,runtime.overlap,delta.orientation.x,delta.orientation.y,delta.orientation.z,delta.orientation.w,
                    delta.position.x,delta.position.y,delta.position.z);
                if(originChanged)fprintf(log,"continuity origin seq=%u supported=%d retained=%d age_ms=%.2f manual=%d valid=%d focused=%d\n",
                    current.sequence,runtime.canBridge,delivery.retained,(received-delivery.sampled)*ms,manual,valid,focused);
            }
        }
        // Visible images remain eligible without focus. Only a transition out
        // of input focus suspends interaction and removes the stock panel.
        // Fixed policy for this build. No live input switches.
        const auto uiGen=menu.transfer.generation.load();
        if(uiGen!=runtime.uiGeneration || originChanged){
            runtime.uiGeneration=uiGen;
            if(++runtime.edges<=72)runtime.edge=runtime.waits;
            if(runtime.edges<=72)fprintf(runtime.detail,"boundary %u gen=%u persistent=%d origin=%d\n",runtime.waits,uiGen,false,originChanged);
        }
        if(!menu.update(runtime,output,head,valid,now,runtime.focused && !focused,current.anchored,originChanged))break;
        if (!optics::enabled.load() && optics::calibrated.load() && valid) {
            for (int i=0;i<2;++i) {
                auto p=optics::stock[i];
                std::fprintf(log,"eye=%d stock fx/fy=%.6f/%.6f center=%.6f/%.6f\n",i,p.fx,p.fy,p.ox,p.oy);
            }
            optics::enabled.store(true);
            std::fflush(log);
        }
        if (!valid) ++invalid;
        auto* newest=delivery.select(runtime,capture,predicted.QuadPart);
        if(runtime.failed)break;
        const auto splitStart=tracking::tick();
        const auto* source=newest?predictions.find(newest->frame.sequence):nullptr;
        if(newest && !pairs && controls::atTitle && !menu.visible){
            newest->slot.source.Reset();
            newest->state.store(TransferFrame::idle);
            newest=nullptr;
        }
        if(newest && (!valid || !source || newest->frame.sampled<discontinuity ||
            (splitStart-newest->frame.sampled)*ms>HmdPoseMaxAgeMs)){
            newest->slot.source.Reset();
            newest->state.store(TransferFrame::idle);
            newest=nullptr;
            ++stale;
        }

        if(!newest){
            if(pristine && !delivery.retained){
                pristine->state.store(TransferFrame::reading);pristine=nullptr;
            }
            const bool reuse=valid && delivery.retained && (splitStart-delivery.sampled)*ms<=HmdPoseMaxAgeMs;
            if(valid)++delivery.misses;
            if(reuse)++delivery.repeats;
            const auto p=menu.presentation(runtime,head,reuse?delivery.views:nullptr,delivery.lastImage.aperture,valid?sample.views.data():nullptr);
            const auto refreshed=delivery.refreshed;
            if(reuse && (!pristine || !delivery.repaint(runtime,*pristine,menu.paint,p.plan)))break;
            if(!reuse)delivery.lastPaint={};
            if(!directFrame(runtime,delivery,menu,p,reuse?pristine:nullptr,false,delivery.refreshed!=refreshed))break;
            const auto* panel=p.panel;
            if(runtime.failed || !runtime.end(reuse?&delivery.layer:nullptr,p.panel,p.hud,p.selector))break;
            delivery.record(runtime,current.sequence,nullptr,nullptr,0,splitStart,predicted.QuadPart,
                            reuse?"repeat":"empty",panel!=nullptr);
            continue;
        }
        const auto frame=newest->frame;
        const auto queued=newest->queued,captured=newest->captureStart;
        const auto index=unsigned(newest-capture.frames);
        auto& slot=newest->slot;
        auto& split=newest->split;
        const auto gpuMs=slot.copyGpuMs();
        if(gpuMs>=0.)copyGpu.add(gpuMs);
        slot.source.Reset();
        const auto splitC=cycles();
        delivery.prepare(runtime,*source);
        const auto p=menu.presentation(runtime,head,delivery.views,frame.aperture);
        if(!delivery.upload(runtime,*newest,index,*source,menu.paint,p.plan))break;
        if(pristine)pristine->state.store(TransferFrame::reading);
        pristine=newest;
        splitCycles.add(splitC);
        const auto begin=tracking::tick();
        const auto submitC=cycles();
        // Queue any preview read before publishing the held state.
        // Frame, sample and layer data used by EndFrame are worker-owned.
        const bool previewDue=mirrorDesktop && !monitor.disabled && GetTickCount()-monitor.last>=67;
        if(!previewDue){
            newest->signalAt=GetTickCount();
            newest->state.store(TransferFrame::held);
        }
        if(!directFrame(runtime,delivery,menu,p,newest,true,false))break;
        const auto* panel=p.panel;
        if(runtime.failed || !runtime.end(&delivery.layer,p.panel,p.hud,p.selector))break;
        const auto end=tracking::tick();
        submitCycles.add(submitC);
        delivery.record(runtime,current.sequence,&frame,source,queued,splitStart,predicted.QuadPart,"new",panel!=nullptr);
        // Publish a preview source only after the D3D11 signal has been queued.
        if(previewDue){
            if((!split.reader && !slot.open(output,split)) ||
               (split.reading && !split.retire(output.context.Get())) || !split.splitEyes(output,false) ||
               FAILED(timeline->Signal(newest->released.Get(),++newest->releaseValue))){
                runtime.error("preview split");
                break;
            }
            timeline->Flush();
            monitor.display(output,menu,ms);
            newest->signalAt=GetTickCount();
            newest->state.store(TransferFrame::held);
        }
#ifdef EIDOLON_GAMEPLAY
#ifdef EIDOLON_CONTROLS
        // Sparse calibration evidence from the submitted pair, including
        // both inverted game views. Never substitute the latest HMD poll.
        if (optics::roomTracking && leanSamples<1200 && (!leanSamples || LONG(now-nextLean)>=0)) {
            nextLean=now+500;
            ++leanSamples;
            const auto& a=frame.absolute;
            const auto& d=frame.displacement;
            const auto& c=frame.camera;
            const auto& o=frame.eyeOrigin;
            std::fprintf(log,"lean seq=%u update=%u yaw=%d xyz=%.4f,%.4f,%.4f ruf=%.4f,%.4f,%.4f base=%.3f,%.3f,%.3f L=%.3f,%.3f,%.3f R=%.3f,%.3f,%.3f\n",
                frame.sequence,frame.worldUpdate,int(short(frame.stock.yaw)),a[0][3],a[1][3],a[2][3],
                d[0],d[1],d[2],c[0],c[1],c[2],o[0][0],o[0][1],o[0][2],o[1][0],o[1][1],o[1][2]);
        }
#endif
        if (tracking::movementFixture) {
            DWORD focusPid=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&focusPid);
            const bool down=focusPid==GetCurrentProcessId() && (GetAsyncKeyState('K')&0x8000);
            const bool due=!nextInputSample || LONG(now-nextInputSample)>=0;
            // Native movement trials pair the existing 2 Hz input trace with
            // submitted views. Keep deterministic K markers in the fixture.
            const bool automatic=tracking::automaticMovementSamples && due && automaticSamples<600;
            const bool marker=!tracking::automaticMovementSamples && down && !movementSampleDown;
            if (automatic || (!tracking::automaticMovementSamples && (marker || due))) {
                reportMovementInput(log,frame.sequence);
                nextInputSample=now+500;
#ifdef EIDOLON_CONTROLS
                // Keep enough distinct update-linked samples in each short
                // fixture walk even when successive frames reuse an HMD pose.
                if (controls::fixturePad) nextInputSample=now+100;
#endif
                if (automatic) ++automaticSamples;
            }
#ifdef EIDOLON_CONTROLS
            if (previous && marked && frame.worldUpdate && !(controls::menuGeneration.load()&1)) {
                const bool turn=std::abs(frame.stickRX)>9000;
                auto& count=turn ? turning : (std::abs(frame.stickY)>9000 ? straight : still);
                if (count<(turn?500u:160u)) {
                    ++count;
                    std::fprintf(runtime.detail,"delivery %.2f %u %u %d %d %d %.2f %.2f predicted=%lld end_time=%lld\n",
                        (frame.entered-started)*ms,frame.worldUpdate,frame.sequence,frame.stickRX,frame.stickY,
                        int(short(frame.stock.yaw)),(end-previous)*ms,(begin-frame.sampled)*ms,source->predicted,
                        runtime.frame.predictedDisplayTime);
                }
            }
            // Silent stand-in only. Record the submitted matched pose, never
            // a later poll. Compare stock POV to both returned view origins.
            if (optics::roomTracking && controls::fixturePad && previous) {
                fprintf(log,"glass %u %.7f %u\n",frame.sequence,frame.power,unsigned(panel && panel==&menu.eyepiece));
                const auto& c=frame.camera;
                const auto& d=frame.displacement;
                const auto& a=frame.absolute;
                const auto& f=frame.forward;
                const auto& o=frame.eyeOrigin;
                std::fprintf(log,"motion %.2f %.2f %.2f %u %u %d %d %.3f %.3f %.3f %.5f %.5f %.5f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.3f %.3f %.3f %.3f %.3f %.3f\n",
                    (frame.entered-started)*ms,(end-previous)*ms,(begin-frame.sampled)*ms,
                    frame.worldUpdate,frame.sequence,int(short(frame.stock.yaw)),int(short(frame.stock.pitch)),
                    c[0],c[1],c[2],d[0],d[1],d[2],a[0][2],a[1][2],a[2][2],
                    f[0][0],f[0][1],f[0][2],f[1][0],f[1][1],f[1][2],
                    o[0][0],o[0][1],o[0][2],o[1][0],o[1][1],o[1][2]);
            }
            // Silent stand-in only. Record the submitted matched pose, never
            // the newer xrLocateViews sample. Time is relative to activation.
            if (!hud.value && controls::fixturePad && marked && previous && (frame.entered-markedAt)*ms>=33000 &&
                (frame.entered-markedAt)*ms<46000) {
                const auto& p=frame.absolute;
                const auto& f=frame.forward;
                const auto& o=frame.eyeOrigin;
                std::fprintf(log,"turn %.2f %.2f %.2f %u %u %d %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.3f %.3f %.3f %.3f %.3f %.3f\n",
                    (frame.entered-markedAt)*ms,(end-previous)*ms,(begin-frame.sampled)*ms,
                    frame.worldUpdate,frame.sequence,int(short(frame.stock.yaw)),p[0][2],p[1][2],p[2][2],
                    f[0][0],f[0][1],f[0][2],f[1][0],f[1][1],f[1][2],
                    o[0][0],o[0][1],o[0][2],o[1][0],o[1][1],o[1][2]);
            }
            if (automatic)
                std::fprintf(log,"reference seq=%u pitch=%d yaw=%d roll=%d headZ=%.5f eyeZ=%.5f,%.5f linked=%u stickY=%d\n",frame.sequence,
                    int(short(frame.stock.pitch)),int(short(frame.stock.yaw)),int(short(frame.stock.roll)),-frame.absolute[1][2],
                    frame.forward[0][2],frame.forward[1][2],frame.worldUpdate,frame.stickY);
#endif
            if ((automatic || marker) && frame.worldUpdate) {
                for (int eye=0;eye<2;++eye) {
                    const auto* o=frame.eyeOrigin[eye];
                    const auto* f=frame.forward[eye];
                    std::fprintf(log,"walk update=%u seq=%u eye=%d origin=%.3f,%.3f,%.3f forward=%.5f,%.5f,%.5f\n",
                        frame.worldUpdate,frame.sequence,eye,o[0],o[1],o[2],f[0],f[1],f[2]);
                }
                movementSampleDown=true;
            }
            if (!down) movementSampleDown=false;
        }
        if (marked) {
            ++markedPairs;
#ifdef EIDOLON_CONTROLS
            auto c=unsigned(rain::screen.load());
            ambiguousLinks+=frame.ambiguousLink; ++links[c]; if(frame.worldUpdate<=markedTicks)++lostLink[c];
            auto category=Capture::classify(c,frame);
            if(previous)byActivity[category].add((end-previous)*ms);
            byAge[category].add((begin-frame.sampled)*ms);
            byFence[category].add((splitStart-queued)*ms);
#endif
            if (frame.worldUpdate>markedTicks) {
                ++linkedPairs;
                if (lastUpdate>=frame.worldUpdate) ++reusedUpdates;
                lastUpdate=frame.worldUpdate;
            }
        }
#endif
        atEntry.add((frame.entered-frame.sampled)*ms);
        toCapture.add((captured-frame.entered)*ms);
        offer.add((queued-captured)*ms);
        readyDelay.add((splitStart-queued)*ms);
        splitTime.add((begin-splitStart)*ms);
        toSubmit.add((begin-frame.entered)*ms);
        age.add((begin-frame.sampled)*ms);
        submitCost.add((end-begin)*ms);
        if (previous) interval.add((end-previous)*ms);
        if (previousCamera && frame.entered>previousCamera)
            cameraInterval.add((frame.entered-previousCamera)*ms);
        previousCamera=frame.entered;
#ifdef EIDOLON_MENU
        const unsigned mode=menu.transfer.generation.load()&1;
        menu.age[mode].add((begin-frame.sampled)*ms);
        if (previous) menu.interval[mode].add((end-previous)*ms);
#endif
        previous=end;
        if (++pairs==1) {
            firstCameraThread=frame.cameraThread;
            std::fprintf(log,"XR projection render_seq=%u latest_seq=%u age_ms=%.2f\n",
                frame.sequence,current.sequence,(begin-frame.sampled)*ms);
            for (int i=0;i<2;++i) {
                auto p=optics::firstPair[i].lens;
                std::fprintf(log,"eye=%d verified fx/fy=%.6f/%.6f center=%.6f/%.6f\n",i,p.fx,p.fy,p.ox,p.oy);
            }
            std::fprintf(log,"world %ux%u BGRA8 -> %ux%u BGRA8_SRGB XR projection views=2\n",width,height,eyeWidth,height);
            std::fflush(log);
        }
    }
    controls::inputReady=false;
    runtime.readHands(false);
    linkpad::service.finish(log);
    fprintf(log,"bridge mode=%u polls=%u changes=%u invalid=%u\n",unsigned(linkpad::mode()),linkpad::polls.load(),linkpad::changes.load(),linkpad::invalid.load());
    if(splitpad::enabled())fprintf(log,"xr-actions ownership switches=%u cancelled=%u pauses=%u conventional=%u motion=%u owner=%u\n",
        splitpad::choice.switches.load(),splitpad::choice.cancelled.load(),splitpad::choice.pauses.load(),
        splitpad::choice.conventionalClaims.load(),splitpad::choice.motionClaims.load(),
        unsigned(splitpad::choice.published.load()));
    connect(nullptr);
    fprintf(log,"direct retention heldSkips=%u totalSkips=%u\n",capture.heldSkips,capture.skipped);
    fprintf(log,"direct composition atlas=%u drawn=%u parts=%u targets=%u fresh=%u refreshed=%u repeatClosures=%u\n",
        menu.paint.writes,menu.paint.draws,menu.paint.parts,delivery.directTargets,delivery.directUploads,delivery.refreshed,delivery.directClosures);
    if(runtime.frameOpen)runtime.end(nullptr,nullptr);
    if(runtime.running && !runtime.failed)runtime.request();
    fprintf(log,"XR delivered=%u missed=%u repeats=%u pending=%u recovered=%u superseded=%u\n",
        delivery.submitted,delivery.misses,delivery.repeats,delivery.late,delivery.saved,delivery.superseded);
    for (auto& f:capture.frames) if(f.split.reading && !f.split.retire(output.context.Get()))
        std::fputs("error draining read fence\n",log);
    std::fprintf(log,"split fence=%d reclaimed=%u pending_checks=%u\n",int(bool(timeline)),capture.reclaimed,capture.pendingReads);
    fprintf(log,"pulse walking observed=%u player=%u checked=%u agree=%u retained=%u zero=%u failed=%u different=%u\n",stride::observed.load(),stride::player.load(),stride::checked.load(),stride::agree.load(),stride::retained.load(),stride::onset.load(),stride::failed.load(),stride::depart.load());
    displayGrid::write({});
    fprintf(log,"cadence median=%lld period=%lld waits=%u late=%u resync=%u bypass=%u switches=%u\n",
        calibration.lead,calibration.period,displayGrid::waits.load(),displayGrid::late.load(),
        displayGrid::resync.load(),displayGrid::bypass.load(),0u);
    const auto count=displayGrid::eventCount.load();
    if(auto trace=delivery.trace){
        (void)trace;
        wchar_t dir[MAX_PATH]{};
        if(GetEnvironmentVariableW(L"EIDOLONVR_DESKTOP_EVIDENCE",dir,MAX_PATH)&&wcslen(dir)<MAX_PATH-30){
            wcscat(dir,L"\\schedule.csv");
            if(auto f=_wfopen(dir,L"wx")){
                fprintf(f,"start_ms,goal_ms,reset,late\n");
                for(unsigned n=0;n<count;n++){
                    const auto& r=displayGrid::events[n];
                    fprintf(f,"%.4f,%.4f,%u,%u\n",(r.at-delivery.epoch)*ms,(r.goal-delivery.epoch)*ms,r.reset,r.late);
                }
                fclose(f);
            }
        }
    }
    fprintf(log,"upload calls=%u groupedSize=%u larger=%u wraps=%u fallback=%u errors=%u\n",
        streamUP.calls.load(),streamUP.groups.load(),streamUP.large.load(),streamUP.wraps.load(),
        streamUP.fallback.load(),streamUP.errors.load());
    fprintf(log,"reuse ordered=%u gpuWaits=%u previewBlocked=%u\n",capture.ordered,capture.gpuWaits,capture.previewBlocked);
    work::report(log);
    rain::dump(desktopEvidence,log); drops::report(log);
    fprintf(log,"constants vs=%llu ps=%llu disagree=%u blocks=%u\n",stateReuse::vertexHits,stateReuse::pixelHits,stateReuse::disagree,stateReuse::blocks);
    for(auto& f:capture.frames){
        auto& q=f.split.gpuTime;
        if(q.count) {
            Timing t;
            for(unsigned i=0;i<q.count;i++)t.add(q.samples[i]);
            t.report(log,"GPU eye split");
            fprintf(log,"GPU split rejected=%u\n",q.rejected);
        }
    }
#ifdef EIDOLON_CONTROLS
    gpuPreview=false;
    for(unsigned i=0;i<9;i++){
        const auto& pressure=capture.phase[i];
        if(pressure.offered)fprintf(log,"phase %u offered=%u busy=%u ready=%u pending_with_read=%u\n",
            i,pressure.offered,pressure.busy,pressure.ready,pressure.readBlocked);
        char label[40];snprintf(label,sizeof(label),"phase %u interval",i);byActivity[i].report(log,label);
        snprintf(label,sizeof(label),"phase %u age",i);byAge[i].report(log,label);
        snprintf(label,sizeof(label),"phase %u observed",i);byFence[i].report(log,label);
    }
    fprintf(log,"pressure busy_ready=%u",capture.skipped-capture.skippedAllPending);
    for(unsigned i=0;i<=Capture::capacity;++i)fprintf(log," reads_%u=%u",i,capture.waitingReads[i]);
    fputc('\n',log);
    const char* stateNames[]={"idle","ready","reading","failed","held"};
    for(unsigned i=0;i<_countof(stateNames);++i){
        fprintf(log,"producer occupancy %s",stateNames[i]);
        for(unsigned j=0;j<=Capture::capacity;++j)fprintf(log," %u=%u",j,capture.occupancy[i][j]);
        fputc('\n',log);
    }
    monitor.elapsed.report(log,"single preview draw and present");
    fprintf(log,"gpu preview shown=%u ui=%u skips=%u hr=%08lx cycles=%.3f M/copy\n",monitor.shown,monitor.withUI,monitor.skips,monitor.failure,monitor.cpu.mean());
    fprintf(log,"ambiguous submitted orientation matches=%u\n",ambiguousLinks);
    for(unsigned i=0;i<7;i++)fprintf(log,"hud mode=%u pairs=%u unlinked=%u\n",i,links[i],lostLink[i]);
    std::fprintf(log,"preview creates=%u resizes=%u request=%ux%u client=%ux%u\n",
        extent::windowCreates.load(),extent::windowFits.load(),extent::outerW.load(),extent::outerH.load(),extent::clientW.load(),extent::clientH.load());
    std::fprintf(log,"size overrides=%u depth=%ux%u fmt=%u eyes=%u scene=%ux%u fmt=%u eyes=%u checks=%u mirror=%u errors=%u\n",
        extent::overrides.load(),targets.depth.Width,targets.depth.Height,unsigned(targets.depth.Format),targets.depthMask,
        targets.scene.Width,targets.scene.Height,unsigned(targets.scene.Format),targets.sceneMask,targets.checked,mirrorFrames,mirrorErrors);
    std::fprintf(log,"preview scaled=%u fallback=%u\n",scaledFrames,scaleErrors);
    if (controls::fixturePad) std::fprintf(log,"census frames=%u draws=%u/%u tris=%u/%u full_half_other=%u/%u/%u mipped=%u nonzero_bias=%u lod=%u linear=%u\n",
        targets.samples,targets.indexed[0],targets.indexed[1],targets.tris[0],targets.tris[1],
        targets.full,targets.half,targets.small,targets.mipped,targets.bias,targets.lod,targets.linear);
    for (auto& f:capture.frames) if (f.slot.image) {
        auto desc=f.slot.image->GetDesc();
        auto bytes=f.slot.gpu->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
        const auto index=unsigned(&f-capture.frames);
        std::fprintf(log,"size slot=%llux%u bytes=%llu copies=%llu sleeps=%u index=%u selected=%u\n",
            desc.Width,desc.Height,bytes,f.slot.value,f.split.sleeps,index,delivery.selectedBySlot[index]);
        if(!index){
            // Descriptor-only sizing, no lower-resolution allocation or run.
            constexpr unsigned sizes[][2]={{2880,3240},{2400,2700},{1920,2160},{1440,1620}};
            for(const auto& size:sizes){
                auto alternative=desc;alternative.Width=2*size[0];alternative.Height=size[1];
                const auto allocation=f.slot.gpu->GetResourceAllocationInfo(0,1,&alternative).SizeInBytes;
                fprintf(log,"slot estimate %llux%u bytes=%llu\n",alternative.Width,alternative.Height,allocation);
            }
        }
    }
    memorySample(log,"stop");
    // Sample once after production has disconnected. DXGI usage includes
    // the game and all graphics resources in this process, not just slots.
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> adapterBudget;
    ComPtr<IDXGIAdapter3> budget;
    if(SUCCEEDED(output.device.As(&dx)) && SUCCEEDED(dx->GetAdapter(&adapterBudget)) &&
       SUCCEEDED(adapterBudget.As(&budget))){
        for(auto segment:{DXGI_MEMORY_SEGMENT_GROUP_LOCAL,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL}){
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if(SUCCEEDED(budget->QueryVideoMemoryInfo(0,segment,&info)))
                fprintf(log,"video memory stop segment=%u usage=%llu budget=%llu reservation=%llu\n",
                    unsigned(segment),info.CurrentUsage,info.Budget,info.CurrentReservation);
        }
    }
#endif
#ifdef EIDOLON_MENU
    menu.stop(output);
    runtime.close();
    runtime.loader=nullptr;
    fprintf(log,"movies max=%u offscreen=%u multi=%u mismatch=%u state=%u blits=%u\n",ui::highWater,ui::offscreen,ui::multi,ui::mismatch,ui::stateRejects,ui::rejectedBlit);
#endif
    optics::enabled.store(false);
#ifdef EIDOLON_GAMEPLAY
    if (gameplay::requested) {
        const auto ticks=gameplay::updates.completed.load();
        const auto seconds=marked ? (tracking::tick()-markedAt)*ms/1000. : 0.;
        std::fprintf(log,"gameplay ticks=%u world_changes=%u nested_ticks=%u other_thread_calls=%u "
                         "coherent=%u mixed=%u no_tick=%u\n",
            ticks,gameplay::updates.changes.load(),gameplay::updates.nested.load(),
            gameplay::updates.foreign.load(),gameplay::coherent.load(),gameplay::mixed.load(),gameplay::missing.load());
        std::fprintf(log,"gameplay phase marked=%u post_ticks=%u post_pairs=%u linked_pairs=%u reused_updates=%u seconds=%.2f\n",
            unsigned(marked),marked ? ticks-markedTicks : 0,markedPairs,linkedPairs,reusedUpdates,seconds);
    }
#endif
    std::fprintf(log,"view records=%ld unreadable=%ld unmatched=%ld stale_or_discontinuous=%u\n",
                 tracking::recorded,tracking::unreadable,tracking::missed,stale);
    atEntry.report(log,"pose sample to camera");
    toCapture.report(log,"camera to capture");
    offer.report(log,"copy enqueue");
    readyDelay.report(log,"enqueue to observed fence (includes polling)");
    copyGpu.report(log,"D3D12 copy GPU timestamp span");
    splitTime.report(log,"XR acquire copy and release");
    toSubmit.report(log,"camera to Submit");
    age.report(log,"pose sample to Submit");
    submitCost.report(log,"xrEndFrame");
    interval.report(log,"accepted pair interval");
    cameraInterval.report(log,"camera entry interval for accepted pairs");
    const auto allCameras=tracking::cadenceSnapshot();
    if (allCameras.intervals) {
        std::fprintf(log,"completed stereo camera interval ms n=%u mean=%.2f min=%.2f max=%.2f\n",
            allCameras.intervals,allCameras.total*ms/allCameras.intervals,allCameras.minimum*ms,allCameras.maximum*ms);
    }
    const auto engine=tracking::engineClockSnapshot();
    std::fprintf(log,"engine clock available=%d samples=%u consecutive=%u skipped=%llu duplicates=%u invalid=%u fixed=%u\n",
        tracking::engineImage!=0,engine.samples,engine.pairedIntervals,engine.skipped,engine.duplicates,engine.invalid,engine.fixed);
    if (engine.pairedIntervals && engine.wallTicks) {
        const double wall=engine.wallTicks*ms/1000.;
        std::fprintf(log,"engine clock wall_s=%.3f clock_s=%.3f summed_update_s=%.3f updates_hz=%.2f delta_ms=%.3f min=%.3f max=%.3f scale=%.4f\n",
            wall,engine.elapsed,engine.updateTime,engine.pairedIntervals/wall,
            1000.*engine.updateTime/engine.pairedIntervals,1000.*engine.minDelta,1000.*engine.maxDelta,engine.updateTime/wall);
    }
    waitTime.report(log,"xrWaitFrame");
    std::fprintf(log,"cycles million/pair split=%.3f submit=%.3f\n",splitCycles.mean(),submitCycles.mean());
#ifdef EIDOLON_GAMEPLAY
    if (gameplay::updates.completed.load()) std::fprintf(log,"cycles million/tick world_update=%.3f\n",
        gameplay::updates.cycles.load()/(gameplay::updates.completed.load()*1e6));
#endif
    meter::save(log,delivery.epoch,ms);
    renderProfile.report(log);
    fprintf(log,"camera thread=%lu D3D9 render thread=%lu\n",firstCameraThread,renderProfile.owner);
    std::fprintf(log,"projection inspected=%u built=%u matched=%u rejected=%u\n",
        optics::inspected,optics::built.load(),optics::matched.load(),optics::rejected.load());
    fprintf(log,"residual views=%u\n",precision::applied.load());
    fprintf(log,"stereo projections=%u pairs=%u invalid=%u state_conflicts=%u\n",
        stereoVisibility::projections.load(),stereoVisibility::independent.load(),
        stereoVisibility::invalid.load(),stereoVisibility::unsafeState.load());
    if(stereoVisibility::invalid.load()||stereoVisibility::unsafeState.load()||!stereoVisibility::independent.load())
        fputs("error stereo visibility contract\n",log);
    fprintf(log,"stock pairs withheld=%u inactive_latches=%u stale=%u\n",
        optics::bypassed.load(),optics::inactiveCameras.load(),stale);
    // Allow a pair of in-flight desktop views at handoff. Afterwards, a
    // stock fallback must be accounted for by unavailable camera latches.
    if(optics::bypassed.load()>optics::inactiveCameras.load()+2)
        fputs("error unexpected stock projections during XR tracking\n",log);
    if (!pairs && optics::inspected) for (int i=0;i<2;++i) {
        const auto p=optics::lastObserved[i];
        std::fprintf(log,"eye=%d last fx/fy=%.6f/%.6f center=%.6f/%.6f\n",i,p.fx,p.fy,p.ox,p.oy);
    }
    for (auto& frame:capture.frames) {
        auto& slot=frame.slot;
        if (slot.fence && slot.value &&
            !frame.split.wait([&] {const auto value=frame.completed();return value==UINT64_MAX?E_FAIL:value>=slot.value?S_OK:S_FALSE;},"drain"))
            std::fputs("error draining copy\n",log);
    }
#ifdef EIDOLON_CONTROLS
    if (fixtureEnd) memorySample(log,"drained");
#endif
    std::fprintf(log,"draws L=%u R=%u switch=%u busy=%u pairs=%u invalid=%u focus=%u superseded=%u busy_all_fences_pending=%u\n",
        lefts.load(),rights.load(),switches.load(),capture.skipped,pairs,invalid,focus,delivery.superseded,capture.skippedAllPending);
    if (!pairs) std::fputs("error no accepted world pairs\n",log);
    launch::report(log);
    const float unavailable[3][4]{};
    steamVrOrientation.Update(unavailable,false,GetTickCount(),false);
}
}
