#include "orientation.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <windows.h>

extern "C" {
extern volatile LONG stockCalls;
extern uint32_t fixtureStockR0[16], fixtureStockR1[16];
extern uint32_t fixtureConsumed[16], fixtureSourceAfter[16];
extern uint32_t fixtureFirstEax, fixtureRepeatEax, fixtureXmm, fixtureMxcsr;
extern uint8_t fixturePointerChanged;
int FixtureCall(void* volatile*, void*, uint32_t);
void FixtureOuter(void* volatile*, void*, int);
}
extern OrientationPair* fixtureOrientationPair;

namespace {
using Words = std::array<uint32_t, 16>;
using Matrix = std::array<double, 16>;
constexpr double radians = 0.01745329251994329577;

struct FixturePair {
    OrientationPair storage;
    SyntheticOrientation& source;
    void* volatile* slot;
    void* receiver;
    uint32_t getterResult;
    bool changeDuringPair;
    double nextYaw;
    Words leftResult{}, leftSource{};
    bool started = false, completed = false, leftChanged = false, leftAbi = false, interferenceStock = false;
};
FixturePair* active = nullptr;

Words Snapshot(const uint32_t* data) {
    Words result;
    std::memcpy(result.data(), data, sizeof(result));
    return result;
}

bool GetterAbi(uint32_t value) {
    return fixtureFirstEax == value && fixtureRepeatEax == value &&
           fixtureXmm == 0x12345678 && fixtureMxcsr == 0x3f80;
}

double Float(uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix result{};
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col)
            for (unsigned j = 0; j < 4; ++j)
                result[row*4+col] += a[row*4+j] * b[j*4+col];
    return result;
}

bool MatchesExpected(const Words& test, const Words& stock, double degrees) {
    if (degrees == 0) return test == stock;
    const double s = std::sin(degrees * radians), c = std::cos(degrees * radians);
    const double t = Float(stock[12]), k = Float(stock[8]);
    const Matrix translation{1,0,0,0, 0,1,0,0, 0,0,1,0, t,0,0,1};
    const Matrix rotation{c,0,s,0, 0,1,0,0, -s,0,c,0, 0,0,0,1};
    const Matrix shear{1,0,0,0, 0,1,0,0, k,0,1,0, 0,0,0,1};
    const Matrix expected = Multiply(Multiply(translation, rotation), shear);
    const double measured = std::atan2(Float(test[2]), Float(test[10])) / radians;
    if (std::abs(std::remainder(measured - degrees, 360.0)) > 0.00001) return false;
    for (unsigned i = 0; i < 16; ++i)
        if (!(std::abs(Float(test[i]) - expected[i]) < 0.000001)) return false;
    // Keep the original stereo centers fixed. Each changed matrix still maps
    // its distinct stock eye center (-t,0,0,1) to (0,0,0,1).
    for (unsigned col = 0; col < 4; ++col) {
        const double mapped = -t * Float(test[col]) + Float(test[12+col]);
        if (!(std::abs(mapped - (col == 3 ? 1.0 : 0.0)) < 0.000001)) return false;
    }
    return true;
}
} // namespace

extern "C" void __cdecl FixturePairBegin(uintptr_t stack, uintptr_t enclosing, uintptr_t receiver) {
    YawOrientation orientation;
    if (!active->source.TrySample(orientation)) return;
    // The fixture has staged both distinct locals and knows it will call both
    // builders with this exact S, so it can explicitly scope the pair here.
    active->started = active->storage.Begin(stack - 8, enclosing, receiver,
        reinterpret_cast<const uint32_t*>(stack + 0x22c),
        reinterpret_cast<const uint32_t*>(stack + 0x33c), orientation);
    if (active->started) fixtureOrientationPair = &active->storage;
}

extern "C" void __cdecl FixtureBetweenEyes() {
    auto& pair = *active;
    pair.leftResult = Snapshot(fixtureConsumed);
    pair.leftSource = Snapshot(fixtureSourceAfter);
    pair.leftChanged = fixturePointerChanged != 0;
    pair.leftAbi = GetterAbi(pair.getterResult);

    if (pair.changeDuringPair) pair.source.SetYaw(pair.nextYaw);
    const bool unrelated = FixtureCall(pair.slot, pair.receiver, pair.getterResult) != 0;
    // This call authenticates as R1 at its getter but belongs to a different
    // enclosing stack frame. It must neither borrow a copy nor consume the latch.
    FixtureOuter(pair.slot, pair.receiver, 1);
    pair.interferenceStock = unrelated && !fixturePointerChanged && GetterAbi(pair.getterResult) &&
        Snapshot(fixtureConsumed) == Snapshot(fixtureStockR1);
}

