#pragma once

// Supported build 489887, x86. Registration runs before the renderer. The
// TiltListener creates its UDK Remote socket lazily on the first game tick.
// Leave registration, destruction, normal input and the socket system intact.
namespace mobileTilt {
constexpr uintptr_t listener=0x028E95C0;
constexpr uintptr_t table=0x022B57E4;
constexpr uintptr_t tick=0x00C54F40;
constexpr uintptr_t eligible=0x00C54F20;

inline int __attribute__((thiscall)) shouldTick(void* self) noexcept {
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(reinterpret_cast<uintptr_t>(self)==base+listener)return 0;
    using Predicate=int (__attribute__((thiscall)) *)(void*);
    return reinterpret_cast<Predicate>(base+eligible)(self);
}

inline GetterStatus disable(uintptr_t base) noexcept {
    // The supported class has one registration. Verify its identity, empty
    // socket, dispatch order, stock predicate and port lookup before publishing.
    constexpr uint8_t predicate[]={0xE8,0xBB,0x51,0x9C,0xFF,0x85,0xC0,0x74,0x0F,0x83,0x3D};
    constexpr uint8_t firstTick[]={0x39,0x5E,0x04,0x0F,0x85,0xCB,0x01,0,0,0x39,0x1D};
    constexpr uint8_t bindCall[]={0x8B,0x11,0x8B,0x52,0x08,0x8D,0x84,0x24,0xEC,0,0,0,0x50,0xFF,0xD2};
    if(!ImagePage(base,base+listener,8,PAGE_READWRITE) ||
       !ImagePage(base,base+table,5*sizeof(void*),PAGE_READONLY) ||
       !Code(base,eligible,predicate) || !Code(base,tick+0x44,firstTick) ||
       !Code(base,0x00C55076,bindCall))return wrongSites;
    const auto instance=reinterpret_cast<const uintptr_t*>(base+listener);
    const auto methods=reinterpret_cast<const uintptr_t*>(base+table);
    if(instance[0]!=base+table || instance[1]!=0 ||
       methods[1]!=base+tick || methods[2]!=base+eligible)return wrongSlot;
    return PublishObservationSlot(reinterpret_cast<void* volatile*>(base+table+8),
        reinterpret_cast<void*>(base+eligible),reinterpret_cast<void*>(&shouldTick),VirtualProtect);
}
}
