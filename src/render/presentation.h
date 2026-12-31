#pragma once
#include "frame-profile.h"
#include <atomic>

namespace world {
inline bool eligiblePresentation(const D3DPRESENT_PARAMETERS& p) {
    return p.Windowed && p.SwapEffect==D3DSWAPEFFECT_COPY &&
           p.BackBufferCount==1 && p.BackBufferWidth==width && p.BackBufferHeight==height &&
           p.BackBufferFormat==D3DFMT_A8R8G8B8 &&
           p.MultiSampleType==D3DMULTISAMPLE_NONE && (p.Flags&D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) &&
           (p.PresentationInterval==D3DPRESENT_INTERVAL_ONE ||
            p.PresentationInterval==D3DPRESENT_INTERVAL_DEFAULT);
}

struct DesktopPacer {
    static constexpr unsigned defaultHz=60;
    HANDLE timer=nullptr;
    LONGLONG frequency=0,previous=0;
    ~DesktopPacer() { if (timer) CloseHandle(timer); }
    bool initialize() {
        if (timer) return true;
        LARGE_INTEGER hz{};
        if (!QueryPerformanceFrequency(&hz)) return false;
        // Per-timer precision. No process or system timer-resolution change.
        constexpr DWORD highResolution=0x2;
        timer=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if (!timer) return false;
        frequency=hz.QuadPart;
        return true;
    }
    void pace(unsigned hz) {
        auto now=tracking::tick();
        if (previous) {
            const auto deadline=previous+(frequency+hz-1)/hz;
            const auto left=deadline-now;
            if (left>0) {
                LARGE_INTEGER due{};
                due.QuadPart=-(left*10000000+frequency-1)/frequency;
                if (!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE) ||
                    WaitForSingleObject(timer,50)!=WAIT_OBJECT_0) {
                    now=tracking::tick();
                    const auto remaining=deadline-now;
                    if (remaining>0) Sleep(static_cast<DWORD>((remaining*1000+frequency-1)/frequency));
                }
            }
        }
        previous=tracking::tick();
    }
};

inline bool effectivePresentation(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS& p) {
    Microsoft::WRL::ComPtr<IDirect3DSwapChain9> swap;
    return SUCCEEDED(d->GetSwapChain(0,&swap)) && SUCCEEDED(swap->GetPresentParameters(&p));
}

inline DesktopPacer desktopPacer;
// Zero requests the stock presentation path. Rates are set once at factory
// admission. Reset can decline the override without changing the ceiling.
inline unsigned requestedPresentHz=0;
inline bool presentOverrideRejected=false;
inline std::atomic<unsigned> activePresentHz{0};
inline std::atomic<DWORD> desktopInterval{0xffffffffu};
inline void refreshPresentation(IDirect3DDevice9* d,bool changed) {
    D3DPRESENT_PARAMETERS p{};
    const bool known=effectivePresentation(d,p);
    desktopInterval=known?p.PresentationInterval:0xffffffffu;
    // Bound the experiment even if the runtime cannot report its effective mode.
    activePresentHz=changed?requestedPresentHz:0;
    desktopPacer.previous=0;
}
}
