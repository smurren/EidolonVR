#pragma once
#include "interop.h"
#include <d3d11_4.h>
#include "weather.h"
#include "print.h"
#include "optics.h"
#include "stereo-visibility.h"
#include "pose-link.h"
#include "presentation.h"
#include "display-grid.h"
#include "ResetObservers.h"
#include "walk-rule.h"
#ifdef EIDOLON_GAMEPLAY
#include "desktop-evidence.h"
#endif
#include <atomic>

namespace world {
inline bool identify(const float (&clip)[2][12],tracking::Frame& frame) {
    using namespace tracking;
    if (!TryAcquireSRWLockExclusive(&lock)) return false;
    unsigned selected=count;
    bool conflictingPosition=false;
    float best=.00003f;
#ifdef EIDOLON_GAMEPLAY
    uint32_t firstUpdate=0;
    bool haveMatch=false, ambiguousUpdate=false;
#endif
    for (unsigned n=0;n<count;++n) {
        float error=0;
        for (int i=0;i<2;++i) {
            float v[12];
            std::memcpy(v,history[n].view[i],sizeof(v));
            for (int j=0;j<12;j+=4) {
                const auto& p=history[n].lens[i];
                const float delta[]={v[j]*p[0]+v[j+2]*p[2]-clip[i][j],v[j+1]*p[1]+v[j+2]*p[3]-clip[i][j+1],v[j+2]-clip[i][j+3]};
                for (float d:delta) {
                    if (!std::isfinite(d)) error=1;
                    else if (std::fabs(d)>error) error=std::fabs(d);
                }
            }
        }
#ifdef EIDOLON_GAMEPLAY
        if (error<.00003f) {
            if (haveMatch && firstUpdate!=history[n].pose.worldUpdate) ambiguousUpdate=true;
            firstUpdate=history[n].pose.worldUpdate;
            haveMatch=true;
        }
#endif
        if (error<best) { best=error; selected=n; conflictingPosition=false; }
        else if (optics::roomTracking && selected<count && error==best) {
            // Translated-world shader bases alone cannot distinguish a
            // pure lean. Never attach a different position on an exact tie.
            if(std::memcmp(history[n].pose.absolute,history[selected].pose.absolute,
                           sizeof(history[n].pose.absolute)))conflictingPosition=true;
        }
    }
    bool found=selected<count;
    if (found) {
        frame=history[selected].pose;
#ifdef EIDOLON_GAMEPLAY
        if (ambiguousUpdate) {frame.worldUpdate=0;frame.ambiguousLink=true;}
#endif
        count-=selected+1;
        if (count) std::memmove(history,history+selected+1,count*sizeof(Record));
    }
    ReleaseSRWLockExclusive(&lock);
    return found && !conflictingPosition;
}

struct TransferFrame {
    Slot slot;
    Bridge split;
    enum State { idle, ready, reading, failed, held };
    std::atomic<State> state{idle};
    tracking::Frame frame{};
    LONGLONG captureStart=0,queued=0;

    // Consumer signals after the last shared-source read. Producer never
    // uses the D3D11 context. Only it can recycle a reading slot.
    ComPtr<ID3D11Fence> released;
    UINT64 releaseValue=0;
    DWORD signalAt=0;
    ComPtr<ID3D12Fence> copied;
    UINT64 copyTicket=0;
    bool previewDone() const {
        if (!releaseValue) return true;
        const auto done=released->GetCompletedValue();
        return done!=UINT64_MAX && done>=releaseValue;
    }
    bool recyclable() const {
        if (copyTicket) {
            const auto value=copied->GetCompletedValue();
            if (value==UINT64_MAX || value<copyTicket) return false;
        }
        return previewDone();
    }
    UINT64 completed() const { return slot.fence->GetCompletedValue(); }
};

// Bound both in-flight storage and latency. The render thread takes a free
// slot first. On exhaustion, a queued read may precede the next write
// on the GPU. The worker still submits only completed pairs.
struct Capture {
    static constexpr unsigned capacity=3;
    TransferFrame frames[capacity];
    unsigned waitingReads[capacity+1]{};
    // Producer-only occupancy samples taken in the existing scan.
    // Counts are observed states, not a simultaneous cross-thread snapshot.
    unsigned occupancy[5][capacity+1]{};
    unsigned ordered=0, gpuWaits=0, previewBlocked=0;
#ifdef EIDOLON_CONTROLS
    struct Phase {
        unsigned offered=0,busy=0,readBlocked=0,ready=0;
    } phase[9]{};
    static unsigned classify(unsigned c,const tracking::Frame& image) {
        if(c==rain::fieldView) return std::abs(image.stickRX)>9000?7u:std::abs(image.stickY)>9000?6u:1u;
        return c==rain::sleeping?8u:c;
    }
#endif
    unsigned skipped=0, skippedAllPending=0, reclaimed=0, pendingReads=0, heldSkips=0;

