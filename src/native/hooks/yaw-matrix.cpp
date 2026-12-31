#include "getter.h"
#include "orientation.h"
#include "hmd-orientation.h"
#ifdef EIDOLON_WORLD
#include "../../render/optics.h"
#endif
#include <cmath>

namespace {
template <typename From, typename To>
To AsBits(From input) noexcept {
    static_assert(sizeof(From) == sizeof(To), "Float word size");
    To result;
    __builtin_memcpy(&result, &input, sizeof(result));
    return result;
}

bool Finite(uint32_t word) noexcept { return (word & 0x7f800000) != 0x7f800000; }

void Copy(uint32_t* target, const uint32_t* source) noexcept {
    for (unsigned i = 0; i < 16; ++i) target[i] = source[i];
}
} // namespace

bool BuildRealDYaw(const uint32_t* input, YawOrientation orientation, uint32_t* output) noexcept {
    const double s = orientation.sine, c = orientation.cosine;
    if (!std::isfinite(s) || !std::isfinite(c) || std::abs(s * s + c * c - 1.0) > 1e-12 ||
        !StockRealD(input)) return false;
    if (orientation.IsNeutral()) {
        Copy(output, input);
        return true;
    }
    // G1 row vectors use T(t) * Y * H(k). The unrotated eye center is (-t, 0, 0).
    const double k = AsBits<uint32_t, float>(input[8]), t = AsBits<uint32_t, float>(input[12]);
    const double row00 = c + s * k;
    const unsigned indices[] = {0, 2, 8, 10, 12, 14};
    uint32_t words[] = {
        AsBits<float, uint32_t>(static_cast<float>(row00)),
        AsBits<float, uint32_t>(static_cast<float>(s)),
        AsBits<float, uint32_t>(static_cast<float>(-s + c * k)),
        AsBits<float, uint32_t>(static_cast<float>(c)),
        AsBits<float, uint32_t>(static_cast<float>(t * row00)),
        AsBits<float, uint32_t>(static_cast<float>(t * s))
    };
    for (auto word : words) if (!Finite(word)) return false;
    Copy(output, input);
    for (unsigned i = 0; i < _countof(indices); ++i) output[indices[i]] = words[i];
    return true;
}

// The assembly caller saves and restores the game's FP/SIMD state.
extern "C" int __cdecl ComputeR1Yaw(const uint32_t* input, uint32_t* output) noexcept {
    constexpr YawOrientation fixedYaw{0.013089595571344441, 0.9999143275740070};
    return BuildRealDYaw(input, fixedYaw, output);
}

extern "C" int __cdecl ComputeStereoYaw(const uint32_t* left, const uint32_t* right,
                                        const HmdSnapshot* pose, uint32_t (*output)[16]) noexcept {
#ifdef EIDOLON_WORLD
    if (optics::enabled.load())
        return StockRealD(left) && StockRealD(right) && optics::build(left,right,*pose,output) ? 2 : 0;
#endif
    return BuildRealDYaw(left, pose->yaw, output[0]) && BuildRealDYaw(right, pose->yaw, output[1]);
}
