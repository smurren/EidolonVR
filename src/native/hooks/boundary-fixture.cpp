#include "stereo-boundary.h"
#ifdef EIDOLON_WORLD
#include "../../render/optics.h"
#include "../../render/pose-link.h"
#include <initializer_list>
#endif
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#ifdef EIDOLON_WORLD
uint32_t fixtureViews[2][40]{};
#endif
void* volatile* fixtureBoundaryGetter = nullptr;
extern volatile LONG stockCalls;
void FixtureBoundaryCallerReturn(), FixtureBoundaryStock(), FixtureBoundaryFirst(), FixtureBoundaryRepeat();
void FixtureBoundaryR0(), FixtureBoundaryR1(), FixtureBoundaryLate(), FixtureStock();
int FixtureCall(void* volatile*, void*, uint32_t);
uint32_t FixtureBoundaryDispatch(void* volatile*, void*, void*, unsigned);
}

namespace {
GetterOuterRecord record{};
void* volatile* outerSlot = nullptr;
uint32_t receiver[24]{};
uint32_t owner = 0;
bool betweenPassed = true;
HmdOrientation headset;
bool updateBetween = false;
constexpr uint32_t stock[2][16]{
#ifdef EIDOLON_WORLD
    {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0xbc100000,0,0x3f800000,0, 0x3d000000,0,0,0x3f800000},
    {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0x3c100000,0,0x3f800000,0, 0xbd000000,0,0,0x3f800000}
#else
    {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0x3C000000,0,0x3f800000,0, 0xBF000000,0,0,0x3f800000},
    {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0xBC000000,0,0x3f800000,0, 0x3F000000,0,0,0x3f800000}
#endif
};
struct {
    uint32_t input[16];
    bool replaced;
    unsigned count;
} consumed[2]{};
bool originalInputsIntact = true;

HmdSnapshot PublishYaw(double openVrDegrees, bool tracked = true,
                       bool recenter = false, DWORD age = 0) {
    const double angle = openVrDegrees * 0.01745329251994329577;
    const float sine = static_cast<float>(std::sin(angle)), cosine = static_cast<float>(std::cos(angle));
    const float matrix[3][4]{{cosine,0,sine,0}, {0,1,0,0}, {-sine,0,cosine,0}};
    return headset.Update(matrix, tracked, GetTickCount() - age, recenter);
}

bool ConsumedExpected(unsigned eye, const HmdSnapshot* pose, unsigned count = 1) {
    uint32_t expected[16];
    const bool changed = pose && pose->changesYaw;
    return consumed[eye].count == count && consumed[eye].replaced == changed &&
        BuildRealDYaw(stock[eye], changed ? pose->yaw : YawOrientation{}, expected) &&
        !std::memcmp(expected, consumed[eye].input, sizeof(expected));
}

bool IsPair(const OuterRecord& row, uint32_t depth, uint32_t generation) {
    return row.done && row.thread == GetCurrentThreadId() && row.depth == depth && row.steps == 4 &&
        row.flags == (r0Result | finalArray | finalR0 | finalR1) && row.viewIndex == 0 &&
        row.initialCount == 0 && row.finalCount == 2 &&
        row.entryPose == generation && row.r0Pose == generation && row.r1Pose == generation;
}

int Failed(int code, const OuterRecord& row, uint32_t result) {
    std::fprintf(stderr, "Boundary fixture %d: result=%08x calls=%ld done=%ld thread=%u depth=%u steps=%u flags=%u view=%u initial=%u final=%u pose=%u/%u/%u\n",
        code, result, stockCalls, row.done, row.thread, row.depth, row.steps, row.flags, row.viewIndex,
        row.initialCount, row.finalCount, row.entryPose, row.r0Pose, row.r1Pose);
    return code;
}

bool IsR0(const OuterRecord& row, uint32_t depth, uint32_t generation) {
    return row.done && row.depth == depth && row.steps == 2 && row.flags == (finalArray | finalR0) &&
        row.initialCount == 0 && row.finalCount == 1 && row.r0Pose == generation && row.r1Pose == 0;
}
} // namespace

extern "C" void FixtureBoundaryInputs(uint32_t* left, uint32_t* right, unsigned mode) {
    std::memcpy(left, stock[0], sizeof(stock[0]));
    std::memcpy(right, stock[1], sizeof(stock[1]));
    if (mode == 4) right[5] = 0;
}

extern "C" void FixtureBoundaryCheckInputs(const uint32_t* left, const uint32_t* right, unsigned mode) {
    uint32_t expected[16];
    std::memcpy(expected, stock[1], sizeof(expected));
    if (mode == 4) expected[5] = 0;
    originalInputsIntact &= !std::memcmp(left, stock[0], sizeof(stock[0])) &&
                           !std::memcmp(right, expected, sizeof(expected));
}

extern "C" void FixtureBoundaryConsume(const uint32_t* input, const uint32_t* original, unsigned eye) {
    if (eye >= _countof(consumed)) return;
    std::memcpy(consumed[eye].input, input, sizeof(consumed[eye].input));
#ifdef EIDOLON_WORLD
    std::memcpy(fixtureViews[eye]+24,input,64);
#endif
    consumed[eye].replaced = input != original;
    ++consumed[eye].count;
}

