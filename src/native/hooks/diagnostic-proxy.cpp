// Reuse the accepted implementation unchanged, including stock COM objects and host admission.
#define ProxyCreate9 StockProxyCreate9
#define ProxyBeginEvent StockProxyBeginEvent
#define ProxyEndEvent StockProxyEndEvent
#define ProxySetOptions StockProxySetOptions
#include "../../d3d9-proxy/proxy.cpp"
#undef ProxyCreate9
#undef ProxyBeginEvent
#undef ProxyEndEvent
#undef ProxySetOptions
#include "getter.h"
#include "FactoryCaller.h"
#include "stereo-boundary.h"
#include "steamvr-worker.h"
#ifdef EIDOLON_WORLD
#include "../../render/capture.h"
#ifdef EIDOLON_CONTROLS
#include "../../render/gameplay-controls.h"
#endif
#endif
#ifdef EIDOLON_GAMEPLAY
#include "../../render/world-update.h"
extern "C" {
extern void* worldTickOriginal;
void WorldTickThunk();
}
#endif

namespace {
INIT_ONCE mappingOnce = INIT_ONCE_STATIC_INIT;
GetterEvidence* diagnostic = nullptr;
YawEvidence* yaw = nullptr;
OuterEvidence* outer = nullptr;
OuterYawSample* trackingSamples = nullptr;
volatile LONG attempt = 0;
INIT_ONCE traceOnce = INIT_ONCE_STATIC_INIT;
Dispatch traceDispatch{};
std::atomic<bool> traceReady{false};

BOOL CALLBACK OpenTraceLayer(PINIT_ONCE, PVOID, PVOID*) noexcept {
    wchar_t path[MAX_PATH], full[MAX_PATH], loaded[MAX_PATH];
    const DWORD size = GetEnvironmentVariableW(L"EIDOLONVR_TRACE_D3D9", path, _countof(path));
    if (!size || size >= _countof(path) || path[1] != L':' || path[2] != L'\\' ||
        GetFullPathNameW(path, _countof(full), full, nullptr) != size || std::wcscmp(path, full))
        return TRUE;
    HMODULE layer = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!layer) return TRUE;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&traceDispatch), &self);
    const auto length = GetModuleFileNameW(layer, loaded, _countof(loaded));
    if (self && self != layer && length && length < _countof(loaded) &&
        CompareStringOrdinal(path, -1, loaded, -1, TRUE) == CSTR_EQUAL) {
        InitReport report{};
        Dispatch candidate{
            Resolve<decltype(traceDispatch.create9)>(layer, "Direct3DCreate9", report),
            Resolve<decltype(traceDispatch.beginEvent)>(layer, "D3DPERF_BeginEvent", report),
            Resolve<decltype(traceDispatch.endEvent)>(layer, "D3DPERF_EndEvent", report),
            Resolve<decltype(traceDispatch.setOptions)>(layer, "D3DPERF_SetOptions", report)
        };
        HMODULE pinned = nullptr;
        if (candidate.create9 && candidate.beginEvent && candidate.endEvent && candidate.setOptions &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                               reinterpret_cast<LPCWSTR>(layer), &pinned))
            traceDispatch = candidate;
    }
    FreeLibrary(layer);
    return TRUE;
}

const Dispatch& TraceLayer() noexcept {
    if (!traceReady.load(std::memory_order_acquire)) {
        const DWORD error = GetLastError();
        InitOnceExecuteOnce(&traceOnce, OpenTraceLayer, nullptr, nullptr);
        traceReady.store(true, std::memory_order_release);
        SetLastError(error);
    }
    return traceDispatch;
}

