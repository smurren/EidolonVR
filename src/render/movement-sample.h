#pragma once
#include <xinput.h>

namespace world {
// Passive samples for the pinned WinDrv reader. Only the first four records
// can reach its XInputGetState branch. No polling through this probe on the
// normal rendering path, and no Gamepad or UE state writes.
inline void reportMovementInput(FILE* log,uint32_t sequence) {
    DWORD owner=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&owner);
    const bool focus=owner==GetCurrentProcessId();
    using ReadPad=DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
    static const auto readPad=reinterpret_cast<ReadPad>(
        GetProcAddress(GetModuleHandleW(L"xinput1_3.dll"),"XInputGetState"));
    struct Array { uintptr_t data; int count,capacity; } devices{};
    auto snapshot=[](uintptr_t address,void* dst,SIZE_T size) {
        SIZE_T read=0;
        return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(address),dst,size,&read) && read==size;
    };
    const bool known=tracking::engineImage && snapshot(tracking::engineImage+0x2a926a0,&devices,sizeof(devices)) &&
        devices.count>=0 && devices.count<=devices.capacity && devices.count<=64;
    std::fprintf(log,"movement seq=%u focus=%d W=%d S=%d engine_devices=%d\n",sequence,focus,
        focus && (GetAsyncKeyState('W')&0x8000),focus && (GetAsyncKeyState('S')&0x8000),known?devices.count:-1);
    for (DWORD i=0;i<4;++i) {
        XINPUT_STATE state{};
        const DWORD result=readPad?readPad(i,&state):ERROR_PROC_NOT_FOUND;
        // WinDrv branches on the DirectInput pointer and passes the cached
        // controller ID to the viewport. Last-success gates the next XInput poll.
        DWORD header[3]{},connected=0;
        const auto address=devices.data+i*0x1f0;
        const bool present=known && int(i)<devices.count && snapshot(address,header,sizeof(header)) &&
            snapshot(address+0x1ec,&connected,sizeof(connected));
        if (!i || result==ERROR_SUCCESS || (present && connected))
            std::fprintf(log,"pad slot=%lu api=%lu packet=%lu left=%d,%d right=%d,%d buttons=%u record=%d directInput=%d engine_id=%ld cached=%ld\n",
                i,result,state.dwPacketNumber,state.Gamepad.sThumbLX,state.Gamepad.sThumbLY,state.Gamepad.sThumbRX,
                state.Gamepad.sThumbRY,state.Gamepad.wButtons,present,present && header[0],
                present?LONG(header[2]):-1L,present?LONG(connected):-1L);
    }
}
}
