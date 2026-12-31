#include "stereo-boundary.h"
#ifdef EIDOLON_WORLD
#include "../../render/pose-link.h"
#include "../../render/optics.h"
namespace precision {inline thread_local float local[3];}
#endif
#ifdef EIDOLON_GAMEPLAY
#include "../../render/world-update.h"
#include "../../render/weather.h"
extern "C" {
void* worldTickOriginal=nullptr;
void WorldTickThunk();

void BeginWorldTick(uintptr_t receiver) noexcept {
    const auto error=GetLastError();
    if (GetCurrentThreadId()==gameplay::gameThread) gameplay::updates.begin(receiver);
    else ++gameplay::updates.foreign;
    SetLastError(error);
}

void EndWorldTick(uintptr_t receiver) noexcept {
    const auto error=GetLastError();
    if (GetCurrentThreadId()==gameplay::gameThread)
    {
        gameplay::updates.end(receiver,*gameplay::currentWorld);
        if(gameplay::updates.stamp(*gameplay::currentWorld) && receiver==gameplay::updates.completedWorld)
            rain::observe(receiver,gameplay::updates.sequence);
    }
    SetLastError(error);
}
}
#endif
#include <new>

extern "C" {
void* outerOriginal = nullptr;
uintptr_t outerCaller = 0;
volatile LONG* outerArm = nullptr;
uint32_t outerLateGetterRva = 0;
void OuterThunk();
void OuterStockReturn();
int ReadPairRecordsPreservingFp(const void* address, uintptr_t* output, size_t bytes);
#ifdef EIDOLON_WORLD
void RememberViewsPreservingFp(const HmdSnapshot*,const LONGLONG*,const uintptr_t*);
#endif
int ComputeStereoYawPreservingFp(const uint32_t* left, const uint32_t* right,
                                const HmdSnapshot* pose, uint32_t (*output)[16]);
}

