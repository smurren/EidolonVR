#pragma once
#include "pose-link.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>

namespace world {
inline UINT64 cycles() {
    ULONG64 c=0; QueryThreadCycleTime(GetCurrentThread(),&c); return c;
}
struct Cost {
    UINT64 sum=0; unsigned n=0;
    void add(UINT64 start) { auto end=cycles(); if (start && end>=start) { sum+=end-start; ++n; } }
    double mean() const { return n ? sum/(n*1e6) : 0.; }
};
struct Timing {
    unsigned n=0;
    double total=0,squares=0,minimum=0,maximum=0;
    void add(double ms) {
        if (!n || minimum>ms) minimum=ms;
        if (!n || maximum<ms) maximum=ms;
        ++n; total+=ms; squares+=ms*ms;
    }
    void report(FILE* log,const char* name) const {
        if (!n) return;
        double mean=total/n,variance=squares/n-mean*mean;
        std::fprintf(log,"%s ms n=%u mean=%.2f min=%.2f max=%.2f sd=%.2f\n",
                     name,n,mean,minimum,maximum,std::sqrt(variance>0?variance:0));
    }
};

// Render-thread counters. All calls are within the capture lock and only the
// diagnostic worker inspects them after disconnecting.
struct RenderProfile {
    Timing presentInterval,presentWall,pacingWait,presentCpu,frameCpu,worldWall,worldCpu,worldGpu;
#ifdef EIDOLON_GAMEPLAY
    Timing runtimePresentWall,mirrorWall;
#endif
    Cost frameCycles,worldCycles,mirrorCycles;
    UINT64 lastFrame=0,startWorld=0;
    D3DCAPS9 caps{};
    DWORD owner=0;
    unsigned ownerChanges=0;
    LONGLONG previousPresent=0,worldStart=0;
    UINT64 previousCpu=0,worldCpuStart=0;
    double msPerTick=0;
    unsigned frames=0,unsupported=0,invalidGpuSpans=0;
    LONGLONG gpuIssuedAt=0;
    Microsoft::WRL::ComPtr<IDirect3DQuery9> start,end,frequency,disjoint;
    UINT64 lastEnd=0, firstHz=0;
    LONGLONG lastIssued=0,lastObserved=0;
    unsigned verified=0,highChanges=0,disjointSamples=0;
    bool tried=false,issued=false,pending=false,measureGpu=false;

