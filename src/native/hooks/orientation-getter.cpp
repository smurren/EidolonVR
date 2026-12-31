#include "orientation.h"
#include <windows.h>

// This file is compiled without FP or SIMD. Composition happens before the
// fixture enters either builder, outside the getter.
void OrientationPair::Substitute(unsigned path, uintptr_t frame, uintptr_t receiver) noexcept {
    if (thread_ != NtCurrentTeb() || frame != frame_ || receiver != receiver_ ||
        path != next_ || path < 1 || path > 2)
        return;
    auto* words = reinterpret_cast<uintptr_t*>(frame);
    if (words[0] != enclosing_) return;
    const unsigned eye = path - 1;
    if (inputs_[eye]) {
        if (words[6] != reinterpret_cast<uintptr_t>(inputs_[eye])) return;
        words[6] = reinterpret_cast<uintptr_t>(copies_[eye]);
    }
    ++next_;
}

// Fixture-owned pointer, installed and cleared at the explicit pair boundary.
// No game-facing path publishes this pointer.
OrientationPair* fixtureOrientationPair = nullptr;

void ObserveFixtureOrientation(unsigned path, uintptr_t frame, uintptr_t receiver) noexcept {
    if (fixtureOrientationPair) fixtureOrientationPair->Substitute(path, frame, receiver);
}
