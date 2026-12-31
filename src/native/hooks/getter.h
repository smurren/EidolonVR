#pragma once
#include <windows.h>
#include <cstdint>

struct GetterSites {
    uintptr_t image;
    uint32_t size;
    uint32_t first, repeat, outerFirst, outerSecond;
};

enum GetterStatus : LONG {
    waitingForFactory = 1, wrongSites, pinFailed, wrongSlot, protectFailed,
    lostExchange, protectionRestoreFailed, installed
};
enum GetterBucket { unrelated, firstUnknown, firstR0, firstR1, repeatUnknown, repeatR0, repeatR1, bucketCount };
struct GetterEvidence {
    LONG version;
    volatile LONG status;
    volatile LONG counts[bucketCount];
    volatile LONG unrelatedRvaPlusOne;
};
static_assert(sizeof(GetterEvidence) == 40, "Fixed diagnostic file format.");

enum YawState : LONG { yawIdle, yawPreparing, yawApplied, yawFollowingStock, yawRejected, yawFollowingUnexpected };
struct YawEvidence {
    volatile LONG arm, state, r0Recorded;
    LONG originalUnchanged;
    uint32_t r0[16], original[16], changed[16], following[16];
};
struct GetterYawRecord { GetterEvidence getter; YawEvidence yaw; };
static_assert(sizeof(GetterYawRecord) == 312, "Fixed yaw diagnostic file format.");

bool StockRealD(const uint32_t* input) noexcept;
void ObserveR1Yaw(YawEvidence& record, unsigned path, uintptr_t* argument) noexcept;

using ProtectPage = decltype(&VirtualProtect);
GetterStatus PublishObservationSlot(void* volatile* slot, void* expected, void* target,
                                    ProtectPage protect) noexcept;
GetterStatus InstallGetter(void* volatile* slot, void* expected, const GetterSites& sites,
                          GetterEvidence& evidence, ProtectPage protect = VirtualProtect,
                          YawEvidence* yaw = nullptr) noexcept;
extern "C" void GetterThunk() noexcept;