namespace {
constexpr uintptr_t outerLocals = 0x3f4, arrayOffset = 0x384, builderFrameOffset = 0x20;
constexpr uintptr_t leftInputOffset = 0x214, rightInputOffset = 0x324;
constexpr DWORD sampleIntervalMs = 400;
constexpr uint32_t noValue = 0xffffffffu;
OuterEvidence* evidence = nullptr;
HmdOrientation* orientation = nullptr;
OuterYawSample* yawSamples = nullptr;
uint32_t lateReturn = 0;
DWORD depthSlot = TLS_OUT_OF_INDEXES;
volatile DWORD lastSample = 0;

struct Invocation {
    OuterRecord* row;
    uintptr_t viewport, receiver, teb, r0Returned;
    uint32_t priorDepth;
    uintptr_t builder;
    HmdSnapshot pose;
    OuterRecord scratch;
    uint32_t rightShear, rightTranslation;
    bool replace;
#ifdef EIDOLON_WORLD
    LONGLONG enteredQpc;
    bool projected;
#endif
#ifdef EIDOLON_GAMEPLAY
    bool updateChanged;
#endif
    alignas(16) uint32_t copies[2][16];
};
#ifdef EIDOLON_WORLD
static_assert(sizeof(Invocation)<=400 && alignof(Invocation)==16,"World thunk stack allocation");
#else
static_assert(sizeof(Invocation) <= 272 && alignof(Invocation) == 16, "Outer thunk stack allocation");
#endif

const NT_TIB* Stack() noexcept { return reinterpret_cast<const NT_TIB*>(NtCurrentTeb()); }

bool WithinStack(uintptr_t address, uintptr_t entry, uintptr_t size) noexcept {
    const auto* tib = Stack();
    const auto high = reinterpret_cast<uintptr_t>(tib->StackBase);
    return !(address & 3) && address > entry && address >= reinterpret_cast<uintptr_t>(tib->StackLimit) &&
           high >= address && high - address >= size;
}

Invocation* Active(uintptr_t outer, uintptr_t viewport, uintptr_t entry) noexcept {
    if (!WithinStack(outer, entry, 16 + sizeof(Invocation))) return nullptr;
    const auto* words = reinterpret_cast<const uintptr_t*>(outer);
    if (words[1] != reinterpret_cast<uintptr_t>(&OuterStockReturn) || words[2] != viewport) return nullptr;
    auto* invocation = reinterpret_cast<Invocation*>(outer + 16);
    return invocation->row && invocation->teb == reinterpret_cast<uintptr_t>(Stack()) &&
           invocation->viewport == viewport ? invocation : nullptr;
}

bool ReadArray(uintptr_t address, uintptr_t entry, uint32_t& count) noexcept {
    if (!WithinStack(address, entry, 12)) return false;
    const auto* header = reinterpret_cast<const uint32_t*>(address);
    count = header[1];
    return count <= 32 && count <= header[2] && (!count || header[0]);
}

OuterRecord* ReserveRow() noexcept {
    LONG reserved = __atomic_load_n(&evidence->reserved, __ATOMIC_RELAXED);
    for (;;) {
        if (reserved >= static_cast<LONG>(OuterLimit)) {
            InterlockedExchange(&evidence->overflow, 1);
            return nullptr;
        }
        if (__atomic_compare_exchange_n(&evidence->reserved, &reserved, reserved + 1, false,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) break;
    }
    return &evidence->rows[reserved];
}

void ApplyYaw(Invocation& invocation, uintptr_t* words, uintptr_t locals,
              uintptr_t entry, unsigned path) noexcept {
    auto& row = *invocation.row;
    if (!invocation.pose.valid || invocation.priorDepth || (row.flags & rejectedYawPair)) return;
    const auto left = locals + leftInputOffset, right = locals + rightInputOffset;
    if (path == 1) {
        const auto* leftInput = reinterpret_cast<const uint32_t*>(left);
        const auto* rightInput = reinterpret_cast<const uint32_t*>(right);
        if (words[6] != left || !WithinStack(left, entry, 64) || !WithinStack(right, entry, 64) ||
            ((left | right) & 15)) {
            row.flags |= rejectedYawPair;
            return;
        }
        // An optical correction also needs both copies at neutral yaw.
        const int prepared = ComputeStereoYawPreservingFp(leftInput,rightInput,&invocation.pose,invocation.copies);
#ifdef EIDOLON_WORLD
        invocation.projected=prepared==2;
#endif
        invocation.replace = invocation.pose.changesYaw || prepared==2;
        if (!prepared) {
            row.flags |= rejectedYawPair;
            return;
        }
        invocation.rightShear = rightInput[8];
        invocation.rightTranslation = rightInput[12];
    } else {
        const auto* input = reinterpret_cast<const uint32_t*>(right);
        if (!(row.flags & trackedR0) || words[6] != right || !WithinStack(right, entry, 64) ||
            !StockRealD(input) || input[8] != invocation.rightShear || input[12] != invocation.rightTranslation) {
            row.flags |= rejectedYawPair;
            return;
        }
    }
    if (invocation.replace)
        words[6] = reinterpret_cast<uintptr_t>(invocation.copies[path - 1]);
#ifdef EIDOLON_CONTROLS
    if (invocation.projected && gameplay::gameThread==GetCurrentThreadId() &&
        words[4]==locals+0xdc && WithinStack(words[4],entry,sizeof(controls::Rotation))) {
        controls::eye=path-1;
        controls::stockLocation=words[3]==locals+0x58 && WithinStack(words[3],entry,12)
            ? reinterpret_cast<const void*>(words[3]) : nullptr;
        controls::expected=reinterpret_cast<const controls::Rotation*>(words[4]);
    }
#endif
#ifdef EIDOLON_WORLD
    optics::pendingEye=invocation.projected?path-1:2; if(invocation.projected)__builtin_memcpy(precision::local,invocation.copies[path-1]+12,12);
#endif
    row.flags |= path == 1 ? trackedR0 : trackedR1;
}
} // namespace

extern "C" void BeginOuter(Invocation* invocation, uintptr_t receiver, uintptr_t viewport) noexcept {
    invocation = new (invocation) Invocation;
    invocation->row = nullptr;
    const DWORD error = GetLastError();
    OuterRecord* selected = nullptr;
    if (orientation) {
        const auto now = GetTickCount();
        auto previous = __atomic_load_n(&lastSample, __ATOMIC_RELAXED);
        if (now - previous >= sampleIntervalMs &&
            __atomic_compare_exchange_n(&lastSample, &previous, now, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            selected = ReserveRow();
        if (!selected) {
            invocation->scratch = {};
            selected = &invocation->scratch;
        }
        if (!orientation->TryLatch(now, invocation->pose)) invocation->pose.valid = false;
#ifdef EIDOLON_WORLD
        LARGE_INTEGER tick{};
        QueryPerformanceCounter(&tick);
        invocation->enteredQpc=tick.QuadPart;
        if (optics::enabled.load() && !invocation->pose.valid) ++optics::inactiveCameras;
        invocation->projected=false;
#endif
        if (yawSamples && selected != &invocation->scratch) {
            auto& sample = yawSamples[selected - evidence->rows];
            // Integer copies keep the observer independent of the game's FP environment.
            __builtin_memcpy(&sample.rawDegrees, &invocation->pose.rawDegrees, sizeof(double));
            __builtin_memcpy(&sample.relativeDegrees, &invocation->pose.relativeDegrees, sizeof(double));
            sample.sampledAt = invocation->pose.sampledAt;
            sample.enteredAt = now;
        }
    } else {
        selected = ReserveRow();
        if (!selected) {
            SetLastError(error);
            return;
        }
    }

    auto& row = *selected;
    SetLastError(ERROR_SUCCESS);
    const auto depth = reinterpret_cast<uintptr_t>(TlsGetValue(depthSlot));
    const bool canNest = (depth || GetLastError() == ERROR_SUCCESS) && depth < 32;
    if (canNest && TlsSetValue(depthSlot, reinterpret_cast<void*>(depth + 1))) {
        invocation->row = &row;
        invocation->receiver = receiver;
        invocation->viewport = viewport;
        invocation->teb = reinterpret_cast<uintptr_t>(Stack());
        invocation->r0Returned = 0;
        invocation->priorDepth = depth;
        invocation->builder = 0;
        row.thread = GetCurrentThreadId();
#ifdef EIDOLON_GAMEPLAY
        invocation->pose.worldUpdate = orientation ? gameplay::stamp(row.thread) : 0;
        invocation->updateChanged = false;
        if (!orientation) invocation->projected = false;
#endif
        row.depth = depth;
        row.viewIndex = row.initialCount = row.finalCount = noValue;
        row.entryPose = orientation ? (invocation->pose.valid && !depth ? invocation->pose.sequence : 0) :
            __atomic_load_n(&evidence->poseSequence, __ATOMIC_RELAXED);
    } else {
        row.flags = ambiguousOuter;
        InterlockedExchange(&row.done, 1);
    }
    SetLastError(error);
}

extern "C" void EndOuter(Invocation* invocation) noexcept {
    if (!invocation->row) return;
#ifdef EIDOLON_CONTROLS
    if (gameplay::gameThread==GetCurrentThreadId() && !invocation->priorDepth) controls::expected=nullptr;
#endif
    const DWORD error = GetLastError();
#ifdef EIDOLON_GAMEPLAY
    auto& row=*invocation->row;
    constexpr uint32_t complete=r0Result|finalArray|finalR0|finalR1|trackedR0|trackedR1;
    if (gameplay::currentWorld && invocation->projected && row.flags==complete) {
        if (invocation->updateChanged || invocation->pose.worldUpdate!=gameplay::stamp(row.thread))
            ++gameplay::mixed;
        else if (invocation->pose.worldUpdate) ++gameplay::coherent;
        else ++gameplay::missing;
    }
#endif
    if (!TlsSetValue(depthSlot, reinterpret_cast<void*>(invocation->priorDepth)))
        invocation->row->flags |= ambiguousOuter;
    if (invocation->row != &invocation->scratch)
        InterlockedExchange(&invocation->row->done, 1);
    invocation->row = nullptr;
    SetLastError(error);
}

extern "C" int ReadPairRecords(const void* address, uintptr_t* output, size_t bytes) noexcept {
    SIZE_T received = 0;
    const DWORD error = GetLastError();
    const bool read = ReadProcessMemory(GetCurrentProcess(), address, output, bytes, &received) &&
                      received == bytes;
    SetLastError(error);
    return read;
}

#ifdef EIDOLON_WORLD
extern "C" void RememberViews(const HmdSnapshot* pose,const LONGLONG* entered,const uintptr_t* values) noexcept {
    const auto error=GetLastError();
    uint32_t views[2][12];
#ifdef EIDOLON_GAMEPLAY
    optics::pendingEye=2;
    uint32_t translations[2][4]{},projection[2][16]{};
    bool readOrigins=tracking::movementFixture;
#ifdef EIDOLON_CONTROLS
    readOrigins|=controls::trackingTrial.load();
#endif
#endif
    for (unsigned i=0;i<2;++i) {
        // The fourth row follows the basis. Keep one read per eye.
        uint32_t matrix[32];
        size_t bytes=sizeof(views[i]);
#ifdef EIDOLON_GAMEPLAY
        bytes=sizeof(matrix);
#endif
        if (values[i]>UINTPTR_MAX-0xe0 ||
            !ReadPairRecords(reinterpret_cast<void*>(values[i]+0x60),matrix,bytes)) {
            InterlockedIncrement(&tracking::unreadable);
            SetLastError(error);
            return;
        }
        __builtin_memcpy(views[i],matrix,sizeof(views[i]));
#ifdef EIDOLON_GAMEPLAY
        __builtin_memcpy(projection[i],matrix+16,64);
        if (readOrigins) __builtin_memcpy(translations[i],matrix+12,sizeof(translations[i]));
#endif
    }
    tracking::remember(*pose,*entered,views
#ifdef EIDOLON_GAMEPLAY
                       ,readOrigins?translations:nullptr,projection
#endif
                       );
    SetLastError(error);
}
#endif

void ObserveOuterGetter(uint32_t returnRva, unsigned path, bool first,
                        uintptr_t frame, uintptr_t receiver, uintptr_t entry) noexcept {
    const bool late = returnRva == lateReturn;
    if (!late && (!path || !WithinStack(frame, entry, 0x1c))) return;

    auto* words = reinterpret_cast<uintptr_t*>(frame);
    const uintptr_t outer = late ? frame : words[0];
    auto* invocation = Active(outer, receiver, entry);
    if (!invocation) return;
    auto& row = *invocation->row;
    if (row.flags & ambiguousOuter) return;
#ifdef EIDOLON_GAMEPLAY
    if (invocation->pose.worldUpdate!=gameplay::stamp(row.thread))
        invocation->updateChanged=true;
#endif
    const auto aligned = outer & ~uintptr_t(15);
    if (aligned < outerLocals + builderFrameOffset) return;
    const auto locals = aligned - outerLocals;
    const auto array = locals + arrayOffset;
    if (late && &row == &invocation->scratch
#ifdef EIDOLON_WORLD
        && !invocation->projected
#endif
        ) return;
    uint32_t count;
    if (!ReadArray(array, entry, count)) {
        row.flags |= ambiguousOuter;
        return;
    }
    if (late) {
        if (row.flags & finalArray) {
            if (row.finalCount != count) row.flags |= ambiguousOuter;
            return;
        }
        row.flags |= finalArray;
        row.finalCount = count;
        if (!row.steps) return;
        const unsigned eyes = row.steps == 4 ? 2 : 1;
        const uintptr_t arrayData = *reinterpret_cast<const uintptr_t*>(array);
        const auto offset = row.initialCount * sizeof(uintptr_t), bytes = eyes * sizeof(uintptr_t);
        uintptr_t values[2]{};
        if ((row.steps != 2 && row.steps != 4) || count != row.initialCount + eyes ||
            !arrayData || (arrayData & 3) || arrayData > UINTPTR_MAX - offset - bytes ||
            !ReadPairRecordsPreservingFp(reinterpret_cast<const void*>(arrayData + offset), values, bytes) ||
            !values[0] || (eyes == 2 && (values[0] != invocation->r0Returned || !values[1] || values[1] == values[0]))) {
            row.flags |= ambiguousOuter;
            return;
        }
        row.flags |= finalR0;
        if (eyes == 2) row.flags |= finalR1;
#ifdef EIDOLON_WORLD
        if (invocation->projected && eyes==2 && row.flags==(r0Result|finalArray|finalR0|finalR1|trackedR0|trackedR1)
            && row.entryPose && row.entryPose==row.r0Pose && row.r0Pose==row.r1Pose) {
            // G1 returned view layout. Consume by value during the live array
            // check, with the same guarded read and FP preservation as above.
#ifdef EIDOLON_GAMEPLAY
            const auto update=invocation->pose.worldUpdate;
            if (invocation->updateChanged) invocation->pose.worldUpdate=0;
#endif
            RememberViewsPreservingFp(&invocation->pose,&invocation->enteredQpc,values);
#ifdef EIDOLON_GAMEPLAY
            invocation->pose.worldUpdate=update;
#endif
        }
#endif
        return;
    }

    const auto step = (path - 1) * 2 + (first ? 0u : 1u);
    if (frame != locals - builderFrameOffset || words[2] != array ||
        !WithinStack(locals, entry, 0x44) ||
        *reinterpret_cast<const uintptr_t*>(locals + 0x40) != invocation->receiver ||
        step != row.steps || (row.flags & finalArray)) {
        row.flags |= ambiguousOuter;
        return;
    }
    const auto viewIndex = *reinterpret_cast<const uint32_t*>(locals + 0x24);
    if (!step) {
        row.initialCount = count;
        row.viewIndex = viewIndex;
        invocation->builder = frame;
        if (!orientation) row.r0Pose = row.entryPose;
    } else if (frame != invocation->builder || viewIndex != row.viewIndex ||
               count != row.initialCount + (path == 2 ? 1u : 0u)) {
        row.flags |= ambiguousOuter;
        return;
    }
    if (step == 2) {
        // The verified R0 continuation moves EAX to ESI, then the R1
        // builder prologue saves that nonvolatile ESI at aligned EBP-0x30c.
        const auto savedEsi = (frame & ~uintptr_t(15)) - 0x30c;
        if (!WithinStack(savedEsi, entry, 4) ||
            !(invocation->r0Returned = *reinterpret_cast<const uintptr_t*>(savedEsi))) {
            row.flags |= ambiguousOuter;
            return;
        }
        if (!orientation) row.r1Pose = row.entryPose;
        row.flags |= r0Result;
    }
    if (orientation && !first) {
        ApplyYaw(*invocation, words, locals, entry, path);
        if (path == 1 && (row.flags & trackedR0)) row.r0Pose = row.entryPose;
        if (path == 2 && (row.flags & trackedR1)) row.r1Pose = row.entryPose;
    }
    ++row.steps;
}

GetterStatus InstallOuterObserver(void* volatile* slot, void* expected, uintptr_t caller,
                                 uint32_t lateGetterReturn, OuterEvidence& record,
                                 HmdOrientation* source, OuterYawSample* samples) noexcept {
    depthSlot = TlsAlloc();
    if (depthSlot == TLS_OUT_OF_INDEXES) return protectFailed;
    evidence = &record;
    orientation = source;
    yawSamples = samples;
    lastSample = GetTickCount() - sampleIntervalMs;
    lateReturn = lateGetterReturn;
    outerCaller = caller;
    outerOriginal = expected;
    const auto result = PublishObservationSlot(slot, expected, reinterpret_cast<void*>(&OuterThunk), VirtualProtect);
    if (result == installed) {
        __atomic_store_n(&outerLateGetterRva, lateGetterReturn, __ATOMIC_RELEASE);
        __atomic_store_n(&outerArm, &record.arm, __ATOMIC_RELEASE);
    } else {
        TlsFree(depthSlot);
    }
    return result;
}