extern "C" void FixtureBoundaryBetween(unsigned mode) {
    betweenPassed &= FixtureCall(fixtureBoundaryGetter, receiver, receiver[23]) != 0;
    if (updateBetween) {
        const auto pose = PublishYaw(20);
        betweenPassed &= pose.valid && pose.relativeDegrees < -19.9;
        updateBetween = false;
    }
    if (!mode || mode == 2) InterlockedExchange(&record.outer.poseSequence, 42);
    if (mode == 2)
        betweenPassed &= FixtureBoundaryDispatch(outerSlot, &owner, receiver, 1) == 0x3959B00B;
}

int TestBoundaryFixture(bool tracking) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto rva = [base](auto address) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(address) - base); };
    GetterSites sites{base, 0x100000, rva(&FixtureBoundaryFirst), rva(&FixtureBoundaryRepeat),
                     rva(&FixtureBoundaryR0), rva(&FixtureBoundaryR1)};
    auto* slots = static_cast<void**>(VirtualAlloc(nullptr,4096,MEM_COMMIT | MEM_RESERVE,PAGE_READWRITE));
    if (!slots) return 1;
    slots[0] = reinterpret_cast<void*>(&FixtureStock);
    slots[1] = reinterpret_cast<void*>(&FixtureBoundaryStock);
    DWORD protection;
    if (!VirtualProtect(slots,4096,PAGE_READONLY,&protection)) return 2;
    fixtureBoundaryGetter = &slots[0];
    outerSlot = &slots[1];
    receiver[23] = 0xFEDCBA98;
    if (InstallGetter(fixtureBoundaryGetter, slots[0], sites, record.getter) != installed ||
        InstallOuterObserver(outerSlot, slots[1], reinterpret_cast<uintptr_t>(&FixtureBoundaryCallerReturn),
            rva(&FixtureBoundaryLate), record.outer, tracking ? &headset : nullptr) != installed) return 3;
    if (tracking) {
        auto run = [](unsigned mode) {
            std::memset(consumed, 0, sizeof(consumed));
            return FixtureBoundaryDispatch(outerSlot, &owner, receiver, mode) == 0x3959B00B &&
                   originalInputsIntact && betweenPassed;
        };
        InterlockedExchange(&record.outer.arm, 1);
        const auto identity = PublishYaw(0);
        if (!identity.valid || identity.rawDegrees != 0 || identity.changesYaw) return 20;
        const auto positive = PublishYaw(-30); // Positive Eidolon yaw looks right.
        if (!positive.valid || std::abs(positive.relativeDegrees - 30.) > 1e-5 ||
            positive.yaw.sine < 0.49999) return 21;
        updateBetween = true;
        if (!run(0) || !ConsumedExpected(0, &positive) || !ConsumedExpected(1, &positive) ||
            !record.outer.rows[0].done || record.outer.rows[0].flags != (30 | trackedR0 | trackedR1) ||
            record.outer.rows[0].entryPose != positive.sequence ||
            record.outer.rows[0].r0Pose != positive.sequence || record.outer.rows[0].r1Pose != positive.sequence ||
            stockCalls != 6) return Failed(22, record.outer.rows[0], 0);
        HmdSnapshot negative;
        if (!headset.TryLatch(GetTickCount(), negative) || negative.relativeDegrees > -19.9 ||
            !run(1) || !ConsumedExpected(0, &negative) || consumed[1].count || stockCalls != 10) return 23;
        if (!run(0) || !ConsumedExpected(0, &negative) || !ConsumedExpected(1, &negative)) return 24;
        const auto recentered = PublishYaw(20, true, true);
        if (recentered.changesYaw || recentered.rawDegrees > -19.9 ||
            !run(0) || !ConsumedExpected(0, nullptr) || !ConsumedExpected(1, nullptr)) return 25;
        const auto lost = PublishYaw(10, false, true);
        if (lost.valid || !run(0) || !ConsumedExpected(0, nullptr) || !ConsumedExpected(1, nullptr)) return 26;
        const auto recovered = PublishYaw(10);
        if (!recovered.valid || recovered.changesYaw) return 27;
        const auto stale = PublishYaw(-20, true, false, HmdPoseMaxAgeMs + 1);
        HmdSnapshot snapshot;
        if (stale.relativeDegrees < 29.9 || headset.TryLatch(GetTickCount(), snapshot) ||
            !run(0) || !ConsumedExpected(0, nullptr) || !ConsumedExpected(1, nullptr)) return 28;
        const auto fresh = PublishYaw(-20);
        if (!run(0) || !ConsumedExpected(0, &fresh) || !ConsumedExpected(1, &fresh)) return 29;
        if (!run(3) || !ConsumedExpected(0, &fresh) || !ConsumedExpected(1, nullptr)) return 30;
        if (!run(4) || !ConsumedExpected(0, nullptr) || consumed[1].replaced) return 31;
        if (!run(2) || !ConsumedExpected(0, nullptr, 2) || !ConsumedExpected(1, &fresh)) return 32;
        InterlockedExchange(&record.outer.reserved, OuterLimit);
        if (!run(0) || !ConsumedExpected(0, &fresh) || !ConsumedExpected(1, &fresh)) return 34;
#ifdef EIDOLON_WORLD
        Eye eyes[2]{};
        for (int i=0;i<2;++i) {
            eyes[i].eyeToHead={{{1,0,0,i?.032f:-.032f},{0,1,0,0},{0,0,1,0}}};
            eyes[i].projection={{{.9f,0,i?.08f:-.08f,0},{0,.95f,.01f,0},{0,0,-1,-.05f},{0,0,-1,0}}};
            optics::stock[i]={1.091308f,1.940104f,i?.009613f:-.009613f,0};
        }
        if (!optics::plan.configure(eyes)) return 35;
        optics::enabled=true;
        for (double angle:{0.,-23.}) {
            auto sample=PublishYaw(angle,true,angle==0.);
            if (angle!=0) {
                // Nonzero yaw with pitch and roll, then publish a different
                // pose inside the fixture's inter-eye callback.
                const float m[3][4]={{.424f,-.768f,-.48f,1},{.48f,.64f,-.6f,2},{.768f,.024f,.64f,3}};
                sample=headset.Update(m,true,GetTickCount(),false);
            }
            uint32_t wanted[2][16];
            if (!optics::build(stock[0],stock[1],sample,wanted)) return 36;
            updateBetween=true;
            if (!run(0)) return 37;
            if (!tracking::count || tracking::unreadable) return 40;
            const auto& saved=tracking::history[tracking::count-1];
            if (saved.pose.sequence!=sample.sequence ||
                std::memcmp(saved.pose.absolute,sample.absolute,sizeof(sample.absolute))) return 41;
            for (int eye=0;eye<2;++eye)
                if (!consumed[eye].replaced || std::memcmp(wanted[eye],consumed[eye].input,64) ||
                    std::memcmp(wanted[eye],saved.view[eye],48)) return 38;
        }
        if (tracking::count!=2 || !run(1) || tracking::count!=2) return 42;
        PublishYaw(0,false);
        if (!run(0) || !ConsumedExpected(0,nullptr) || !ConsumedExpected(1,nullptr)) return 39;
        optics::enabled=false;
        std::puts("PASS full rotation, neutral, mid-pair change, original inputs, returned view association, skipped R1 and loss");
#endif
        InterlockedExchange(&record.outer.arm, 0);
        if (!run(0) || !ConsumedExpected(0, nullptr) || !ConsumedExpected(1, nullptr)) return 33;
        std::puts("PASS OpenVR identity, signed yaw, nonzero recenter, tracking loss, stale fallback and recovery");
        std::puts("PASS live-path R0 and R1 consume the entry pose when the source changes between eyes");
        std::puts("PASS R1 skip retires pose, ambiguous and unrelated calls forward, malformed pair stays stock");
        std::puts("PASS both stock inputs, getter EAX, XMM0, counts and outer return preserved");
        std::puts("PASS paired yaw continues after the evidence buffer fills");
        return 0;
    }
    InterlockedExchange(&record.outer.arm, 1);
    InterlockedExchange(&record.outer.poseSequence, 41);
    const auto first = FixtureBoundaryDispatch(outerSlot,&owner,receiver,0);
    if (first != 0x3959B00B || !IsPair(record.outer.rows[0],0,41) || stockCalls != 6)
        return Failed(4,record.outer.rows[0],first);
    if (FixtureBoundaryDispatch(outerSlot,&owner,receiver,1) != 0x3959B00B ||
        !IsR0(record.outer.rows[1],0,42) || stockCalls != 10) return 5;
    InterlockedExchange(&record.outer.poseSequence, 41);
    if (FixtureBoundaryDispatch(outerSlot,&owner,receiver,2) != 0x3959B00B ||
        !IsPair(record.outer.rows[2],0,41) || !IsR0(record.outer.rows[3],1,42) || stockCalls != 20)
        return 6;
    if (FixtureBoundaryDispatch(outerSlot,&owner,receiver,3) != 0x3959B00B ||
        !record.outer.rows[4].done || !(record.outer.rows[4].flags & ambiguousOuter) ||
        (record.outer.rows[4].flags & finalR1)) return 7;
    InterlockedExchange(&record.outer.arm, 0);
    if (FixtureBoundaryDispatch(outerSlot,&owner,receiver,0) != 0x3959B00B || record.outer.reserved != 5 ||
        !betweenPassed) return 8;
    std::puts("PASS enclosing x86 call/return, exact getter forwarding and live two-record append");
    std::puts("PASS R0-only retirement, nested scope isolation and rejection of a different iteration");
    std::puts("PASS changed pose sequence between eyes stayed latched for the enclosing invocation");
    std::puts("PASS unrelated calls and disarmed observation preserve stock execution");
    return 0;
}
