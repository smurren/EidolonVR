#pragma once
#include <windows.h>

// The Reset call and its stack-local snapshot stay on the D3D9 owner
// thread. No retained device reference, deferred write or table replacement.
namespace resetObservers {
struct Binding {
    void** table;
    void *present, *target, *draw, *vertex, *pixel;
    bool matches(void** t) const {
        // Reset itself may have a forwarding wrapper and is never written here.
        return t && t==table && t[17]==present && t[37]==target && t[84]==draw;
    }
};
struct Snapshot {
    Binding binding;
    bool known, vs, ps;
    Snapshot(Binding b,void** t) : binding(b),known(b.matches(t)),
        vs(known && t[94]==b.vertex),ps(known && b.pixel && t[109]==b.pixel) {}

    static bool restore(void** slot,bool owned,void* original,void* hook){
        if(!owned || !original || !hook || original==hook)return false;
        if(*slot==hook)return true;
        // Only the exact original can be displaced, even if someone
        // changes this slot between the snapshot and recovery.
        InterlockedCompareExchangePointer(slot,hook,original);
        return *slot==hook;
    }
    const char* finish(void** current,void* const* original) const {
        if(!known || !binding.matches(current))return "capture reset: device table changed";
        const bool vertex=restore(current+94,vs,original[94],binding.vertex);
        const bool pixel=!binding.pixel || restore(current+109,ps,original[109],binding.pixel);
        if(!vertex)return "capture reset: vertex observer unavailable";
        if(!pixel)return "capture reset: pixel observer unavailable";
        return nullptr;
    }
};
}
