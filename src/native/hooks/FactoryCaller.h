#pragma once

#include <windows.h>
#include <cstdint>
#include <cwchar>
#include "../../d3d9-proxy/file-identity.h"

namespace factoryCaller {
constexpr uintptr_t gameReturn = 0x015082D0;

// The 32-bit Windows compatibility factory has a conventional frame with
// one local, saved ESI and one forwarded UINT. Follow exactly one saved
// frame link. Never search the stack for a plausible game address.
struct CallFrame {
    uintptr_t parent;
    uintptr_t resume;
    uintptr_t sdk;
};
static_assert(sizeof(CallFrame)==12, "Win32 D3D9 frame required");

inline bool systemForwarder(uintptr_t address) noexcept {
    HMODULE owner=nullptr;
    constexpr DWORD flags=GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if(!GetModuleHandleExW(flags,reinterpret_cast<LPCWSTR>(address),&owner))return false;
    MEMORY_BASIC_INFORMATION page{};
    if(VirtualQuery(reinterpret_cast<void*>(address),&page,sizeof(page))!=sizeof(page) ||
       page.AllocationBase!=owner || page.Type!=MEM_IMAGE || page.State!=MEM_COMMIT ||
       page.Protect!=PAGE_EXECUTE_READ)return false;

    wchar_t actual[MAX_PATH]{},expected[MAX_PATH]{};
    const UINT n=GetSystemDirectoryW(expected,MAX_PATH);
    const DWORD len=GetModuleFileNameW(owner,actual,MAX_PATH);
    if(!n || n>MAX_PATH-_countof(L"\\apphelp.dll") || !len || len>=MAX_PATH)return false;
    std::wcscat(expected,L"\\apphelp.dll");
    // On WOW64 the x86 process opens the redirected system image. Compare
    // open file identities so a same-name DLL in the game cannot qualify.
    return eidolonvr::CompareFileIdentity(expected,actual).equal;
}

inline bool forwarded(const CallFrame* frame,uintptr_t caller,uintptr_t base,UINT sdk,
                      bool systemImage) noexcept {
    if(!systemImage || !base || sdk!=D3D_SDK_VERSION)return false;
    ULONG_PTR low=0,high=0;
    GetCurrentThreadStackLimits(&low,&high);
    const auto here=reinterpret_cast<uintptr_t>(frame);
    constexpr auto gap=5*sizeof(uintptr_t);
    if(here<low || here>=high || high-here<gap+sizeof(CallFrame) ||
       here%alignof(CallFrame) || frame->parent!=here+gap ||
       frame->resume!=caller || frame->sdk!=sdk)return false;
    const auto parent=reinterpret_cast<const CallFrame*>(frame->parent);
    return parent->resume-base==gameReturn && parent->sdk==sdk;
}
}