    void offer(IDirect3DDevice9* d, IDirect3DTexture9* texture,const float (&clip)[2][12]) {
        tracking::Frame found{};
        if (!identify(clip,found)) { InterlockedIncrement(&tracking::missed); return; }
#ifdef EIDOLON_CONTROLS
        auto& group=phase[classify(unsigned(rain::screen.load()),found)];
        ++group.offered;
#endif
        TransferFrame* free=nullptr;
        TransferFrame* prior=nullptr;
        bool hasComplete=false;
        unsigned reads=0;bool pinned=false;unsigned observed[5]{};
        for (auto& frame:frames) {
            const auto state=frame.state.load();
            ++observed[state];
            if (free) continue; // finish the cheap occupancy sample only
            if (state==TransferFrame::failed) return;
            if (state==TransferFrame::held) {pinned=true;continue;}
            if (state==TransferFrame::reading) {
                if (frame.recyclable()) {
                    ++reclaimed;
                    free=&frame;
                    continue;
                }
                // The reader has already queued a signal behind its copy.
                // Never borrow a pending producer or a live D3D11 preview.
                if(frame.copyTicket && frame.completed()==frame.slot.value){
                    if(!frame.previewDone())++previewBlocked;
                    else if(!prior || prior->copyTicket>frame.copyTicket)prior=&frame;
                }
                ++pendingReads; ++reads;
                continue;
            }
            if (state==TransferFrame::idle) { free=&frame; continue; }
            hasComplete |= frame.completed()>=frame.slot.value;
        }
        for(unsigned i=0;i<_countof(observed);++i)++occupancy[i][observed[i]];
        if(!free && prior){
            // Acyclic. The old XR copy depends only on a completed write.
            // Its signal precedes this overwrite and the next producer fence.
            // Consequently both command allocators retain their old guards.
            const auto v=prior->copied->GetCompletedValue();
            if(v==UINT64_MAX || (v<prior->copyTicket &&
                FAILED(prior->slot.queue->Wait(prior->copied.Get(),prior->copyTicket)))){
                prior->slot.error=E_FAIL;
                prior->state.store(TransferFrame::failed);
                return;
            }
            if(v<prior->copyTicket)++gpuWaits;
            ++ordered;
            free=prior;
        }
        if (!free) {
            ++skipped;if(pinned)++heldSkips;
#ifdef EIDOLON_CONTROLS
            ++group.busy;
            group.ready+=hasComplete;
            group.readBlocked+=!hasComplete && reads;
#endif
            if (!hasComplete) {++skippedAllPending; ++waitingReads[reads];}
            return;
        }
        auto& slot=free->slot;
        free->frame=found;
        free->captureStart=tracking::tick();
        ComPtr<On12> on;
        if (!slot.ok(d->QueryInterface(interopId,reinterpret_cast<void**>(on.GetAddressOf())),"9on12") ||
            (!slot.gpu && !slot.create(on.Get(),free==frames?nullptr:&frames[0].slot)) ||
            !slot.capture(on.Get(),texture)) {
            free->state.store(TransferFrame::failed);
            return;
        }
        free->queued=tracking::tick();
        free->state.store(TransferFrame::ready);
    }
};

inline SRWLOCK gate=SRWLOCK_INIT;
inline Capture* consumer=nullptr;
// Query objects stay on the D3D9 thread, including release after disconnect.
inline RenderProfile renderProfile;
inline volatile LONG* arm=nullptr;
inline bool armed() { return arm && InterlockedCompareExchange(arm,1,1)==1; }
inline bool observingWorld() {
#ifdef EIDOLON_GAMEPLAY
    if (calibrateDesktopTitle && !optics::calibrated.load()) return true;
#endif
    return armed();
}
inline void connect(Capture* value) {
    AcquireSRWLockExclusive(&gate);
#ifdef EIDOLON_GAMEPLAY
    // The worker must never Release the game device's preview surface.
    previewClosing=!value;
#endif
    consumer=value;
    ReleaseSRWLockExclusive(&gate);
}

// Per-object tables for the first classic HAL device in this one-run process.
// Never write to Windows' shared COM method tables.
inline void* factoryTable[17];
inline void* deviceOriginal[119];
inline void **factoryOriginal;
inline IDirect3DDevice9* selected=nullptr;
inline std::atomic<unsigned> devices{}, lefts{}, rights{}, switches{};
inline std::atomic<HRESULT> creation{S_FALSE};

struct Candidate {
    // Identity comparisons only. Acquire live interfaces again at the RT switch.
    uintptr_t color=0, input=0;
    bool complete=false, blocked=false;
    optics::Measurement clip[2]{};
    float linear[2][12]{};
    unsigned seen=0;
};
inline Candidate candidate;
#ifdef EIDOLON_CONTROLS
struct Targets {
    D3DSURFACE_DESC depth{},scene{};
    unsigned depthMask=0,sceneMask=0;
    // Bounded inspection at actual indexed scene draws before menu routing.
    unsigned checked=0;
    // Sparse fixture-only draw census. Count R0/R1 by actual viewport.
    unsigned samples=0, indexed[2]{},tris[2]{}, probes=0, mipped=0, bias=0, lod=0, linear=0;
    unsigned full=0,half=0,small=0;
    void census(IDirect3DDevice9* d, unsigned n, bool quad=false) {
        if (renderProfile.frames%128!=64 || !controls::fixturePad || !renderProfile.worldStart) return;
        D3DVIEWPORT9 v{};
        if (FAILED(d->GetViewport(&v))) return;
        if (quad) {
            if (v.Width==eyeWidth && v.Height==height) ++full;
            else if (v.Width==eyeWidth/2 && v.Height==height/2) ++half;
            else ++small;
            return;
        }
        if (v.Width!=eyeWidth || v.Height!=height || (v.X && v.X!=eyeWidth)) return;
        const auto i=v.X/eyeWidth;
        ++indexed[i]; tris[i]+=n;
        if (indexed[i]%16) return;
        ComPtr<IDirect3DBaseTexture9> t;
        DWORD b=0,level=0,mip=0;
        if (SUCCEEDED(d->GetTexture(0,&t)) && t && t->GetLevelCount()>1 &&
            SUCCEEDED(d->GetSamplerState(0,D3DSAMP_MIPMAPLODBIAS,&b)) &&
            SUCCEEDED(d->GetSamplerState(0,D3DSAMP_MAXMIPLEVEL,&level)) &&
            SUCCEEDED(d->GetSamplerState(0,D3DSAMP_MIPFILTER,&mip))) {
            ++mipped; if (b) ++bias; if (level || t->GetLOD()) ++lod; if (mip==D3DTEXF_LINEAR) ++linear;
        }
    }
    void inspect(IDirect3DDevice9* d) {
        if ((depthMask==3 && sceneMask==3) || checked>=30000) return;
        ++checked;
        D3DVIEWPORT9 vp{};
        if (FAILED(d->GetViewport(&vp)) || vp.Y || vp.Width!=eyeWidth || vp.Height!=height ||
            (vp.X && vp.X!=eyeWidth)) return;
        unsigned bit=vp.X?2:1;
        ComPtr<IDirect3DSurface9> z,c;
        D3DSURFACE_DESC a{};
        DWORD enabled=0;
        if (!(depthMask&bit) && SUCCEEDED(d->GetRenderState(D3DRS_ZENABLE,&enabled)) && enabled &&
            SUCCEEDED(d->GetDepthStencilSurface(&z)) && z && SUCCEEDED(z->GetDesc(&a))) {
            depth=a;
            if (a.Width==width && a.Height==extent::sceneRows) depthMask|=bit;
        }
        if (!(sceneMask&bit) && SUCCEEDED(d->GetRenderTarget(0,&c)) && c && SUCCEEDED(c->GetDesc(&a)) &&
            a.Format==D3DFMT_A16B16G16R16F) {
            scene=a;
            if (a.Width==width && a.Height==extent::sceneRows) sceneMask|=bit;
        }
    }
};
inline Targets targets;
#endif

// Only the silent fixture. Match submitted quad groups to the observed emitter.
namespace drops {
struct Batch { unsigned age,live,n,stride,x,w,kind,h;float x0,y0,z0; };
inline Batch seen[512]{};
inline std::atomic<unsigned> recorded{};
inline void inspect(IDirect3DDevice9* d,UINT verts,UINT n,UINT stride,const void* data,unsigned kind){
    if(!rain::images || !n || n%2 || verts!=2*n || d!=selected)return;
    auto age=rain::eventMs.load(),count=rain::live.load(),i=recorded.load();
    if(!count || i>=_countof(seen) || age>10000 || n<80 || n>1600 || renderProfile.frames%10)return;
    D3DVIEWPORT9 vp{};if(FAILED(d->GetViewport(&vp)))return;
    Batch& b=seen[i];b={age,count,n,stride,vp.X,vp.Width,kind,0,0,0,0};
    if(data&&stride>=12)memcpy(&b.x0,data,12);
    ComPtr<IDirect3DPixelShader9> p;DWORD words[4096];UINT bytes=sizeof(words);
    if(SUCCEEDED(d->GetPixelShader(&p))&&p&&SUCCEEDED(p->GetFunction(words,&bytes))){
        b.h=2166136261u;for(unsigned j=0;j<bytes/4;j++)b.h=(b.h^words[j])*16777619u;
    }
    recorded.store(i+1);
}
inline void report(FILE* log) {
    for(unsigned i=0;i<recorded.load();i++){
        auto& b=seen[i];
        fprintf(log,"rain batch=%u %u %u %u %u %u %u %08x %.2f %.2f %.2f\n",b.age,b.live,b.n,b.stride,b.x,b.w,b.kind,b.h,b.x0,b.y0,b.z0);
    }
}
}

#include "work-probe.h"
#include "return-meter.h"
#ifdef EIDOLON_MENU
#include "menu-pass.h"
#endif

#include "state-reuse.h"
// In the title trace, c0..c3 receive the translated view-projection in
// each eye viewport before depth and shaded world draws. Observe only.
inline HRESULT WINAPI setConstants(IDirect3DDevice9* d,UINT start,const float* data,UINT count) {
    auto startCycle=work::probe(94)?cycles():0;
    auto hr=stateReuse::constants<94>(d,start,data,count);
    if(startCycle)work::api[94].add(startCycle);
    if (d==selected && !start && count==4 && SUCCEEDED(hr) && observingWorld() && !candidate.blocked) {
        optics::Measurement measured{};
        D3DVIEWPORT9 vp{};
        if (optics::measure(data,measured) && SUCCEEDED(d->GetViewport(&vp)) &&
            vp.Width==eyeWidth && vp.Height==height && !vp.Y && (vp.X==0 || vp.X==eyeWidth)) {
            const unsigned i=vp.X/eyeWidth;
            if (!candidate.seen && TryAcquireSRWLockShared(&gate)) {
                if (consumer) {
                    meter::stamp(2);
                    renderProfile.beginWorld(d);
#ifdef EIDOLON_CONTROLS
                    work::begin(); stateReuse::begin();
                    if (controls::fixturePad && renderProfile.frames%128==64) ++targets.samples;
#endif
                }
                ReleaseSRWLockShared(&gate);
            }
            candidate.clip[i]=measured;
            std::memcpy(candidate.linear[i],data,sizeof(candidate.linear[i]));
            candidate.seen|=1u<<i;
        }
    }
    return hr;
}

inline bool processed(IDirect3DSurface9* surface,ComPtr<IDirect3DTexture9>& tex) {
    D3DSURFACE_DESC desc{};
    return SUCCEEDED(surface->GetDesc(&desc)) && desc.Width==width && desc.Height==extent::sceneRows &&
           desc.Format==sourceFormat && desc.Pool==D3DPOOL_DEFAULT &&
           (desc.Usage&D3DUSAGE_RENDERTARGET) && desc.MultiSampleType==D3DMULTISAMPLE_NONE &&
           SUCCEEDED(surface->GetContainer(IID_PPV_ARGS(&tex))) && tex->GetLevelCount()==1;
}
inline void observeDraw(IDirect3DDevice9* d) {
    float c[4]{};
    #ifdef EIDOLON_CONTROLS
    if (candidate.seen) targets.census(d,0,true);
#endif
    if (candidate.blocked || FAILED(d->GetPixelShaderConstantF(11,c,1))) return;
    auto nearValue=[](float a,float b) {return std::fabs(a-b)<0.000002f;};
    bool right=nearValue(c[0],.5f+1.f/width) && nearValue(c[2],1.f-2.f/width);
    bool left=nearValue(c[0],1.f/width) && nearValue(c[2],.5f-2.f/width);
    if ((!left && !right) || !nearValue(c[1],1.f/extent::sceneRows) || !nearValue(c[3],(height-2.f)/extent::sceneRows)) return;
    ComPtr<IDirect3DSurface9> rt;
    ComPtr<IDirect3DTexture9> color;
    ComPtr<IDirect3DBaseTexture9> input;
    D3DSURFACE_DESC source{};
    if (FAILED(d->GetRenderTarget(0,&rt)) || !processed(rt.Get(),color) ||
        FAILED(d->GetTexture(0,&input)) || !input || input->GetType()!=D3DRTYPE_TEXTURE ||
        FAILED(static_cast<IDirect3DTexture9*>(input.Get())->GetLevelDesc(0,&source)) ||
        source.Format!=D3DFMT_A16B16G16R16F || source.Width!=width || source.Height!=extent::sceneRows) return;
    auto id=reinterpret_cast<uintptr_t>(color.Get()), src=reinterpret_cast<uintptr_t>(input.Get());
    if (left && !candidate.color) {
        ++lefts;
        candidate.color=id;
        candidate.input=src;
    } else if (right && !candidate.complete && candidate.color==id && candidate.input==src) {
        ++rights;
        candidate.complete=true;
    } else candidate.blocked=true;
}

#include "stream.h"
inline HRESULT WINAPI draw(IDirect3DDevice9* d,D3DPRIMITIVETYPE type,UINT first,UINT n,UINT count,
                           const void* indices,D3DFORMAT fmt,const void* data,UINT stride) {
#ifdef EIDOLON_MENU
    if (ui::active && d==selected) ui::worldDraw(d,count);
#endif
    if(rain::images)drops::inspect(d,n,count,stride,data,84);
    auto startCycle=work::probe(84)?cycles():0;
    HRESULT hr=D3D_OK;
    const bool route=candidate.seen&&d==selected&&!ui::active&&type==D3DPT_TRIANGLELIST&&
        !first&&fmt==D3DFMT_INDEX16&&n>=8&&n<=65536&&count&&count<=8192&&
        stride>=4&&stride<=128&&!(stride&3)&&n<=StreamUP::V/stride&&data&&indices&&armed()&&!previewClosing.load();
    if(route)++meter::line.up;
    if(!route||!streamUP.submit(d,n,count,indices,data,stride,hr)){
        if(route)++streamUP.fallback;
        hr=reinterpret_cast<decltype(&draw)>(deviceOriginal[84])(d,type,first,n,count,indices,fmt,data,stride);
    }
    if(startCycle)work::api[84].add(startCycle);
    if (d==selected && SUCCEEDED(hr) && type==D3DPT_TRIANGLELIST && !first && n==4 && count==2 &&
        fmt==D3DFMT_INDEX16 && stride==32 && observingWorld()) observeDraw(d);
    return hr;
}
inline HRESULT WINAPI setTarget(IDirect3DDevice9* d,DWORD index,IDirect3DSurface9* next) {
    ComPtr<IDirect3DTexture9> texture;
    if (d==selected && !index && candidate.complete && !candidate.blocked && observingWorld()) {
        ComPtr<IDirect3DSurface9> prior,back;
        if (FAILED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) || back.Get()!=next ||
            FAILED(d->GetRenderTarget(0,&prior)) || !processed(prior.Get(),texture) ||
            reinterpret_cast<uintptr_t>(texture.Get())!=candidate.color) texture.Reset();
        candidate.blocked=true;
    }
    auto startCycle=work::probe(37)?cycles():0;
    HRESULT hr=reinterpret_cast<decltype(&setTarget)>(deviceOriginal[37])(d,index,next);
    if(startCycle)work::api[37].add(startCycle);
    if (SUCCEEDED(hr) && texture) {
#ifdef EIDOLON_MENU
        ui::begin();
#endif
        ++switches;
        if (TryAcquireSRWLockShared(&gate)) {
            if (consumer && candidate.seen==3) {
                stateReuse::invalidate(); work::finish();
                renderProfile.endWorld(tracking::tick());meter::stamp(3);
                const auto order=consumer->gpuWaits,miss=consumer->skipped;
                if (optics::accept(candidate.clip)) consumer->offer(d,texture.Get(),candidate.linear);
                meter::stamp(4);
                meter::line.ordered+=consumer->gpuWaits-order;
                meter::line.busy+=consumer->skipped-miss;
            }
#ifdef EIDOLON_GAMEPLAY
            if (!consumer && calibrateDesktopTitle && candidate.seen==3 && !optics::calibrated.load())
                optics::accept(candidate.clip);
#endif
            ReleaseSRWLockShared(&gate);
        }
    }
    return hr;
}
inline HRESULT WINAPI present(IDirect3DDevice9* d,const RECT* src,const RECT* dst,HWND window,const RGNDATA* dirty) {
    if (d==selected) {stateReuse::invalidate();candidate={};}
    auto original=reinterpret_cast<decltype(&present)>(deviceOriginal[17]);
    if (d!=selected) return original(d,src,dst,window,dirty);
    meter::stamp(5);
#ifdef EIDOLON_MENU
    ui::finish(d);
#endif
#ifdef EIDOLON_GAMEPLAY
    // Retire the lockable startup target on its creating D3D9 thread.
    if (preview && (gpuPreview || previewClosing)) preview.Reset();
    if (desktopEvidence[0]) sampleDesktop(d,src,dst,window,armed());
#endif
    const bool measuring=armed();
    if((!measuring||previewClosing.load())&&streamUP.vb)streamUP.reset();
    if (!measuring && renderProfile.tried) renderProfile.reset();
    const auto cpu=measuring?RenderProfile::cpuTime():0;
    const auto before=measuring?tracking::tick():0;
    if(measuring)meter::stamp(6);
    auto hr=original(d,src,dst,window,dirty);
#ifdef EIDOLON_GAMEPLAY
    const auto afterPresent=measuring?tracking::tick():0;
    bool mirrorAttempted=false;
    lastPresent=hr;
    bool skipMirror=false;
#ifdef EIDOLON_CONTROLS
    static const bool control=GetEnvironmentVariableW(L"EIDOLONVR_OMIT_FIXTURE_MIRROR",nullptr,0)>0;
    skipMirror=control && !controls::atTitle.load() && !(controls::menuGeneration.load()&1);
#endif
    if (mirrorDesktop && !skipMirror && hr==D3D_OK && TryAcquireSRWLockShared(&gate)) {
        const auto error=GetLastError();
        const auto mirrorStart=cycles();
        if (!previewClosing && (!measuring || consumer)) mirrorAttempted=deliverDesktop(d,src,dst,window,dirty,measuring);
        if (mirrorAttempted && measuring) renderProfile.mirrorCycles.add(mirrorStart);
        ReleaseSRWLockShared(&gate);
        SetLastError(error);
    }
#endif
    const auto timing=displayGrid::read();
    const auto nLate=displayGrid::late.load(),nReset=displayGrid::resync.load(),nBypass=displayGrid::bypass.load();
    if(measuring){
        meter::line.origin=timing.origin;meter::line.period=timing.period;
        meter::stamp(7);
    }
    const auto after=measuring?tracking::tick():0;
    const auto cpuAfter=measuring?RenderProfile::cpuTime():0;
    const unsigned hz=activePresentHz.load(std::memory_order_relaxed);
    if (hz && SUCCEEDED(hr)){
        if(measuring && displayGrid::gate.pace(desktopPacer.timer,after,desktopPacer.frequency,timing))
            desktopPacer.previous=tracking::tick();
        else desktopPacer.pace(hz);
    }
    if(measuring&&SUCCEEDED(hr))meter::finish(nLate,nReset,nBypass);
    if (measuring && SUCCEEDED(hr) && TryAcquireSRWLockShared(&gate)) {
        if (consumer) {
            renderProfile.onPresent(before,after,cpu,cpuAfter,tracking::tick()
#ifdef EIDOLON_GAMEPLAY
                ,afterPresent,mirrorAttempted
#endif
            );
        }
        else if (renderProfile.tried) renderProfile.reset();
        ReleaseSRWLockShared(&gate);
    }
    return hr;
}
inline void** privateDeviceTable(IDirect3DDevice9* device);
inline void reportExtentFailure(const char* reason){
    wchar_t name[MAX_PATH]{};
    auto n=GetEnvironmentVariableW(L"EIDOLONVR_ERROR",name,MAX_PATH);
    if(n && n<MAX_PATH)if(auto f=_wfopen(name,L"wx")){fputs(reason,f);fclose(f);}
}
inline resetObservers::Binding observers{};
inline std::atomic<bool> viewportReady{false};
inline HRESULT WINAPI reset(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS* p) {
    const auto original=reinterpret_cast<decltype(&reset)>(deviceOriginal[16]);
    if (d!=selected) return original(d,p);
    viewportReady=false;
    // The local D3D9 runtime restores the float-constant entries on Reset.
    // Only reinstate our own previously installed slots on a known private table.
    const resetObservers::Snapshot owned(observers,privateDeviceTable(d));
#ifdef EIDOLON_MENU
    ui::release();
#endif
    candidate={};
#ifdef EIDOLON_GAMEPLAY
    preview.Reset();
#endif
    stateReuse::invalidate();renderProfile.reset();streamUP.reset();displayGrid::gate.next=0;
    const bool changed=p && requestedPresentHz && !presentOverrideRejected &&
        eligiblePresentation(*p) && desktopPacer.initialize();
    HRESULT hr;
    if (changed) {
        const auto requested=p->PresentationInterval;
        p->PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
        hr=original(d,p);
        p->PresentationInterval=requested;
    } else {
        hr=original(d,p);
    }
#ifdef EIDOLON_GAMEPLAY
    if (desktopEvidence[0] && p) {
        wchar_t name[MAX_PATH];
        swprintf(name,MAX_PATH,L"%ls\\device.txt",desktopEvidence);
        if (FILE* f=_wfopen(name,L"a")) {
            fprintf(f,"reset %ux%u hr=%08lx\n",p->BackBufferWidth,p->BackBufferHeight,hr);
            fclose(f);
        }
    }
#endif
    if (SUCCEEDED(hr)) {
        auto* after=d==selected ? privateDeviceTable(d) : nullptr;
        if(const char* failure=owned.finish(after,deviceOriginal)){
            reportExtentFailure(failure);
            return hr;
        }
        refreshPresentation(d,changed);
        viewportReady=p && p->BackBufferWidth==width && p->BackBufferHeight==height;
    }
    else if (changed) presentOverrideRejected=true;
    if(hr==D3DERR_OUTOFVIDEOMEMORY || hr==E_OUTOFMEMORY)reportExtentFailure("image allocation");
    return hr;
}
inline void** privateDeviceTable(IDirect3DDevice9* device) {
    if (!device) return nullptr;
    auto* table=*reinterpret_cast<void***>(device);
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(table,&region,sizeof(region)) || region.Type!=MEM_PRIVATE ||
        region.Protect!=PAGE_READWRITE ||
        reinterpret_cast<uintptr_t>(table)+sizeof(deviceOriginal)>
            reinterpret_cast<uintptr_t>(region.BaseAddress)+region.RegionSize) return nullptr;
    return table;
}
// Published once by the game thread before the title handoff.
inline ComPtr<ID3D12Device> engineDevice;
inline std::atomic<bool> deviceReady{false};
inline HRESULT WINAPI makeDevice(IDirect3D9* api,UINT adapter,D3DDEVTYPE type,HWND window,DWORD flags,
                                  D3DPRESENT_PARAMETERS* p,IDirect3DDevice9** out) {
    auto traceWindow=[&](const char* phase){
        if(!rain::itemTrial())return;
        HWND h=p&&p->hDeviceWindow?p->hDeviceWindow:window;
        RECT r{};GetClientRect(h,&r);
        if(auto f=rain::trace(L"sizes.txt")){
            fprintf(f,"%s %lu hwnd=%p client=%ldx%ld visible=%d style=%lx thread=%lu/%lu\n",phase,GetTickCount(),h,r.right,r.bottom,IsWindowVisible(h),GetWindowLongW(h,GWL_STYLE),GetWindowThreadProcessId(h,nullptr),GetCurrentThreadId());fclose(f);}
    };
    D3DCAPS9 caps{};
    if(FAILED(api->GetDeviceCaps(adapter,type,&caps)) ||
       caps.MaxTextureWidth<width || caps.MaxTextureHeight<extent::sceneRows ||
       caps.MaxTextureWidth<extent::outW() || caps.MaxTextureHeight<extent::outH()){
        reportExtentFailure("eye extent limit");
        return D3DERR_NOTAVAILABLE;
    }
    traceWindow("pre");rain::lettering::prepare();
    if(p && p->Windowed && ((p->BackBufferWidth==1920 && p->BackBufferHeight==1080) || (p->BackBufferWidth==width && p->BackBufferHeight==height)))
        watchStartup(p->hDeviceWindow?p->hDeviceWindow:window);
    const auto original=reinterpret_cast<decltype(&makeDevice)>(factoryOriginal[16]);
    bool changed=!adapter && type==D3DDEVTYPE_HAL && !selected && p && requestedPresentHz && !presentOverrideRejected &&
                 eligiblePresentation(*p) && desktopPacer.initialize();
    HRESULT hr;
    if (changed) {
        auto parameters=*p;
        parameters.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
        hr=original(api,adapter,type,window,flags,&parameters,out);
        if (SUCCEEDED(hr) && out && privateDeviceTable(*out)) {
            parameters.PresentationInterval=p->PresentationInterval;
            *p=parameters;
        } else {
            if (SUCCEEDED(hr) && out && *out) {
                (*out)->Release();
                *out=nullptr;
            }
            changed=false;
            presentOverrideRejected=true;
            hr=original(api,adapter,type,window,flags,p,out);
        }
    } else {
        hr=original(api,adapter,type,window,flags,p,out);
    }
    if(hr==D3DERR_OUTOFVIDEOMEMORY || hr==E_OUTOFMEMORY)reportExtentFailure("image allocation");
    traceWindow("post");
    creation=hr;
#ifdef EIDOLON_GAMEPLAY
    if (desktopEvidence[0] && p) {
        wchar_t name[MAX_PATH];
        swprintf(name,MAX_PATH,L"%ls\\device.txt",desktopEvidence);
        if (FILE* f=_wfopen(name,L"a")) {
            fprintf(f,"create %ux%u hr=%08lx\n",p->BackBufferWidth,p->BackBufferHeight,hr);
            fclose(f);
        }
    }
#endif
    if (SUCCEEDED(hr) && type==D3DDEVTYPE_HAL && !adapter && !selected &&
        ((p->BackBufferWidth==1920 && p->BackBufferHeight==1080) || (p->BackBufferWidth==width && p->BackBufferHeight==height)) && p->BackBufferFormat==sourceFormat) {
        // This runtime uses additional private entries past the classic ABI.
        // Intercept only its writable private dispatch, before returning the device.
        auto* deviceTable=privateDeviceTable(*out);
        if (!deviceTable) return hr;
        ComPtr<On12> on;
        if(FAILED((*out)->QueryInterface(interopId,reinterpret_cast<void**>(on.GetAddressOf()))) ||
           FAILED(on->GetD3D12Device(IID_PPV_ARGS(&engineDevice))))return hr;
        viewportReady=p->BackBufferWidth==width && p->BackBufferHeight==height;
        deviceReady.store(true);
        selected=*out;
        std::memcpy(deviceOriginal,deviceTable,sizeof(deviceOriginal));
        deviceTable[16]=reinterpret_cast<void*>(&reset);
        deviceTable[17]=reinterpret_cast<void*>(&present);
        deviceTable[37]=reinterpret_cast<void*>(&setTarget);
        deviceTable[84]=reinterpret_cast<void*>(&draw);
#ifdef EIDOLON_MENU
        deviceTable[82]=reinterpret_cast<void*>(&ui::indexed);
#endif
        work::attach(deviceTable);stateReuse::attach(deviceTable);
        deviceTable[41]=reinterpret_cast<void*>(&meter::scene);
        deviceTable[118]=reinterpret_cast<void*>(&meter::create);
        deviceTable[94]=reinterpret_cast<void*>(&setConstants);
        observers={deviceTable,reinterpret_cast<void*>(&present),reinterpret_cast<void*>(&setTarget),
                   reinterpret_cast<void*>(&draw),reinterpret_cast<void*>(&setConstants),
                   stateReuse::configured ? reinterpret_cast<void*>(&stateReuse::constants<109>) : nullptr};
        refreshPresentation(*out,changed);
        ++devices;
    }
    return hr;
}
inline bool attach(IDirect3D9* api,volatile LONG* enable,unsigned presentHz=0) {
    if (!api || factoryOriginal || !enable) return false;
    arm=enable;
    requestedPresentHz=presentHz;
    auto& table=*reinterpret_cast<void***>(api);
    factoryOriginal=table;
    std::memcpy(factoryTable,table,sizeof(factoryTable));
    factoryTable[16]=reinterpret_cast<void*>(&makeDevice);
    table=factoryTable;
    return true;
}
}
