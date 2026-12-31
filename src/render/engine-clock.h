#pragma once
#include <cstdint>
#include <cmath>
#include <cstring>

namespace tracking {
struct EngineClockSample {
    uint64_t frame;
    double seconds, delta;
    bool fixed;
};
struct EngineClockStats {
    EngineClockSample previous{};
    int64_t previousWall=0, wallTicks=0;
    uint64_t skipped=0;
    unsigned samples=0, pairedIntervals=0, duplicates=0, invalid=0, fixed=0;
    double elapsed=0, updateTime=0, minDelta=0, maxDelta=0;

    void add(const EngineClockSample& s,int64_t wall) {
        if (!s.frame || !std::isfinite(s.seconds) || !std::isfinite(s.delta) ||
            s.delta<=0 || s.delta>1 || (samples && (s.frame<previous.frame ||
            s.seconds<previous.seconds || wall<=previousWall))) {
            ++invalid;
            return;
        }
        if (samples && s.frame==previous.frame) {
            ++duplicates;
            return;
        }
        if (!samples || s.delta<minDelta) minDelta=s.delta;
        if (!samples || s.delta>maxDelta) maxDelta=s.delta;
        ++samples;
        if (s.fixed) ++fixed;
        if (previous.frame && s.frame-previous.frame==1) {
            ++pairedIntervals;
            updateTime+=s.delta;
            elapsed+=s.seconds-previous.seconds;
            wallTicks+=wall-previousWall;
        } else if (previous.frame) {
            skipped+=s.frame-previous.frame-1;
        }
        previous=s;
        previousWall=wall;
    }
};

// Initialized once in the admitted game process. Read from the camera thread
// at the existing stereo boundary after the engine has published its delta.
inline uintptr_t engineImage=0;
inline EngineClockStats engineClock;
inline EngineClockSample sampleEngineClock() {
    EngineClockSample s{};
    std::memcpy(&s.frame,reinterpret_cast<const void*>(engineImage+0x298d970),sizeof(s.frame));
    std::memcpy(&s.seconds,reinterpret_cast<const void*>(engineImage+0x298d908),sizeof(s.seconds));
    std::memcpy(&s.delta,reinterpret_cast<const void*>(engineImage+0x28d69a8),sizeof(s.delta));
    uint32_t bench=0,fixed=0;
    std::memcpy(&bench,reinterpret_cast<const void*>(engineImage+0x29850dc),sizeof(bench));
    std::memcpy(&fixed,reinterpret_cast<const void*>(engineImage+0x298d9b8),sizeof(fixed));
    s.fixed=bench || fixed;
    return s;
}
}