    static UINT64 cpuTime() {
        FILETIME creation{},exit{},kernel{},user{};
        if (!GetThreadTimes(GetCurrentThread(),&creation,&exit,&kernel,&user)) return 0;
        auto time=[](FILETIME t) { return (UINT64(t.dwHighDateTime)<<32)|t.dwLowDateTime; };
        return time(kernel)+time(user);
    }
    bool onRenderThread() {
        if (!owner) {
            owner=GetCurrentThreadId();
            LARGE_INTEGER hz{};
            QueryPerformanceFrequency(&hz);
            msPerTick=1000./hz.QuadPart;
        }
        return owner==GetCurrentThreadId();
    }
    void beginWorld(IDirect3DDevice9* d) {
        // A serialized viewport can resume on a new render thread after
        // a stock menu transition. Never subtract CPU clocks across threads.
        if (!worldStart && owner && owner!=GetCurrentThreadId()) {
            reset(); owner=0; ++ownerChanges;
        }
        if (worldStart || !onRenderThread()) return;
        if (!caps.MaxTextureWidth) d->GetDeviceCaps(&caps);
        startWorld=cycles(); worldStart=tracking::tick();
        worldCpuStart=cpuTime();
        if (pending || frames%8 || unsupported) return;
        if (!tried) {
            tried=true;
            if (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP,&start)) ||
                FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP,&end)) ||
                FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ,&frequency)) ||
                FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT,&disjoint))) {
                ++unsupported;
                return;
            }
        }
        gpuIssuedAt=tracking::tick();
        issued=SUCCEEDED(disjoint->Issue(D3DISSUE_BEGIN)) && SUCCEEDED(start->Issue(D3DISSUE_END));
        if (!issued) ++unsupported;
    }
    void endWorld(LONGLONG now) {
        if (!worldStart || !onRenderThread()) return;
        worldCycles.add(startWorld);
        worldWall.add((now-worldStart)*msPerTick);
        const auto cpu=cpuTime();
        if (worldCpuStart && cpu>=worldCpuStart) worldCpu.add((cpu-worldCpuStart)*.0001);
        worldStart=0;
        finishGpu(true);
    }
    void finishGpu(bool measuredWorld) {
        if (!issued) return;
        issued=false;
        measureGpu=measuredWorld;
        pending=SUCCEEDED(end->Issue(D3DISSUE_END)) && SUCCEEDED(frequency->Issue(D3DISSUE_END)) &&
            SUCCEEDED(disjoint->Issue(D3DISSUE_END));
        if (!pending) ++unsupported;
    }
    void recordGpuSpan(UINT64 a,UINT64 b,UINT64 hz,double hostMs) {
        // On this D3D9On12 device the high word sometimes changes epoch.
        // A short interval is unique modulo 2^32 only within one wrap.
        const double tick=hz?1000./hz:0.;
        const double span=UINT32(b-a)*tick;
        if (!a || !b || !hz || hostMs<0 || hostMs+1.>=4294967296.*tick ||
            span<=0 || span>hostMs+1.) { ++invalidGpuSpans; return; }
        if (b-a!=UINT32(b-a)) ++highChanges;
        worldGpu.add(span);
    }
    void observeGpuSpan(UINT64 a,UINT64 b,UINT64 hz,LONGLONG observed) {
        if (!firstHz) firstHz=hz;
        const double host=(observed-gpuIssuedAt)*msPerTick;
        // The gap from the preceding end to this start must lie between
        // the non-overlapping host brackets. Never wait or flush for a sample.
        if (!hz || firstHz!=hz || !a || !b) { ++invalidGpuSpans; lastEnd=0; return; }
        if (lastEnd) {
            const double lo=(gpuIssuedAt-lastObserved)*msPerTick;
            const double hi=(observed-lastIssued)*msPerTick;
            const double tick=1000./hz, gap=UINT32(a-lastEnd)*tick;
            if (hi+1.>=4294967296.*tick || gap<lo-1. || gap+UINT32(b-a)*tick>hi+1.) {
                ++invalidGpuSpans; lastEnd=0; return;
            }
            if (a-lastEnd!=UINT32(a-lastEnd)) ++highChanges;
            ++verified;
            recordGpuSpan(a,b,hz,host);
        }
        lastEnd=b; lastIssued=gpuIssuedAt; lastObserved=observed;
    }
    void onPresent(LONGLONG before,LONGLONG after,UINT64 cpuBefore,UINT64 cpuAfter,LONGLONG returned
#ifdef EIDOLON_GAMEPLAY
                   ,LONGLONG afterPresent,bool mirrorAttempted
#endif
    ) {
        if (!onRenderThread()) return;
        frameCycles.add(lastFrame); lastFrame=cycles();
        ++frames;
        worldStart=0;
        finishGpu(false);
        presentWall.add((after-before)*msPerTick);
#ifdef EIDOLON_GAMEPLAY
        runtimePresentWall.add((afterPresent-before)*msPerTick);
        if (mirrorAttempted) mirrorWall.add((after-afterPresent)*msPerTick);
#endif
        pacingWait.add((returned-after)*msPerTick);
        if (cpuBefore && cpuAfter>=cpuBefore) presentCpu.add((cpuAfter-cpuBefore)*.0001);
        if (previousPresent) presentInterval.add((returned-previousPresent)*msPerTick);
        if (previousCpu && cpuAfter>=previousCpu) frameCpu.add((cpuAfter-previousCpu)*.0001);
        previousPresent=returned;
        previousCpu=cpuAfter;
        if (!pending) return;
        UINT64 a=0,b=0,hz=0;
        BOOL invalid=TRUE;
        const HRESULT results[]={start->GetData(&a,sizeof(a),0),end->GetData(&b,sizeof(b),0),
            frequency->GetData(&hz,sizeof(hz),0),disjoint->GetData(&invalid,sizeof(invalid),0)};
        for (auto r:results) if (FAILED(r)) { pending=false; ++unsupported; return; }
        for (auto r:results) if (r!=S_OK) return;
        pending=false;
        if (invalid) { ++disjointSamples; lastEnd=0; return; }
        if (measureGpu) {
            // A completed GPU interval must fit inside host issue-to-readback time.
            const auto observed=tracking::tick();
            observeGpuSpan(a,b,hz,observed);
        }
    }
    void reset() {
        issued=pending=tried=false;
        lastEnd=0;
        worldStart=0;
        previousPresent=0; lastFrame=0;
        previousCpu=0;
        start.Reset(); end.Reset(); frequency.Reset(); disjoint.Reset();
    }
    void report(FILE* log) const {
        std::fprintf(log,"profile frames=%u thread_handoffs=%u\n",frames,ownerChanges);
        std::fprintf(log,"cycles million/frame render=%.3f world=%.3f mirror/copy=%.3f caps=%lux%lu\n",
            frameCycles.mean(),worldCycles.mean(),mirrorCycles.mean(),caps.MaxTextureWidth,caps.MaxTextureHeight);
        presentInterval.report(log,"desktop Present interval");
        presentWall.report(log,"desktop Present elapsed");
#ifdef EIDOLON_GAMEPLAY
        runtimePresentWall.report(log,"D3D9 Present elapsed");
        mirrorWall.report(log,"desktop mirror copy elapsed");
#endif
        pacingWait.report(log,"delay after desktop runtime Present");
        presentCpu.report(log,"desktop Present render-thread CPU");
        frameCpu.report(log,"render-thread CPU per desktop frame");
        worldWall.report(log,"first eye constants to capture elapsed");
        worldCpu.report(log,"first eye constants to capture render-thread CPU");
        std::fprintf(log,"query hz=%llu verified=%u epoch_changes=%u disjoint=%u failures=%u\n",firstHz,verified,highChanges,disjointSamples,unsupported);
        if (invalidGpuSpans || unsupported) std::fprintf(log,"world GPU timestamp span unreliable (inconsistent query pairs=%u)\n",invalidGpuSpans);
        else if (worldGpu.n) worldGpu.report(log,"world GPU timestamp span (bounded low 32 bits)");
        else std::fprintf(log,"world GPU timestamp samples unavailable (query failures=%u)\n",unsupported);
    }
};
}