void StartupStage(const char* stage,DWORD code=0) noexcept {
    const DWORD saved=GetLastError();
    wchar_t path[MAX_PATH]{};
    const DWORD n=GetEnvironmentVariableW(L"EIDOLONVR_FACTORY_LOG",path,MAX_PATH);
    if(IsLocalLogPath(path,n)){
        HANDLE out=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(out!=INVALID_HANDLE_VALUE){
            char row[160];
            const int count=std::snprintf(row,sizeof(row),"%s %lu\n",stage,code);
            DWORD written=0;
            if(count>0 && count<int(sizeof(row)) && GetFileSize(out,nullptr)<512)
                WriteFile(out,row,DWORD(count),&written,nullptr);
            CloseHandle(out);
        }
    }
    SetLastError(saved);
}
// A forwarding factory can change the immediate return site. Identify its
// owner without recording absolute addresses, directories or stack contents.
void FactoryOrigin(uintptr_t caller,UINT sdk,bool created) noexcept {
    const DWORD saved=GetLastError();
    HMODULE owner=nullptr;
    constexpr DWORD flags=GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    const auto address=reinterpret_cast<LPCWSTR>(caller);
    if(!GetModuleHandleExW(flags,address,&owner)){
        StartupStage("unresolved-caller",GetLastError());
    } else {
        char label[108]{};
        if(owner==GetModuleHandleW(nullptr)){
            std::snprintf(label,sizeof(label),"host-return-rva-%08lx",DWORD(caller-reinterpret_cast<uintptr_t>(owner)));
        }else{
            wchar_t path[MAX_PATH]{};
            const auto n=GetModuleFileNameW(owner,path,MAX_PATH);
            const wchar_t* slash=n && n<MAX_PATH ? std::wcsrchr(path,L'\\') : nullptr;
            const wchar_t* name=slash?slash+1:L"unknown";
            char leaf[64]{};
            for(unsigned i=0;i<sizeof(leaf)-1 && name[i];++i)
                leaf[i]=name[i]>=32 && name[i]<127?char(name[i]):'?';
            std::snprintf(label,sizeof(label),"external-return-%s",leaf);
        }
        StartupStage(label,sdk);
    }
    StartupStage("other-result",created?1:0);
    SetLastError(saved);
}
BOOL CALLBACK OpenEvidence(PINIT_ONCE, PVOID, PVOID*) noexcept {
    wchar_t path[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"EIDOLONVR_GETTER_DIAGNOSTIC", path, _countof(path));
    if (!IsLocalLogPath(path, length)) { StartupStage("control-path-rejected",length); return TRUE; }

    wchar_t enable[2];
    const bool withOuter = GetEnvironmentVariableW(L"EIDOLONVR_STEREO_BOUNDARY", enable, _countof(enable)) == 1 &&
                           enable[0] == L'1';
    const bool withYaw = GetEnvironmentVariableW(L"EIDOLONVR_R1_YAW", enable, _countof(enable)) == 1 &&
                         enable[0] == L'1';
    const bool withTracking = withOuter &&
        GetEnvironmentVariableW(L"EIDOLONVR_HEADSET_YAW", enable, _countof(enable)) == 1 && enable[0] == L'1';
    if (withOuter && withYaw) return TRUE;
    const DWORD bytes = withTracking ? sizeof(GetterTrackingRecord) :
        withOuter ? sizeof(GetterOuterRecord) : withYaw ? sizeof(GetterYawRecord) : sizeof(GetterEvidence);
    const DWORD share = withOuter || withYaw ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ;
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, share, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { StartupStage("control-create-failed",GetLastError()); return TRUE; }
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, bytes, nullptr);
    if (mapping) {
        void* view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, bytes);
        if (view && withTracking) {
            auto* record = static_cast<GetterTrackingRecord*>(view);
            diagnostic = &record->boundary.getter;
            outer = &record->boundary.outer;
            trackingSamples = record->yaw;
        } else if (view && withOuter) {
            auto* record = static_cast<GetterOuterRecord*>(view);
            diagnostic = &record->getter;
            outer = &record->outer;
        } else if (view && withYaw) {
            auto* record = static_cast<GetterYawRecord*>(view);
            diagnostic = &record->getter;
            yaw = &record->yaw;
        } else {
            diagnostic = static_cast<GetterEvidence*>(view);
        }
        CloseHandle(mapping);
    }
    CloseHandle(file);
    if (diagnostic) {
        diagnostic->version = withTracking ? 4 : withOuter ? 3 : withYaw ? 2 : 1;
        if (outer) InterlockedExchange(&outer->status, waitingForFactory);
        InterlockedExchange(&diagnostic->status, waitingForFactory);
    }
    return TRUE;
}

bool ImagePage(uintptr_t base, uintptr_t address, size_t length, DWORD protection) noexcept {
    MEMORY_BASIC_INFORMATION region{};
    if (VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) != sizeof(region)) return false;
    const auto offset = address - reinterpret_cast<uintptr_t>(region.BaseAddress);
    return region.AllocationBase == reinterpret_cast<void*>(base) && region.Type == MEM_IMAGE &&
           region.State == MEM_COMMIT && region.Protect == protection && offset <= region.RegionSize &&
           length <= region.RegionSize - offset;
}

template <size_t N>
bool Code(uintptr_t base, uint32_t rva, const uint8_t (&expected)[N]) noexcept {
    const auto address = base + rva;
    return ImagePage(base, address, N, PAGE_EXECUTE_READ) &&
           std::memcmp(reinterpret_cast<const void*>(address), expected, N) == 0;
}

