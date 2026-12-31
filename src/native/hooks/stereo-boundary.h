#pragma once
#include "getter.h"
#include "hmd-orientation.h"
#include <cstddef>

constexpr unsigned OuterLimit = 64;
enum OuterFlags : uint32_t {
    ambiguousOuter = 1, r0Result = 2, finalArray = 4, finalR0 = 8, finalR1 = 16,
    trackedR0 = 32, trackedR1 = 64, rejectedYawPair = 128
};
struct OuterRecord {
    volatile LONG done;
    uint32_t thread, depth, steps, flags, viewIndex, initialCount, finalCount;
    uint32_t entryPose, r0Pose, r1Pose;
};
struct OuterEvidence {
    volatile LONG arm, reserved, overflow, status, poseSequence;
    OuterRecord rows[OuterLimit];
};
struct GetterOuterRecord { GetterEvidence getter; OuterEvidence outer; };
static_assert(sizeof(OuterRecord) == 44 && sizeof(GetterOuterRecord) == 2876, "Bounded diagnostic format");

struct OuterYawSample {
    double rawDegrees, relativeDegrees;
    DWORD sampledAt, enteredAt;
};
struct GetterTrackingRecord { GetterOuterRecord boundary; OuterYawSample yaw[OuterLimit]; };
static_assert(sizeof(OuterYawSample) == 24 && offsetof(GetterTrackingRecord, yaw) == 2880 &&
              sizeof(GetterTrackingRecord) == 4416, "Bounded headset diagnostic format");

GetterStatus InstallOuterObserver(void* volatile* slot, void* expected, uintptr_t caller,
                                 uint32_t lateGetterReturn, OuterEvidence& record,
                                 HmdOrientation* orientation = nullptr,
                                 OuterYawSample* yawSamples = nullptr) noexcept;
void ObserveOuterGetter(uint32_t returnRva, unsigned path, bool first,
                        uintptr_t frame, uintptr_t receiver, uintptr_t entry) noexcept;
