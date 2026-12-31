// Standalone x86 ABI test. No game, graphics device or runtime is opened.
#include <d3d9.h>
#include "FactoryCaller.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

namespace {
using namespace factoryCaller;
using Factory=BOOL (WINAPI*)(UINT);
uintptr_t expected;
bool trusted;

// The positive case supplies the image verdict in isolation. Test the real
// system file identity check separately, including a foreign executable.
extern "C" __declspec(noinline) BOOL WINAPI ObserveFactory(UINT sdk){
    const auto site=reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const auto frame=static_cast<const CallFrame*>(__builtin_frame_address(0));
    if(!expected){
        const auto parent=reinterpret_cast<const CallFrame*>(frame->parent);
        expected=parent->resume;
        return FALSE;
    }
    return forwarded(frame,site,expected-gameReturn,sdk,trusted);
}

// Reproduce the single stdcall frame of the observed 32-bit system forwarder.
extern "C" __declspec(naked) BOOL WINAPI ViaAdapter(UINT){
    __asm__ volatile(
        "pushl %ebp\n movl %esp,%ebp\n pushl %ecx\n pushl %esi\n"
        "pushl 8(%ebp)\n call _ObserveFactory@4\n"
        "popl %esi\n leave\n ret $4\n");
}
__declspec(noinline) BOOL Exercise(Factory factory){
    auto ok=factory(32);
    volatile BOOL observed=ok;
    return observed;
}
}

int main(){
    auto app=LoadLibraryExW(L"apphelp.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(app && systemForwarder(reinterpret_cast<uintptr_t>(GetProcAddress(app,"SE_IsShimDll"))));
    assert(!systemForwarder(reinterpret_cast<uintptr_t>(&ViaAdapter)));
    assert(!systemForwarder(0));
    trusted=true;
    struct Pair {CallFrame here; uintptr_t saved,local; CallFrame game;} pair{};
    auto sample=&pair.here;
    auto parent=&pair.game;
    sample->resume=123;
    sample->sdk=parent->sdk=32;
    sample->parent=reinterpret_cast<uintptr_t>(parent);
    parent->resume=0x400000+gameReturn;
    assert(forwarded(sample,123,0x400000,32,true));
    assert(!forwarded(sample,123,0x400000,32,false));
    assert(!forwarded(sample,123,0x400000,31,true));
    assert(!forwarded(sample,124,0x400000,32,true));
    parent->sdk=31;
    assert(!forwarded(sample,123,0x400000,32,true));
    parent->sdk=32;
    ++sample->parent;
    assert(!forwarded(sample,123,0x400000,32,true));
    --sample->parent;
    for(auto rva:{0x014F73EFu,0x014FB49Au,0x01C4F9B9u,gameReturn+1}){
        parent->resume=0x400000+rva;
        assert(!forwarded(sample,123,0x400000,32,true));
    }
    // Observe the direct parent in the fixture and replay the same call.
    assert(!Exercise(ViaAdapter));
    assert(expected && Exercise(ViaAdapter));
    trusted=false;
    assert(!Exercise(ViaAdapter));
    std::puts("PASS system image identity, unrelated probes, malformed link and SDK checks");
    return 0;
}