#ifdef EIDOLON_WORLD
template <size_t N>
bool ClockReference(uintptr_t base,uint32_t instruction,const uint8_t (&prefix)[N],
                    uint32_t data,size_t size) noexcept {
    if (!ImagePage(base,base+instruction,N+4,PAGE_EXECUTE_READ) ||
        !ImagePage(base,base+data,size,PAGE_READWRITE) ||
        std::memcmp(reinterpret_cast<const void*>(base+instruction),prefix,N)) return false;
    uintptr_t operand=0;
    std::memcpy(&operand,reinterpret_cast<const void*>(base+instruction+N),4);
    return operand==base+data;
}

void EnableEngineClock(uintptr_t base) noexcept {
    // Build 489887. Normal timing stores clock/delta, the main loop loads
    // the delta for Tick, then increments the 64-bit frame counter.
    if (ClockReference(base,0x15c2935,{0xdd,0x1d},0x298d908,8) &&
        ClockReference(base,0x15c2a21,{0xf2,0x0f,0x11,0x05},0x28d69a8,8) &&
        ClockReference(base,0x15c39ee,{0xf2,0x0f,0x10,0x05},0x28d69a8,8) &&
        ClockReference(base,0x15c3d16,{0xa1},0x298d970,8) &&
        ClockReference(base,0x15c2655,{0x39,0x1d},0x29850dc,4) &&
        ClockReference(base,0x15c265d,{0x39,0x1d},0x298d9b8,4)) tracking::engineImage=base;
}
#ifdef EIDOLON_GAMEPLAY
#ifdef EIDOLON_CONTROLS
#ifdef EIDOLON_HIGH
// Win32 UE3 viewport Exec parses SETRES, then reads dimensions from its
// local command cursor. Leave the script, saved preset and caller buffer intact.
int __attribute__((force_align_arg_pointer)) __cdecl ParseWindowSize(const wchar_t** cursor,const wchar_t* token,int opt) {
    using Parse=int (__cdecl*)(const wchar_t**,const wchar_t*,int);
    const int matched=reinterpret_cast<Parse>(controls::image+0x22c870)(cursor,token,opt);
    if (matched && *cursor && !std::wcscmp(*cursor,L"1920x1080w")) {
        *cursor=extent::preset;
        ++extent::overrides;
    }
    return matched;
}
#endif
#if defined(EIDOLON_HIGH)
// The Win32 game viewport fits the outer rectangle to cached desktop bounds,
// then rescales both client dimensions. Enlarge only the limit read here.
// Do not change the desktop, OS queries, saved preset or cached rectangles.
// Only the viewport resize reconciliation query uses render pixels. Leave
// all other calls (including UI mouse coordinates and the mirror) physical.
BOOL WINAPI RenderExtent(HWND window,RECT* r) {
    if (!GetClientRect(window,r)) return FALSE;
    if (r->right>0 && r->bottom>0 && !IsIconic(window)) {
        r->right=extent::packed; r->bottom=extent::rows;
    }
    return TRUE;
}
// These are the two WinDrv viewport call sites. Never redirect other
// windows or change the game's internal render dimensions. Bound the
// native outer rectangle BEFORE user32 can present it.
bool PreviewBounds(DWORD style,DWORD ex,int& w,int& h) {
    if ((style & (WS_CHILD|WS_CAPTION))!=WS_CAPTION || w<1920 || h<1080) return false;
    RECT r{0,0,world::previewW,world::previewH};
    if (!AdjustWindowRectEx(&r,style,FALSE,ex)) return false;
    extent::outerW=w; extent::outerH=h;
    w=r.right-r.left; h=r.bottom-r.top;
    return true;
}
HWND WINAPI PreviewCreate(DWORD ex,LPCWSTR cls,LPCWSTR title,DWORD style,int x,int y,int w,int h,
                          HWND parent,HMENU menu,HINSTANCE instance,LPVOID data) {
    if(rain::itemTrial())if(auto f=rain::trace(L"sizes.txt")){fprintf(f,"create %ld %d %d %#lx\n",GetTickCount(),w,h,style);fclose(f);}
    if(PreviewBounds(style,ex,w,h)) { ++extent::windowCreates; x=y=CW_USEDEFAULT; }
    return CreateWindowExW(ex,cls,title,style,x,y,w,h,parent,menu,instance,data);
}
BOOL WINAPI PreviewResize(HWND hwnd,HWND after,int x,int y,int w,int h,UINT flags) {
    if(rain::itemTrial())if(auto f=rain::trace(L"sizes.txt")){fprintf(f,"resize %lu %d %d %#lx %#x\n",GetTickCount(),w,h,GetWindowLongW(hwnd,GWL_STYLE),flags);fclose(f);}
    if(!(flags&SWP_NOSIZE) && PreviewBounds(GetWindowLongW(hwnd,GWL_STYLE),GetWindowLongW(hwnd,GWL_EXSTYLE),w,h)){
        ++extent::windowFits;
        RECT rect{};
        if(GetWindowRect(hwnd,&rect) && rect.right>0 && rect.bottom>0 && rect.left>=0 && rect.top>=0)
            flags|=SWP_NOMOVE;
        else { x=0; y=0; }
    }
    auto ok=SetWindowPos(hwnd,after,x,y,w,h,flags);
    RECT r{};
    if(ok && GetClientRect(hwnd,&r)){extent::clientW=r.right;extent::clientH=r.bottom;}
    return ok;
}
bool PreviewCalls(uintptr_t base) {
    static const auto create=&PreviewCreate;
    static const auto resize=&PreviewResize;
    const unsigned rva[]={0x1545a53,0x1541736};
    const uintptr_t source[]={base+0x2064a1c,base+0x2064a04};
    const uintptr_t dest[]={uintptr_t(&create),uintptr_t(&resize)};
    for(unsigned i=0;i<2;i++){
        uintptr_t p=0;
        std::memcpy(&p,reinterpret_cast<void*>(base+rva[i]+2),4);
        if(!Code(base,rva[i],{0xff,0x15})||p!=source[i])return false;
    }
    for(unsigned i=0;i<2;i++){
        auto p=reinterpret_cast<void*>(base+rva[i]+2);
        DWORD old,tmp;
        if(!VirtualProtect(p,4,PAGE_EXECUTE_READWRITE,&old))return false;
        std::memcpy(p,dest+i,4);
        bool ok=FlushInstructionCache(GetCurrentProcess(),p,4);
        if(!VirtualProtect(p,4,old,&tmp)||!ok)return false;
    }
    return true;
}
bool ExtendViewportLimit(uintptr_t base) noexcept {
    static const LONG limit[]={16384+256,16384+256};
    if (!Code(base,0x1545888,{0xf3,0x0f,0x7e,5}) || !Code(base,0x15458a3,{0xf3,0x0f,0x7e,5}) ||
        !Code(base,0x15458c6,{0x3b,0xfa,0x0f,0x4f,0xfa}) || !Code(base,0x15458f8,{0x3b,0xf2,0x0f,0x4f,0xf2})) return false;
    if (!Code(base,0x1541e93,{0xff,0x15}) ||
        !Code(base,0x1541edd,{0x6a,0,0x55,0x53,0x8b,0xce,0xff,0xd0})) return false;
    static const auto query=&RenderExtent;
    auto ptr=reinterpret_cast<void*>(base+0x1541e95);
    uintptr_t oldPtr;
    std::memcpy(&oldPtr,ptr,4);
    if (oldPtr!=base+0x2064a38) return false;
    const uintptr_t address=reinterpret_cast<uintptr_t>(limit);
    auto a=reinterpret_cast<void*>(base+0x154588c), b=reinterpret_cast<void*>(base+0x15458a7);
    uintptr_t right[2]{};
    std::memcpy(right,a,4); std::memcpy(right+1,b,4);
    if (right[0]!=base+0x2a925d8 || right[1]!=base+0x2a925e8) return false;
    DWORD old,tmp;
    if (!VirtualProtect(a,31,PAGE_EXECUTE_READWRITE,&old)) return false;
    std::memcpy(a,&address,4); std::memcpy(b,&address,4);
    const bool flushed=FlushInstructionCache(GetCurrentProcess(),a,31);
    if (!VirtualProtect(a,31,old,&tmp) || !flushed || !VirtualProtect(ptr,4,PAGE_EXECUTE_READWRITE,&old)) return false;
    const uintptr_t hook=reinterpret_cast<uintptr_t>(&query);
    std::memcpy(ptr,&hook,4);
    const bool done=FlushInstructionCache(GetCurrentProcess(),ptr,4);
    return VirtualProtect(ptr,4,old,&tmp) && done;
}
#endif
// E376B0 has the engine's box and extents on the stack. The earlier
// near-plane path already cleared the occluded flag for unsafe bounds.
// [esp+32] is the prior occlusion decision. Keep both original arguments.
// EBX must reach the caller's history store with the matching group marker.
#ifdef EIDOLON_HIGH
extern "C" {
uintptr_t volatile EidolonBatchOriginal __asm__("_EidolonBatchOriginal")=0;
__attribute__((used,noinline)) int __cdecl EidolonCanGroup(uintptr_t view) {
    return stereoVisibility::canGroup(view);
}
__attribute__((naked)) void EidolonChooseBatch(){
    __asm__ volatile("test %ebx,%ebx\n jnz 1f\n cmpl $1,32(%esp)\n jne 1f\n"
      "pushl %ecx\n pushl %ebp\n call _EidolonCanGroup\n addl $4,%esp\n popl %ecx\n"
      "test %eax,%eax\n jz 1f\n movl $1,%ebx\n leal 0x10e0(%ebp),%ecx\n"
      "1: jmp *_EidolonBatchOriginal");
}
}
#endif
#include "../../render/walk-store.h"
bool EnableControls(uintptr_t base) noexcept {
    if(!WalkBoundary(base))return false;
    constexpr uint32_t calls[]={0x7a0926,0x1546f5b
#ifdef EIDOLON_HIGH
        ,0x7a401d,0x7a18e5,0xa42493,0xa3914f,0xa3f699,0xa40015,0xa376b0
#endif
    };
#ifdef EIDOLON_HIGH
    if (!Code(base,calls[3],{0xe8,0x26,0xa6,0x29,0x00,0x8b,0xf0}) ||
        !Code(base,calls[4],{0xe8,0x28,0xd9,0xff,0xff,0x33,0xff}) ||
        !Code(base,calls[5],{0xe8,0xc,0xd1,0x9c,0xff}) ||
        !Code(base,calls[6],{0xe8,0xc2,0x6b,0x9c,0xff}) ||
        !Code(base,calls[7],{0xe8,0x46,0x62,0x9c,0xff}) ||
        !Code(base,calls[8],{0xe8,0x0b,0x34,0xff,0xff,0x8b,0x55,0x58}) ||
        !Code(base,0xa376c1,{0x89,0x5e,0x20})) return false;
    stereoVisibility::image=base;
    EidolonBatchOriginal=base+0xa2aac0;
    if (!EidolonBatchOriginal || !controls::trackingTrial || !Code(base,calls[2],{0xe8,0x4e,0x88,0xa8,0xff,0x83,0xc4,0x0c,0x85,0xc0}) ||
        !Code(base,0x7a4041,{0x8b,0x84,0x24,0xb0,0x01,0,0,0x50})) return false;
#endif
    if (!Code(base,calls[0],{0xe8,0x55,6,0xb7,0xff}) ||
        !Code(base,0x7a0915,{0x56,0x8d,0x8c,0x24,0x78,2,0,0}) ||
        !Code(base,0x1546db0,{0x55,0x8b,0xec,0x83,0xe4,0xf8}) ||
        !Code(base,0x1546f55,{0x8d,0x4c,0x24,0x38,0x51,0x50,0xe8,0x7c,0xc0,0x40,0}) ||
        !Code(base,0x1952fdc,{0xff,0x25}) || !Code(base,0x1546329,{0x8b,0x42,0x14,0xff,0xd0}) ||
        !ClockReference(base,0x154a497,{0x8b,0x0d},0x2a4c398,8) ||
        !ClockReference(base,0x154a500,{0x8b,0x35},0x2a4c3a0,8) ||
        !ClockReference(base,0x1546244,{0x8b,0x1d},0x2a4c3b8,8) ||
        !ClockReference(base,0x5cd512,{0x89,0x0d},0x2a4c408,8)) return false;
    const uintptr_t targets[]={reinterpret_cast<uintptr_t>(&controls::levelView),
                               reinterpret_cast<uintptr_t>(&controls::MenuPollThunk)
#ifdef EIDOLON_HIGH
        ,reinterpret_cast<uintptr_t>(&ParseWindowSize),
        reinterpret_cast<uintptr_t>(&stereoVisibility::construct),
        reinterpret_cast<uintptr_t>(&stereoVisibility::traverse),
        reinterpret_cast<uintptr_t>(&stereoVisibility::shared),
        reinterpret_cast<uintptr_t>(&stereoVisibility::shared),
        reinterpret_cast<uintptr_t>(&stereoVisibility::shared),
        reinterpret_cast<uintptr_t>(&EidolonChooseBatch)
#endif
    };
    static_assert(_countof(targets)==_countof(calls));
    controls::image=base;
    if (PublishObservationSlot(reinterpret_cast<void* volatile*>(base+0x24b1260),
        reinterpret_cast<void*>(base+0x1541db0),reinterpret_cast<void*>(&controls::mouseXY),
        VirtualProtect)!=installed) return false;
    DWORD old[_countof(calls)]{};
    unsigned n=0;
    while (n<_countof(calls) && VirtualProtect(reinterpret_cast<void*>(base+calls[n]),5,PAGE_EXECUTE_READWRITE,&old[n])) ++n;
    bool ok=n==_countof(calls);
    if (ok) {
        for (unsigned i=0;i<_countof(calls);i++) {
            const uint32_t delta=targets[i]-(base+calls[i]+5);
            std::memcpy(reinterpret_cast<void*>(base+calls[i]+1),&delta,4);
            if (!FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(base+calls[i]),5)) ok=false;
        }
    }
    while (n) {
        DWORD unused;
        --n;
        if (!VirtualProtect(reinterpret_cast<void*>(base+calls[n]),5,old[n],&unused)) ok=false;
    }
