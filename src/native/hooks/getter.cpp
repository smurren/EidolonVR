#include "getter.h"
#include "stereo-boundary.h"

extern "C" uint32_t outerLateGetterRva;

#ifdef EIDOLONVR_ORIENTATION_FIXTURE
void ObserveFixtureOrientation(unsigned path, uintptr_t frame, uintptr_t receiver) noexcept;
#endif

extern "C" {
void* getterOriginal = nullptr;
volatile LONG getterEnabled = 0;
}

namespace {
GetterSites sites{};
GetterEvidence* evidence = nullptr;
YawEvidence* yawEvidence = nullptr;

void Count(volatile LONG* counter) noexcept {
    LONG seen = __atomic_load_n(counter, __ATOMIC_RELAXED);
    // Bound contention on the hot path. Saturation or a contended retry is inconclusive for absence.
    if (seen < 0x7fffffff)
        __atomic_compare_exchange_n(counter, &seen, seen + 1, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
}

unsigned Classify(uintptr_t frame, uintptr_t entry, uintptr_t receiver) noexcept {
    const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const auto low = reinterpret_cast<uintptr_t>(tib->StackLimit);
    const auto high = reinterpret_cast<uintptr_t>(tib->StackBase);
    if ((frame & 3) || frame < low || frame <= entry || high < frame || high - frame < 0x1c)
        return 0;
    const auto* words = reinterpret_cast<const uintptr_t*>(frame);
    if (words[5] != receiver) return 0; // builder word four
    const auto outer = words[1];
    const auto input = words[6]; // builder word five
    if (outer == sites.image + sites.outerFirst && high - frame >= 0x274 && input == frame + 0x234)
        return 1;
    if (outer == sites.image + sites.outerSecond && high - frame >= 0x384 && input == frame + 0x344)
        return 2;
    return 0;
}
} // namespace

extern "C" void __cdecl RecordGetter(uintptr_t immediate, uintptr_t frame, uintptr_t receiver,
                                     uintptr_t entry) noexcept {
    const uintptr_t rva = immediate - sites.image;
    const auto late = __atomic_load_n(&outerLateGetterRva, __ATOMIC_ACQUIRE);
    if (rva == sites.first || rva == sites.repeat) {
        unsigned path = Classify(frame, entry, receiver);
        Count(&evidence->counts[(rva == sites.first ? firstUnknown : repeatUnknown) + path]);
        if (yawEvidence && rva == sites.repeat && path)
            ObserveR1Yaw(*yawEvidence, path, reinterpret_cast<uintptr_t*>(frame + 0x18));
        if (late && path)
            ObserveOuterGetter(rva, path, rva == sites.first, frame, receiver, entry);
#ifdef EIDOLONVR_ORIENTATION_FIXTURE
        if (rva == sites.repeat && path)
            ObserveFixtureOrientation(path, frame, receiver);
#endif
        return;
    }
    if (late && rva == late)
        ObserveOuterGetter(rva, 0, false, frame, receiver, entry);
    Count(&evidence->counts[unrelated]);
    if (rva < sites.size && __atomic_load_n(&evidence->unrelatedRvaPlusOne, __ATOMIC_RELAXED) == 0) {
        LONG empty = 0;
        __atomic_compare_exchange_n(&evidence->unrelatedRvaPlusOne, &empty, static_cast<LONG>(rva + 1),
                                    false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    }
}

static bool SlotMatches(void* volatile* slot, void* expected) noexcept {
    MEMORY_BASIC_INFORMATION region{};
    return !(reinterpret_cast<uintptr_t>(slot) & 3) && expected &&
        VirtualQuery(const_cast<void**>(slot), &region, sizeof(region)) == sizeof(region) &&
        region.State == MEM_COMMIT && region.Protect == PAGE_READONLY &&
        __atomic_load_n(slot, __ATOMIC_RELAXED) == expected;
}

GetterStatus PublishObservationSlot(void* volatile* slot, void* expected, void* thunk,
                                    ProtectPage protect) noexcept {
    if (!SlotMatches(slot, expected)) return wrongSlot;
    DWORD old = 0, ignored = 0;
    auto address = const_cast<void**>(slot);
    if (!protect(address, sizeof(*slot), PAGE_READWRITE, &old)) return protectFailed;
    bool published = old == PAGE_READONLY && InterlockedCompareExchangePointer(slot, thunk, expected) == expected;
    if (!protect(address, sizeof(*slot), old, &ignored)) {
        if (published) InterlockedCompareExchangePointer(slot, expected, thunk);
        protect(address, sizeof(*slot), old, &ignored);
        return protectionRestoreFailed;
    }
    return published ? installed : lostExchange;
}

GetterStatus InstallGetter(void* volatile* slot, void* expected, const GetterSites& location,
                          GetterEvidence& record, ProtectPage protect, YawEvidence* yaw) noexcept {
    if (!SlotMatches(slot, expected)) return wrongSlot;
    sites = location;
    evidence = &record;
    yawEvidence = yaw;
    getterOriginal = expected;
    const auto result = PublishObservationSlot(slot, expected, reinterpret_cast<void*>(&GetterThunk), protect);
    if (result == installed) InterlockedExchange(&getterEnabled, 1);
    return result;
}
