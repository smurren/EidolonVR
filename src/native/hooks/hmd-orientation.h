#pragma once
#include "orientation.h"
#include <windows.h>

constexpr DWORD HmdPoseMaxAgeMs = 100;

struct HmdSnapshot {
    YawOrientation yaw;
    double rawDegrees = 0, relativeDegrees = 0;
    DWORD sampledAt = 0;
    uint32_t sequence = 0;
    bool valid = false, changesYaw = false;
#ifdef EIDOLON_WORLD
    float absolute[3][4]{}; // device transform in tracking space
    float displacement[3]{}; // right, up, forward in neutral metres
    bool anchored=false;
    float rotation[3][3]{}; // recentered inverse view, +Z forward row vectors
    LONGLONG sampledQpc=0;
#endif
#ifdef EIDOLON_GAMEPLAY
    uint32_t worldUpdate=0;
#endif
};

bool OpenVrYawDegrees(const float (&deviceToTracking)[3][4], double& degrees) noexcept;

class HmdOrientation {
public:
    // Single producer. A recenter request waits for the next usable heading.
    HmdSnapshot Update(const float (&deviceToTracking)[3][4], bool tracked, DWORD sampledAt,
                       bool requestRecenter) noexcept;
    bool TryLatch(DWORD now, HmdSnapshot& pose) noexcept;

private:
    SRWLOCK lock_ = SRWLOCK_INIT;
    HmdSnapshot latest_{};
    double neutral_ = 0;
#ifdef EIDOLON_WORLD
    float center_[3]{};
#endif
    uint32_t sequence_ = 0;
    bool recenterPending_ = true;
};