#if defined(EIDOLON_HIGH)
    if (ok) ok=ExtendViewportLimit(base) && PreviewCalls(base);
#endif
    return ok;
}
#endif
void EnableWorldUpdates(uintptr_t base) noexcept {
    constexpr uint32_t world=0x02a50270, tick=0x006a9a20;
    constexpr uint32_t calls[]={0x00603a7f,0x011073f2,0x0110799a};
    if (!Code(base,tick,{0x6a,0xff,0x68}) ||
        !Code(base,0x006a9c4e,{0x89,0xb7,0x4c,0x01,0,0}) ||
        !Code(base,0x006a9ee7,{0xf3,0x0f,0x11,0x83,0x24,0x04,0,0}) ||
        !Code(base,0x006ab520,{0xc2,8,0}) ||
        !ClockReference(base,0x00603a72,{0x8b,0x0d},world,4) ||
        !Code(base,calls[0],{0xe8,0x9c,0x5f,0x0a,0}) ||
        !Code(base,calls[1],{0xe8,0x29,0x26,0x5a,0xff}) ||
        !Code(base,calls[2],{0xe8,0x81,0x20,0x5a,0xff})) return;

    // The authenticated D3D factory call runs during stock startup. Acquire
    // all three code pages before changing any of the direct Tick calls.
    DWORD protection[_countof(calls)]{};
    unsigned writable=0;
    while (writable<_countof(calls) &&
           VirtualProtect(reinterpret_cast<void*>(base+calls[writable]),5,PAGE_EXECUTE_READWRITE,
                          &protection[writable])) ++writable;
    if (writable==_countof(calls)) {
        worldTickOriginal=reinterpret_cast<void*>(base+tick);
        gameplay::currentWorld=reinterpret_cast<const volatile uintptr_t*>(base+world);
        gameplay::gameThread=GetCurrentThreadId();
        for (auto call:calls) {
            const uint32_t relative=reinterpret_cast<uintptr_t>(&WorldTickThunk)-(base+call+5);
            std::memcpy(reinterpret_cast<void*>(base+call+1),&relative,sizeof(relative));
            FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(base+call),5);
        }
    }
    while (writable) {
        --writable;
        DWORD previous=0;
        VirtualProtect(reinterpret_cast<void*>(base+calls[writable]),5,protection[writable],&previous);
    }
}
#endif
#endif