extern "C" void __cdecl FixturePairEnd() {
    if (fixtureOrientationPair) {
        active->completed = active->storage.End();
        fixtureOrientationPair = nullptr;
    }
}

int TestFixtureOrientation(void* volatile* slot, void* receiver, uint32_t getterResult) {
    SyntheticOrientation source;
    const auto test = [&](const char* label, double degrees, bool expectPair, bool update = false, double next = 0.0) {
        const auto left = Snapshot(fixtureStockR0), right = Snapshot(fixtureStockR1);
        FixturePair pair{{}, source, slot, receiver, getterResult, update, next};
        const LONG initialCalls = stockCalls;
        active = &pair;
        FixtureOuter(slot, receiver, 3);
        active = nullptr;
        const auto rightResult = Snapshot(fixtureConsumed);
        const bool changed = expectPair && degrees != 0;
        const bool scope = pair.started == expectPair && pair.completed == expectPair && !fixtureOrientationPair;
        const bool pointers = pair.leftChanged == changed && (fixturePointerChanged != 0) == changed;
        const bool abi = pair.leftAbi && GetterAbi(getterResult) && stockCalls == initialCalls + 7;
        const bool sources = pair.leftSource == left && Snapshot(fixtureSourceAfter) == right &&
            Snapshot(fixtureStockR0) == left && Snapshot(fixtureStockR1) == right;
        const bool leftMatches = MatchesExpected(pair.leftResult,left,degrees);
        const bool rightMatches = MatchesExpected(rightResult,right,degrees);
        if (!scope || !pointers || !abi || !sources || !pair.interferenceStock ||
            pair.leftResult == rightResult || !leftMatches || !rightMatches) {
            std::fprintf(stderr, "Orientation fixture failed: %s (scope=%d pointers=%d abi=%d sources=%d nested=%d left=%d right=%d)\n",
                         label, scope, pointers, abi, sources, pair.interferenceStock, leftMatches, rightMatches);
            return false;
        }
        return true;
    };

    source.SetEnabled(true);
    if (!test("unavailable", 0, false)) return 31;
    source.SetEnabled(false);
    source.SetYaw(20);
    if (!test("disabled", 0, false)) return 32;
    source.SetEnabled(true);
    source.SetYaw(0);
    if (!test("identity", 0, true)) return 33;
    source.SetYaw(20);
    if (!test("positive yaw latched across a negative update", 20, true, true, -20) ||
        !test("next pair receives negative yaw", -20, true)) return 34;
    source.SetYaw(35);
    if (!source.Recenter() || !test("nonzero recenter", 0, true)) return 35;
    source.SetYaw(43);
    if (!test("additional yaw after recenter", 8, true)) return 36;
    for (int i = 0; i < 32; ++i) if (!source.Recenter()) return 37;
    if (!test("repeated recenter", 0, true)) return 38;
    source.SetYaw(179);
    if (!source.Recenter()) return 39;
    source.SetYaw(-179);
    if (!test("positive yaw across wrap", 2, true) || !source.Recenter()) return 40;
    source.SetYaw(179);
    if (!test("negative yaw across wrap", -2, true)) return 41;
    source.SetYaw(1);
    if (!test("exact half-turn", -180, true)) return 42;
    if (source.SetYaw(std::numeric_limits<double>::quiet_NaN()) || source.Recenter() ||
        !test("NaN pose unavailable", 0, false) ||
        source.SetYaw(std::numeric_limits<double>::infinity()) || !test("infinite pose unavailable", 0, false))
        return 43;
    source.SetYaw(-177);
    if (!test("valid pose resumes at prior neutral", 2, true)) return 44;
    const uint32_t saved = fixtureStockR1[5];
    fixtureStockR1[5] = 0;
    const bool refused = test("malformed R1 prevents both substitutions", 0, false);
    fixtureStockR1[5] = saved;
    if (!refused) return 45;

    std::puts("PASS shared fixture pair used one orientation across a mid-pair input change and ignored unrelated and nested calls");
    std::puts("PASS identity, disabled and unavailable input, signed yaw, recenter, repeated recenter and both wrap directions");
    std::puts("PASS both stereo centers and original inputs preserved, malformed operand rejected before either substitution");
    std::puts("PASS exact getter ABI, forwarding and return values across all shared orientation cases");
    return 0;
}
