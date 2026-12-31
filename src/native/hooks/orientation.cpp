#include "orientation.h"
#include <cmath>
#include <windows.h>

double WrapYawDegrees(double value) noexcept {
    const double wrapped = std::remainder(value, 360.0);
    return wrapped == 180.0 ? -180.0 : wrapped;
}

YawOrientation YawFromDegrees(double degrees) noexcept {
    if (degrees == 0) return {};
    if (degrees == -180.0) return {0, -1};
    constexpr double radiansPerDegree = 0.01745329251994329577;
    return {std::sin(degrees * radiansPerDegree), std::cos(degrees * radiansPerDegree)};
}

bool SyntheticOrientation::SetYaw(double degrees) noexcept {
    available_ = std::isfinite(degrees);
    if (available_) current_ = WrapYawDegrees(degrees);
    return available_;
}

bool SyntheticOrientation::Recenter() noexcept {
    if (!available_) return false;
    neutral_ = current_;
    return true;
}

bool SyntheticOrientation::TrySample(YawOrientation& orientation) const noexcept {
    orientation = {};
    if (!enabled_ || !available_) return false;
    orientation = YawFromDegrees(WrapYawDegrees(current_ - neutral_));
    return true;
}

bool OrientationPair::Begin(uintptr_t builderFrame, uintptr_t enclosingFrame, uintptr_t receiver,
                            const uint32_t* left, const uint32_t* right, YawOrientation orientation) noexcept {
    const auto leftAddress = reinterpret_cast<uintptr_t>(left);
    const auto rightAddress = reinterpret_cast<uintptr_t>(right);
    // Refuse nested begins and require two independent, aligned input ranges.
    if (thread_ || !builderFrame || !enclosingFrame || !receiver || !left || !right ||
        ((leftAddress | rightAddress) & 15) ||
        (leftAddress < rightAddress ? rightAddress - leftAddress : leftAddress - rightAddress) < 64)
        return false;
    // Prepare both copies before publishing either. This also checks both operands
    // for identity mode, where the original pointers are left in place.
    if (!BuildRealDYaw(left, orientation, copies_[0]) || !BuildRealDYaw(right, orientation, copies_[1]))
        return false;

    // A neutral pair still reports both authenticated visits. Use null sources
    // to signal that no pointer should be replaced.
    inputs_[0] = orientation.IsNeutral() ? nullptr : left;
    inputs_[1] = orientation.IsNeutral() ? nullptr : right;
    frame_ = builderFrame;
    enclosing_ = enclosingFrame;
    receiver_ = receiver;
    next_ = 1;
    thread_ = NtCurrentTeb();
    return true;
}

bool OrientationPair::End() noexcept {
    if (thread_ != NtCurrentTeb()) return false;
    const bool completed = next_ == 3;
    thread_ = nullptr;
    frame_ = enclosing_ = receiver_ = 0;
    inputs_[0] = inputs_[1] = nullptr;
    next_ = 0;
    return completed;
}
