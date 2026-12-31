#pragma once
#include <cstdint>

struct YawOrientation {
    double sine = 0, cosine = 1;
    bool IsNeutral() const noexcept { return sine == 0 && cosine == 1; }
};

double WrapYawDegrees(double degrees) noexcept;
YawOrientation YawFromDegrees(double degrees) noexcept;

// The synthetic source is driven by one owner. The neutral belongs to the pose
// source and never depends on the game's camera or the previous neutral.
class SyntheticOrientation {
public:
    void SetEnabled(bool enabled) noexcept { enabled_ = enabled; }
    bool SetYaw(double degrees) noexcept;
    bool Recenter() noexcept;
    bool TrySample(YawOrientation& orientation) const noexcept;

private:
    double current_ = 0, neutral_ = 0;
    bool enabled_ = false, available_ = false;
};

bool BuildRealDYaw(const uint32_t* input, YawOrientation orientation, uint32_t* output) noexcept;

// Both builders borrow their own immutable copy only during the owning pair.
// The owner must authenticate the pair before the first eye reaches the getter.
class OrientationPair {
public:
    bool Begin(uintptr_t builderFrame, uintptr_t enclosingFrame, uintptr_t receiver,
               const uint32_t* left, const uint32_t* right, YawOrientation orientation) noexcept;
    void Substitute(unsigned path, uintptr_t frame, uintptr_t receiver) noexcept;
    bool End() noexcept;

private:
    alignas(16) uint32_t copies_[2][16]{};
    const uint32_t* inputs_[2]{};
    const void* thread_ = nullptr;
    uintptr_t frame_ = 0, enclosing_ = 0, receiver_ = 0;
    unsigned next_ = 0;
};
