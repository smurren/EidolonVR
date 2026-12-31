#include "getter.h"

namespace {
// Only one authenticated argument can publish this immutable, aligned copy.
// Keep it alive for the process. No pointer into an expired game frame is retained.
alignas(16) uint32_t replacement[16]{};
const void* appliedOnThread = nullptr;

bool Finite(uint32_t word) noexcept { return (word & 0x7f800000) != 0x7f800000; }

void Copy(uint32_t* target, const uint32_t* source) noexcept {
    for (unsigned i = 0; i < 16; ++i) target[i] = source[i];
}
} // namespace

bool StockRealD(const uint32_t* input) noexcept {
    constexpr uint32_t identity[16] = {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0,0,0x3f800000,0, 0,0,0,0x3f800000};
    for (unsigned i = 0; i < 16; ++i) {
        if (i == 8 || i == 12) {
            if (!Finite(input[i])) return false;
        } else if (input[i] != identity[i]) return false;
    }
    return true;
}

extern "C" int __cdecl ComputeR1YawPreservingFp(const uint32_t* input, uint32_t* output) noexcept;

void ObserveR1Yaw(YawEvidence& record, unsigned path, uintptr_t* argument) noexcept {
    const auto arm = __atomic_load_n(&record.arm, __ATOMIC_ACQUIRE);
    if (arm != 1 && arm != 2) return;
    const auto address = *argument;
    if (!address || (address & 15)) return; // The game consumes the stock input with MOVAPS.
    const auto* stock = reinterpret_cast<const uint32_t*>(address);
    if (path == 1) {
        if (__atomic_load_n(&record.r0Recorded, __ATOMIC_RELAXED) == 0 && StockRealD(stock) &&
            InterlockedCompareExchange(&record.r0Recorded, 1, 0) == 0) {
            Copy(record.r0, stock);
            InterlockedExchange(&record.r0Recorded, 2);
        }
        return; // Never substitute an R0 argument.
    }

    const auto state = __atomic_load_n(&record.state, __ATOMIC_ACQUIRE);
    if (arm == 1 && state == yawIdle && InterlockedCompareExchange(&record.state, yawPreparing, yawIdle) == yawIdle) {
        Copy(record.original, stock);
        if (!ComputeR1YawPreservingFp(record.original, replacement)) {
            InterlockedExchange(&record.state, yawRejected);
            return;
        }
        Copy(record.changed, replacement);
        for (unsigned i = 0; i < 16; ++i) {
            if (stock[i] != record.original[i]) {
                InterlockedExchange(&record.state, yawRejected);
                return;
            }
        }
        // Reserve the only publication. A launcher disarm that wins this exchange
        // prevents a pending transform from reaching the builder.
        if (InterlockedCompareExchange(&record.arm, 2, 1) != 1) {
            InterlockedExchange(&record.state, yawRejected);
            return;
        }
        *argument = reinterpret_cast<uintptr_t>(replacement);
        record.originalUnchanged = 1;
        appliedOnThread = NtCurrentTeb();
        InterlockedExchange(&record.state, yawApplied);
    } else if (state == yawApplied && appliedOnThread == NtCurrentTeb()) {
        // The ordinary frame classifier already required the next call's own stock argument.
        Copy(record.following, stock);
        InterlockedExchange(&record.state, StockRealD(record.following) ? yawFollowingStock : yawFollowingUnexpected);
    }
}
