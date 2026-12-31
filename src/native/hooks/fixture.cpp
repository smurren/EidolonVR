#include "getter.h"
#include <cstdio>
#include <cstring>
#include <d3d9.h>
#ifdef EIDOLON_GAMEPLAY
#include "../../render/world-update.h"
#ifdef EIDOLON_CONTROLS
#include "../../render/level-reference.h"
static bool TestChord() {
    controls::ThumbChord pad;
    constexpr WORD l=XINPUT_GAMEPAD_LEFT_THUMB,r=XINPUT_GAMEPAD_RIGHT_THUMB,b=l|r;
    auto check=[&](DWORD at,WORD raw,WORD stock=0,bool fire=false,bool eligible=true) {
        return pad.poll(raw,at,eligible)==fire && raw==stock;
    };
    return check(0,l) && check(60,0,l) && check(70,0) &&
        check(100,l) && check(220,l,l) && check(800,l,l) && check(900,0) &&
        check(1000,r,r) && check(1800,r,r) && check(1900,b) &&
        check(2549,b) && check(2550,b,0,true) && check(3500,b) && check(3600,l) && check(3700,0) &&
        check(3800,l) && check(3870,b) && check(4500,r) && check(4600,b) && check(5500,b) && check(5600,0) &&
        check(5700,b) && check(6250,l) && check(6500,l) && check(6600,0) &&
        check(6700,b) && check(7100,b,0,false,false) && check(7600,b) && check(7700,0) &&
        check(7800,b) && check(8450,b,0,true) && check(8500,0);
}
#endif

extern "C" void* worldTickOriginal;
extern "C" int __attribute__((thiscall)) WorldTickThunk(uintptr_t receiver,int mode,float delta);
static uintptr_t fixtureWorld=1;
static unsigned fixtureTicks=0;

static int __attribute__((thiscall)) StockWorldTick(uintptr_t receiver,int mode,float delta) {
    ++fixtureTicks;
    if (gameplay::stamp(GetCurrentThreadId()) || mode!=2 || delta!=.03125f) return -1;
    SetLastError(ERROR_RETRY);
    return static_cast<int>(receiver)+100;
}

static int TestWorldUpdates() {
#ifdef EIDOLON_CONTROLS
    if (!TestChord()) return 67;
#endif
    using namespace gameplay;
    const auto thread=GetCurrentThreadId();
    currentWorld=&fixtureWorld;
    gameThread=thread;
    worldTickOriginal=reinterpret_cast<void*>(&StockWorldTick);
    if (stamp(thread) || WorldTickThunk(1,2,.03125f)!=101 || GetLastError()!=ERROR_RETRY ||
        fixtureTicks!=1 || stamp(thread)!=1 || stamp(thread+1)) return 61;
    const auto left=stamp(thread);
    if (WorldTickThunk(99,2,.03125f)!=199 || stamp(thread)!=left || fixtureTicks!=2) return 62;
    if (WorldTickThunk(1,2,.03125f)!=101 || stamp(thread)==left || fixtureTicks!=3) return 63;
    fixtureWorld=2;
    if (stamp(thread) || WorldTickThunk(2,2,.03125f)!=102 || stamp(thread)!=3 ||
        updates.changes!=1 || updates.completed!=3 || fixtureTicks!=4) return 64;
    updates.begin(2);
    updates.begin(2);
    updates.end(2,2);
    if (stamp(thread) || updates.nested!=1) return 65;
    updates.end(2,2);
    if (stamp(thread)!=4 || updates.completed!=4) return 66;
    std::puts("world tick ABI: once-only forwarding, arguments, return and error preserved; stamps change only after current-world completion");
    return 0;
}
#endif

int TestFixtureOrientation(void* volatile* slot, void* receiver, uint32_t getterResult);
int TestBoundaryFixture(bool tracking = false);

extern "C" {
volatile LONG stockCalls = 0;
uintptr_t stockReturn = 0;
uint32_t stockFlags = 0;
alignas(16) uint32_t fixtureStockR0[16] = {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0xbc105278,0,0x3f800000,0, 0x3d346716,0,0,0x3f800000};
alignas(16) uint32_t fixtureStockR1[16] = {0x3f800000,0,0,0, 0,0x3f800000,0,0, 0x3c105278,0,0x3f800000,0, 0xbd346716,0,0,0x3f800000};
alignas(16) uint32_t fixtureConsumed[16]{}, fixtureSourceAfter[16]{};
uint32_t fixtureFirstEax, fixtureRepeatEax, fixtureXmm, fixtureMxcsr;
uint8_t fixturePointerChanged;
void FixtureStock();
int FixtureCall(void* volatile*, void*, uint32_t);
void FixtureOuter(void* volatile*, void*, int);
void FixtureOtherReturn(), FixtureFirstReturn(), FixtureRepeatReturn(), FixtureR0Return(), FixtureR1Return();
}