GetterStatus TryInstallOuter(uintptr_t base) noexcept {
    constexpr uint32_t slot = 0x024DE258, method = 0x007A56F0, continuation = 0x00552018;
    constexpr uint8_t parent[] = {0x8B,0x4D,0x28,0x8B,0x11,0x8B,0x52,0x08,0x8D,0x84,0x24,0x98,0,0,0,0x50,
                                  0xBB,3,0,0,0,0x55,0x89,0x9C,0x24,0x3C,0x01,0,0,0xFF,0xD2};
    constexpr uint8_t prologue[] = {0x55,0x8B,0xEC,0x83,0xE4,0xF0};
    constexpr uint8_t outerStack[] = {0x81,0xEC,0xD8,0x03,0,0};
    constexpr uint8_t builderStack[] = {0x81,0xEC,0xF8,0x02,0,0};
    constexpr uint8_t builderSaved[] = {0x53,0x56,0x57};
    constexpr uint8_t outerReceiver[] = {0x8B,0x45,0x08,0x33,0xDB,0x89,0x4C,0x24,0x40};
    constexpr uint8_t sizeQuery[] = {0x8B,0x74,0x24,0x20,0x8B,0x16,0x8B,0x42,0x08,0x8B,0xCE,0xFF,0xD0};
    constexpr uint8_t finalCount[] = {0x8B,0x84,0x24,0x88,0x03,0,0};
    constexpr uint8_t append[] = {0x8B,0x54,0x24,0x38,0x8B,0x02,0x8D,0x04,0x98,0x3B,0xC7,0x74,0x02,0x89,0x30};
    constexpr uint8_t outerReturn[] = {0x8B,0xE5,0x5D,0xC2,0x08,0};
    constexpr uint8_t prepareStereo[] = {
        0x8D,0x84,0x24,0x14,0x02,0,0,0x50,0x8D,0x8C,0x24,0xF8,0,0,0,
        0xE8,0xF7,0x06,0xC6,0xFF,0x8D,0x8C,0x24,0x24,0x03,0,0,0x51,
        0x8D,0x8C,0x24,0xF8,0,0,0,0xE8,0xE3,0x08,0xC6,0xFF
    };
    if (!Code(base, 0x00551FF9, parent) || !Code(base, method, prologue) ||
        !Code(base, 0x007A5704, outerStack) || !Code(base, 0x007A5730, outerReceiver) ||
        !Code(base, 0x007A05A4, builderStack) || !Code(base, 0x007A05B8, builderSaved) ||
        !Code(base, 0x007A19B7, append) || !Code(base, 0x007A6C4D, sizeQuery) ||
        !Code(base, 0x007A6C6B, finalCount) || !Code(base, 0x007A8067, outerReturn) ||
        (trackingSamples && !Code(base, 0x007A6085, prepareStereo)) ||
        !ImagePage(base, base + slot, sizeof(void*), PAGE_READONLY))
        return wrongSites;
    const auto status = InstallOuterObserver(reinterpret_cast<void* volatile*>(base + slot),
        reinterpret_cast<void*>(base + method), base + continuation, 0x007A6C5A, *outer,
        trackingSamples ? &steamVrOrientation : nullptr, trackingSamples);
#ifndef EIDOLON_WORLD
    if (status == installed && trackingSamples) StartSteamVrWorker();
#endif
    return status;
}

