#pragma once
#include <windows.h>
#include <xinput.h>
#include <atomic>
#include <initializer_list>
#include <cstdio>
#include <cstdint>
#include <cstring>
namespace linkpad {
// The stock consumer already speaks this ABI. Keep its native axis scale and dead zones.
using Pad=XINPUT_GAMEPAD;
constexpr WORD primary=XINPUT_GAMEPAD_X, accept=XINPUT_GAMEPAD_A, cancel=XINPUT_GAMEPAD_B;
constexpr WORD pack=XINPUT_GAMEPAD_BACK, pause=XINPUT_GAMEPAD_START;
constexpr WORD prev=XINPUT_GAMEPAD_LEFT_SHOULDER, next=XINPUT_GAMEPAD_RIGHT_SHOULDER;
constexpr WORD ls=XINPUT_GAMEPAD_LEFT_THUMB,rs=XINPUT_GAMEPAD_RIGHT_THUMB;
enum class PadType { stock,ds4,ds5,hands };
inline PadType mode(){
    static const auto value=[](){
        wchar_t s[24]={};
        DWORD n=GetEnvironmentVariableW(L"EIDOLONVR_PAD_TRIAL",s,24);
        if(!n||n>=24)return PadType::stock;
        if(!wcscmp(s,L"DS4"))return PadType::ds4;
        if(!wcscmp(s,L"DualSense"))return PadType::ds5;
        if(!wcscmp(s,L"Motion"))return PadType::hands;
        return PadType::stock;
    }();
    return value;
}
inline bool neutral(const Pad& p){
    auto quiet=[](int v){return v>=-6000 && v<=6000;};
    return !p.wButtons && p.bLeftTrigger<=20 && p.bRightTrigger<=20 &&
        quiet(p.sThumbLX)&&quiet(p.sThumbLY)&&quiet(p.sThumbRX)&&quiet(p.sThumbRY);
}
inline bool deliberate(const Pad& p){
    auto moved=[](int v){return v<=-9000 || v>=9000;};
    return p.wButtons||p.bLeftTrigger>=35||p.bRightTrigger>=35||
        moved(p.sThumbLX)||moved(p.sThumbLY)||moved(p.sThumbRX)||moved(p.sThumbRY);
}
struct Rearm {
    bool armed=false;
    Pad filter(Pad p,bool eligible){
        if(!eligible){armed=false;return {};}
        if(!armed){armed=neutral(p);return {};}
        return p;
    }
};
// A single snapshot, no frame list. Lifetime and focus breaks get a new epoch.
struct Snapshot {Pad pad{};DWORD tick=0,epoch=0;bool live=false;};
struct Channel {
    SRWLOCK lock=SRWLOCK_INIT;
    Snapshot value{};
    void send(Pad pad,bool live,DWORD now,bool changed=false){
        AcquireSRWLockExclusive(&lock);
        if(value.live!=live||changed)++value.epoch;
        value.pad=pad;value.live=live;value.tick=now;
        ReleaseSRWLockExclusive(&lock);
    }
    Snapshot read(){
        AcquireSRWLockShared(&lock);
        const auto s=value;
        ReleaseSRWLockShared(&lock);
        return s;
    }
};
inline Channel channel{};
struct Consumer {
    Rearm arm{};
    DWORD epoch=0,packet=0;
    Pad previous{};
    XINPUT_STATE poll(Snapshot s,bool ready,DWORD now){
        if(epoch!=s.epoch){arm={};epoch=s.epoch;}
        Pad pad=arm.filter(s.pad,ready&&s.live&&now-s.tick<=250);
        if(memcmp(&previous,&pad,sizeof(Pad))){++packet;previous=pad;}
        return {packet,pad};
    }
};
inline Consumer gamepad{};
inline std::atomic<unsigned> polls{0},changes{0},invalid{0};
inline bool product(PadType type,DWORD vid,DWORD pid){
    return vid==0x054c && ((type==PadType::ds4&&(pid==0x05c4||pid==0x09cc))||
        (type==PadType::ds5&&pid==0x0ce6));
}
enum class Wire { invalid, shortBT, usb, padded, extended4, extended5 };
inline Wire layout(PadType family,BYTE id,unsigned n){
    if(family!=PadType::ds4 && family!=PadType::ds5)return Wire::invalid;
    if(id==1 && n==10)return Wire::shortBT;
    if(id==1 && n==64)return Wire::usb;
    if(id==1 && n==78)return Wire::padded; // hypothesis, not proof of transport
    if(n==78 && family==PadType::ds4 && id==0x11)return Wire::extended4;
    if(n==78 && family==PadType::ds5 && id==0x31)return Wire::extended5;
    return Wire::invalid;
}
inline SHORT axis(BYTE n,bool invert){
    int x=int(n)-128;
    if(!invert)return SHORT(x>=0?(x*32767+63)/127:x*256);
    return SHORT(x>=0?-(x*32768+63)/127:(-x*32767+64)/128);
}
inline bool decode(PadType type,const BYTE* raw,unsigned size,Pad& out){
    out={};
    if(!raw||!size)return false;
    const auto kind=layout(type,raw[0],size);
    if(kind==Wire::invalid)return false;
    if(kind==Wire::extended4 && !(raw[1]&128))return false;
    const BYTE* d=raw+(kind==Wire::extended4?3:kind==Wire::extended5?2:1);
    bool full=type==PadType::ds5&&(kind==Wire::extended5||kind==Wire::usb);
    const BYTE* f=d+(full?7:4);
    if((f[0]&15)>8)return false;
    constexpr WORD hat[]={1,9,8,10,2,6,4,5,0};
    WORD bits=hat[f[0]&15];
    if(f[0]&16)bits|=primary;
    if(f[0]&32)bits|=accept;
    if(f[0]&64)bits|=cancel;
    if(f[0]&128)bits|=XINPUT_GAMEPAD_Y;
    if(f[1]&1)bits|=prev;
    if(f[1]&2)bits|=next;
    if(f[1]&16)bits|=pack;
    if(f[1]&32)bits|=pause;
    if(f[1]&64)bits|=ls;
    if(f[1]&128)bits|=rs;
    // Analog trigger values only. Ignore duplicate bits, PS, touchpad and mute.
    out={bits,d[full?4:7],d[full?5:8],axis(d[0],false),axis(d[1],true),axis(d[2],false),axis(d[3],true)};
    return true;
}
struct Ownership {
    struct Slot {uintptr_t id=0;bool armed=false;DWORD last=0;};
    Slot slots[8]{};
    uintptr_t owner=0;
    DWORD lastAction=0;
    void remove(uintptr_t id,Channel& c,DWORD now){
        for(auto& v:slots)if(v.id==id)v={};
        if(owner==id){owner=0;c.send({},false,now);}
    }
    bool acceptReport(uintptr_t id,Pad pad,DWORD now,Channel& c){
        if(!id)return false;
        Slot* s=nullptr;
        for(auto& v:slots)if(v.id==id)s=&v;
        if(!s)for(auto& v:slots)if(!v.id){s=&v;*s={id,false,now};break;}
        if(!s)return false;
        if(now-s->last>250){s->armed=false;if(owner==id){owner=0;c.send({},false,now);}}
        s->last=now;
        if(!s->armed){s->armed=neutral(pad);if(!s->armed)return false;}
        if(owner!=id){
            if(!owner&&neutral(pad)){c.send({},true,now);return false;}
            if(!deliberate(pad))return false;
            if(owner && now-lastAction<750){s->armed=false;return false;}
            // Both the new source and consumer must have observed neutral.
            owner=id;
        }
        if(!neutral(pad))lastAction=now;
        c.send(pad,true,now);
        return true;
    }
};
}
