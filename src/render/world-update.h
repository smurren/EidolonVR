#pragma once
#include <atomic>
#include <windows.h>
#include <cstdint>

namespace gameplay {
// Written and read by the installing (game) thread. The worker reads counters only.
struct WorldUpdate {
    ULONG64 start=0;
    std::atomic<ULONG64> cycles{0};
    uintptr_t completedWorld=0, receiver=0;
    uint32_t sequence=0, depth=0;
    std::atomic<unsigned> completed{0}, changes{0}, nested{0}, foreign{0};

    void begin(uintptr_t world) {
        if (!depth) { receiver=world; start=0; QueryThreadCycleTime(GetCurrentThread(),&start); }
        else ++nested;
        ++depth;
    }
    void end(uintptr_t world,uintptr_t current) {
        if (!depth || --depth || receiver!=world || !world || world!=current) return;
        if (completedWorld && completedWorld!=world) ++changes;
        ULONG64 finish=0;
        if (start && QueryThreadCycleTime(GetCurrentThread(),&finish) && finish>=start) cycles+=finish-start;
        completedWorld=world;
        ++sequence;
        ++completed;
    }
    uint32_t stamp(uintptr_t current) const {
        return !depth && current && completedWorld==current ? sequence : 0;
    }
};
inline WorldUpdate updates;
inline bool requested=false;
inline const volatile uintptr_t* currentWorld=nullptr;
inline unsigned gameThread=0;
inline std::atomic<unsigned> coherent{0}, mixed{0}, missing{0};
inline uint32_t stamp(unsigned thread) {
    return currentWorld && thread==gameThread ? updates.stamp(*currentWorld) : 0;
}
}