#include "MobileTilt.h"
GetterStatus TryInstall(uintptr_t base) noexcept {
    constexpr uint32_t imageSize = 0x02E3D000, slotRva = 0x024B1218, originalRva = 0x0053E210;
    constexpr uint8_t factory[] = {0xE8, 0x24, 0xAD, 0x44, 0x00, 0x89, 0x46, 0x20};
    constexpr uint8_t getter[] = {0x8B, 0x41, 0x5C, 0xC3};
    constexpr uint8_t builder[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0};
    constexpr uint8_t first[] = {0x8B, 0x42, 0x08, 0x8B, 0xCB, 0xFF, 0xD0};
    constexpr uint8_t outerFirst[] = {0xE8, 0x8D, 0xA4, 0xFF, 0xFF};
    constexpr uint8_t outerSecond[] = {0xE8, 0x3B, 0xA4, 0xFF, 0xFF};
    constexpr uint8_t loadArgument[] = {0x8B, 0x45, 0x18};
    constexpr uint8_t loadRow1[] = {0x0F, 0x28, 0x78, 0x10};
    constexpr uint8_t loadRow2[] = {0x0F, 0x28, 0x68, 0x20};
    constexpr uint8_t loadRow3[] = {0x0F, 0x28, 0x68, 0x30};
    constexpr uint8_t loadRow0[] = {0x0F, 0x28, 0x28};
    if (!Code(base, 0x015082CB, factory) || !Code(base, originalRva, getter) ||
        !Code(base, 0x007A0590, builder) || !Code(base, 0x007A0623, first) ||
        !Code(base, 0x007A069D, first) || !Code(base, 0x007A60FE, outerFirst) ||
        !Code(base, 0x007A6150, outerSecond) ||
        !ImagePage(base, base + slotRva, sizeof(void*), PAGE_READONLY))
        return wrongSites;
    if ((yaw || trackingSamples) && (!Code(base, 0x007A0B77, loadArgument) || !Code(base, 0x007A0C01, loadRow1) ||
                !Code(base, 0x007A0C17, loadRow2) || !Code(base, 0x007A0C2D, loadRow3) ||
                !Code(base, 0x007A0C44, loadRow0)))
        return wrongSites;

    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&GetterThunk), &pinned))
        return pinFailed;
    constexpr uint32_t queryReturn = 0x007A062A, repeatReturn = 0x007A06A4;
    GetterSites sites{base, imageSize, queryReturn, repeatReturn, 0x007A6103, 0x007A6155};
    const auto status = InstallGetter(reinterpret_cast<void* volatile*>(base + slotRva),
        reinterpret_cast<void*>(base + originalRva), sites, *diagnostic, VirtualProtect, yaw);
    if (outer) InterlockedExchange(&outer->status, status == installed ? TryInstallOuter(base) : status);
    return status;
}
} // namespace