namespace {
unsigned protectCalls = 0;
BOOL WINAPI FailFirstRestore(LPVOID page, SIZE_T size, DWORD protection, PDWORD previous) {
    if (++protectCalls == 2) return FALSE;
    return VirtualProtect(page, size, protection, previous);
}
bool ReadOnly(void* address) {
    MEMORY_BASIC_INFORMATION region{};
    return VirtualQuery(address, &region, sizeof(region)) == sizeof(region) && region.Protect == PAGE_READONLY;
}
bool SameMatrix(const uint32_t* a, const uint32_t* b) {
    return std::memcmp(a, b, 64) == 0;
}
bool GoodAbi(uint32_t expected) {
    return fixtureFirstEax == expected && fixtureRepeatEax == expected &&
           fixtureXmm == 0x12345678 && fixtureMxcsr == 0x3f80;
}
} // namespace

int main(int argc, char** argv) {
#ifdef EIDOLON_GAMEPLAY
    if (argc == 2 && std::strcmp(argv[1], "gameplay") == 0) return TestWorldUpdates();
#endif
    if (argc == 2 && std::strcmp(argv[1], "boundary") == 0) return TestBoundaryFixture();
    if (argc == 2 && std::strcmp(argv[1], "headset") == 0) return TestBoundaryFixture(true);
    if (argc == 2 && std::strcmp(argv[1], "trace") == 0) {
        wchar_t modulePath[MAX_PATH];
        const DWORD size = GetFullPathNameW(L"d3d9.dll", _countof(modulePath), modulePath, nullptr);
        if (!size || size >= _countof(modulePath)) return 20;
        const HMODULE proxy = LoadLibraryExW(modulePath, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!proxy) return 21;
        const auto create = reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(proxy, "Direct3DCreate9"));
        const auto begin = reinterpret_cast<decltype(&D3DPERF_BeginEvent)>(GetProcAddress(proxy, "D3DPERF_BeginEvent"));
        const auto end = reinterpret_cast<decltype(&D3DPERF_EndEvent)>(GetProcAddress(proxy, "D3DPERF_EndEvent"));
        if (!create || !begin || !end) return 22;
        auto* api = create(D3D_SDK_VERSION);
        if (!api) return 23;
        begin(0, L"EidolonVR trace layer fixture");
        api->GetAdapterCount();
        end();
        api->Release();
        return 0;
    }
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto rva = [base](auto address) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(address) - base); };
    GetterSites sites{base, 0x100000, rva(&FixtureFirstReturn), rva(&FixtureRepeatReturn),
                     rva(&FixtureR0Return), rva(&FixtureR1Return)};
    static GetterEvidence evidence{};
    static YawEvidence yaw{};
    auto raw = VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!raw) return 1;
    auto slot = static_cast<void* volatile*>(raw);
    auto original = reinterpret_cast<void*>(&FixtureStock);
    *slot = original;
    DWORD old = 0;
    if (!VirtualProtect(raw, sizeof(void*), PAGE_READONLY, &old)) return 2;
    if (InstallGetter(slot, reinterpret_cast<void*>(&FixtureCall), sites, evidence) != wrongSlot ||
        *slot != original || !ReadOnly(raw)) return 3;
    if (InstallGetter(slot, original, sites, evidence, FailFirstRestore) != protectionRestoreFailed ||
        *slot != original || !ReadOnly(raw) || protectCalls != 3) return 4;
    if (InstallGetter(slot, original, sites, evidence, VirtualProtect, &yaw) != installed ||
        *slot == original || !ReadOnly(raw)) return 5;
    uint32_t receiver[24]{};
    receiver[23] = 0xFEDCBA98;
    if (argc == 2 && std::strcmp(argv[1], "orientation") == 0)
        return TestFixtureOrientation(slot, receiver, receiver[23]);
    if (!FixtureCall(slot, receiver, receiver[23]) || stockCalls != 1 ||
        stockReturn != reinterpret_cast<uintptr_t>(&FixtureOtherReturn) || !(stockFlags & 1) ||
        evidence.counts[unrelated] != 1 || evidence.unrelatedRvaPlusOne != static_cast<LONG>(rva(&FixtureOtherReturn) + 1))
        return 6;
    for (int path = 0; path < 3; ++path) FixtureOuter(slot, receiver, path);
    if (stockCalls != 7 || stockReturn != reinterpret_cast<uintptr_t>(&FixtureRepeatReturn)) return 7;
    for (int bucket = firstUnknown; bucket <= repeatR1; ++bucket)
        if (evidence.counts[bucket] != 1) return 8;
    if (yaw.state != yawIdle || fixturePointerChanged || !GoodAbi(receiver[23])) return 10;
    evidence.counts[unrelated] = 0x7fffffff;
    receiver[23] = 0;
    if (!FixtureCall(slot, receiver, 0) || evidence.counts[unrelated] != 0x7fffffff || stockCalls != 8)
        return 9;

    receiver[23] = 0xFEDCBA98;
    InterlockedExchange(&yaw.arm, 1);
    FixtureOuter(slot, receiver, 2);
    if (yaw.state != yawIdle || fixturePointerChanged || !GoodAbi(receiver[23]) || stockCalls != 10) return 11;
    FixtureOuter(slot, receiver, 0);
    if (yaw.state != yawIdle || yaw.r0Recorded != 2 || fixturePointerChanged ||
        !SameMatrix(yaw.r0, fixtureStockR0) || !SameMatrix(fixtureConsumed, fixtureStockR0) ||
        !GoodAbi(receiver[23]) || stockCalls != 12) return 12;
    if (argc == 2) {
        fixtureStockR1[8] = 0x7f800000;
        FixtureOuter(slot, receiver, 1);
        if (yaw.state != yawRejected || fixturePointerChanged || yaw.originalUnchanged ||
            !SameMatrix(fixtureConsumed, fixtureStockR1) || !GoodAbi(receiver[23]) || stockCalls != 14) return 13;
        fixtureStockR1[8] = 0x3c105278;
        FixtureOuter(slot, receiver, 1);
        if (yaw.state != yawRejected || fixturePointerChanged || !SameMatrix(fixtureConsumed, fixtureStockR1) ||
            !GoodAbi(receiver[23]) || stockCalls != 16) return 14;
        std::puts("PASS malformed R1 operand left the argument unchanged and disarmed the experiment");
        return 0;
    }

    // The independent expected words are from the accepted G1 +0.75 degree transaction.
    constexpr uint32_t expectedYaw[16] = {
        0x3f8000f9,0,0x3c5675be,0, 0,0x3f800000,0,0, 0xbb8c4ce1,0,0x3f7ffa63,0,
        0xbd346874,0,0xba172126,0x3f800000
    };
    FixtureOuter(slot, receiver, 1);
    if (yaw.state != yawApplied || yaw.arm != 2 || !fixturePointerChanged || yaw.originalUnchanged != 1 ||
        !SameMatrix(yaw.original, fixtureStockR1) || !SameMatrix(fixtureSourceAfter, fixtureStockR1) ||
        !SameMatrix(yaw.changed, expectedYaw) || !SameMatrix(fixtureConsumed, expectedYaw) ||
        !GoodAbi(receiver[23]) || stockCalls != 14) return 15;
    FixtureOuter(slot, receiver, 1);
    if (yaw.state != yawFollowingStock || fixturePointerChanged ||
        !SameMatrix(yaw.following, fixtureStockR1) || !SameMatrix(fixtureConsumed, fixtureStockR1) ||
        !GoodAbi(receiver[23]) || stockCalls != 16) return 16;
    std::puts("PASS x86 ECX/stack/register/flags, exact EAX, once-only stock forwarding and caller frame labels");
    std::puts("PASS wrong slot refusal, expected exchange, protection restoration and restore-failure rollback");
    std::puts("PASS fixed-size counters, saturation, unrelated callers and unclassified builder calls");
    std::puts("PASS R0 unchanged, one R1 copy consumed after getter return, exact G1 yaw words, stock R1 follows");
    std::puts("PASS source bytes, stock getter EAX, XMM0 and MXCSR retained across yaw processing");
    // The published thunk, result buffer and receiver stay valid until this fixture exits.
    return 0;
}