extern "C" IDirect3D9* WINAPI ProxyCreate9(UINT sdkVersion) noexcept {
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    // Publish the native dispatch and authenticate the host even in traced mode.
    GetDispatch();
    const auto traced = TraceLayer().create9;
    auto* result = traced ? traced(sdkVersion) : StockProxyCreate9(sdkVersion);
        const DWORD savedFactoryError=GetLastError();
    const auto host=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const bool direct=host && caller-host==factoryCaller::gameReturn;
    const bool trusted=!direct && hostBuild==BuildStatus::verified && result &&
        factoryCaller::systemForwarder(caller);
    const bool forwarded=trusted && factoryCaller::forwarded(
        static_cast<const factoryCaller::CallFrame*>(__builtin_frame_address(0)),caller,host,sdkVersion,trusted);
    const bool admitted=hostBuild==BuildStatus::verified && result && (direct || forwarded);
    if(direct) StartupStage(result?"factory":"factory-null",sdkVersion);
    else {
        FactoryOrigin(caller,sdkVersion,result!=nullptr);
        StartupStage(forwarded?"verified-forward":"forward-rejected",trusted?1:0);
    }
    SetLastError(savedFactoryError);
    if (hostBuild != BuildStatus::verified) return result;
    const DWORD factoryError = GetLastError();
    if(admitted) InitOnceExecuteOnce(&mappingOnce, OpenEvidence, nullptr, nullptr);
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (diagnostic && admitted && base &&
        InterlockedCompareExchange(&attempt, 1, 0) == 0) {
                InterlockedExchange(&diagnostic->status, TryInstall(base));
        StartupStage("inner",diagnostic->status);
        if(outer) StartupStage("outer",outer->status);
#ifdef EIDOLON_WORLD
        wchar_t enable[2];
        HMODULE native=nullptr;
#ifdef EIDOLON_GAMEPLAY
        wchar_t desktop[2];
        const bool desktopProbe=GetEnvironmentVariableW(L"EIDOLONVR_DESKTOP_PROBE",desktop,2)==1 && desktop[0]==L'1';
        if (!traced && outer && outer->status==installed && (trackingSamples || desktopProbe) &&
#else
        if (!traced && trackingSamples && outer->status==installed &&
#endif
            GetEnvironmentVariableW(L"EIDOLONVR_WORLD",enable,2)==1 && enable[0]==L'1' &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(GetDispatch().create9),&native)) {
            auto* replacement=world::factory(native,sdkVersion);
            wchar_t immediate[2];
            const bool lowLatency=GetEnvironmentVariableW(L"EIDOLONVR_PRESENT_IMMEDIATE",immediate,2)==1 &&
                immediate[0]==L'1';
            const unsigned presentHz=lowLatency?world::DesktopPacer::defaultHz:0;
            if (world::attach(replacement,&outer->arm,presentHz)) {
                                // The two renderer checks succeeded and TryInstall pinned us.
                // On mismatch preserve stock behavior and report the failure.
                StartupStage("mobile-tilt",mobileTilt::disable(base));
                EnableEngineClock(base);
#ifdef EIDOLON_GAMEPLAY
                world::desktopEvidenceEnabled();
                wchar_t qualification[2];
                if (GetEnvironmentVariableW(L"EIDOLONVR_GAMEPLAY",qualification,2)==1 && qualification[0]==L'1') {
                    gameplay::requested=true;
                    tracking::automaticMovementSamples=tracking::movementFixture=false;
                    EnableWorldUpdates(base);
#ifdef EIDOLON_CONTROLS
                    controls::atTitle=GetEnvironmentVariableW(L"EIDOLONVR_TITLE",nullptr,0)>0;
                    controls::trackingTrial=controls::atTitle.load() && GetEnvironmentVariableW(L"EIDOLONVR_ROOM",nullptr,0)>0;
                    controls::installed=gameplay::currentWorld && !desktopProbe && EnableControls(base);
#endif
                }
                world::calibrateDesktopTitle=desktopProbe || gameplay::requested;
                world::mirrorDesktop=world::calibrateDesktopTitle;
#endif
                result->Release();
                result=replacement;
#ifdef EIDOLON_GAMEPLAY
                if (!desktopProbe) { StartupStage("worker-start"); StartSteamVrWorker(); }
#else
                StartSteamVrWorker();
#endif
            } else if (replacement) replacement->Release();
        }
#endif
    }
    SetLastError(factoryError);
    return result;
}

extern "C" int WINAPI ProxyBeginEvent(D3DCOLOR color, LPCWSTR title) noexcept {
    const auto call = TraceLayer().beginEvent;
    return call ? call(color, title) : StockProxyBeginEvent(color, title);
}

extern "C" int WINAPI ProxyEndEvent() noexcept {
    const auto call = TraceLayer().endEvent;
    return call ? call() : StockProxyEndEvent();
}

extern "C" void WINAPI ProxySetOptions(DWORD options) noexcept {
    const auto call = TraceLayer().setOptions;
    if (call) call(options);
    else StockProxySetOptions(options);
}
