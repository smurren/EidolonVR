#pragma once
#include "../native/hooks/steamvr-worker.h"

namespace launch {
// The two script-local Dir = Vector(CameraRot) assignments. Only the
// conversion result and the immediately preceding CameraLoc local may change.
struct Site {unsigned node, operand, offset;};
inline Site bow{},rod{};
inline unsigned controller=0;
using Convert=void (__thiscall*)(unsigned,unsigned*,float*);
inline Convert stock=nullptr;
struct Shot {
    DWORD ms;unsigned seq,age,rod;
    int yaw,pitch;
    float base[3],origin[3],dir[3],old[3];
    unsigned cycles;
};
inline Shot rows[256]{};
inline std::atomic<unsigned> count{},skipped{},armed{};
inline void __fastcall convert(unsigned object,void*,unsigned* frame,float* result){
    const auto code=frame[6];
    stock(object,frame,result);
    if(GetCurrentThreadId()!=gameplay::gameThread || object!=controller || !result)return;
    const bool cast=code==rod.operand && frame[4]==rod.node;
    if(!cast && !(code==bow.operand && frame[4]==bow.node))return;
    const auto err=GetLastError();
    auto execute=[&](){
        ULONG64 start=0;QueryThreadCycleTime(GetCurrentThread(),&start);
        if(frame[5]!=object || frame[6]!=code+9 || !frame[7] || !optics::enabled || !optics::roomTracking)return;
        // Retrieving an existing hook also computes an unused vector.
        if(cast && *reinterpret_cast<const unsigned*>(object+0x70c))return;
        auto location=reinterpret_cast<float*>(frame[7]+(cast?rod:bow).offset);
        auto rot=reinterpret_cast<const controls::Rotation*>(location+3);
        HmdSnapshot pose;
        const DWORD now=GetTickCount();
        if(!steamVrOrientation.TryLatch(now,pose)){++skipped;return;}
        // The leveled UE3 inverse rotation uses the upper 14 bits of yaw.
        const double theta=(rot->yaw&65532)*(6.283185307179586/65536.);
        const double c=cos(theta),s=sin(theta);
        const auto& m=pose.rotation;
        const auto& d=pose.displacement;
        const float forward[3]={float(c*m[2][2]-s*m[0][2]),float(s*m[2][2]+c*m[0][2]),m[1][2]};
        const float origin[3]={float(location[0]+optics::unitsPerMetre*(c*d[2]-s*d[0])),
                               float(location[1]+optics::unitsPerMetre*(s*d[2]+c*d[0])),
                               location[2]+optics::unitsPerMetre*d[1]};
        const auto n=count.load();
        if(n<_countof(rows)){
            auto& a=rows[n];a.ms=now;a.seq=pose.sequence;a.age=now-pose.sampledAt;a.rod=cast;
            a.yaw=rot->yaw;a.pitch=rot->pitch;
            memcpy(a.base,location,12);memcpy(a.old,result,12);
            memcpy(a.origin,origin,12);memcpy(a.dir,forward,12);
            ULONG64 end=0;QueryThreadCycleTime(GetCurrentThread(),&end);
            a.cycles=unsigned(end-start);count=n+1;
        }
        memcpy(location,origin,12);
        memcpy(result,forward,12);
    };
    execute();
    SetLastError(err);
}
inline Site verify(unsigned pc,const char* name,unsigned offset,unsigned len){
    using rain::word;
    unsigned fn=word(word(pc+52)+76);
    for(int i=0;fn && i<1024;++i,fn=word(fn+60)){
        if(!rain::is(fn,name))continue;
        if(!rain::kind(fn,"Function")||word(fn+88)!=len||word(fn+80)!=offset+36)return {};
        unsigned loc=word(fn+76);
        if(offset)loc=word(loc+60);
        const unsigned rot=word(loc+60),dir=word(rot+60),script=word(fn+84);
        if(!rain::is(loc,"CameraLoc")||!rain::is(rot,"CameraRot")||!rain::is(dir,"Dir")||
            word(loc+96)!=offset||word(rot+96)!=offset+12||word(dir+96)!=offset+24)return {};
        BYTE bytes[918]{};
        if(!rain::get(script,bytes,len))return {};
        const unsigned char pattern[21]={15,0,0,0,0,0,0,0,0,0,0x38,0x39,0};
        unsigned char match[21];memcpy(match,pattern,21);
        memcpy(match+2,&dir,4);memcpy(match+13,&rot,4);
        for(unsigned j=0;j+21<len;++j)
            if(!memcmp(bytes+j,match,21))return {fn,script+j+12,offset};
        return {};
    }
    return {};
}
inline void prepare(unsigned image){
    const auto pc=rain::aimPC;
    if(pc==controller)return;
    controller=pc;
    bow={};rod={};
    if(!pc || !rain::field(pc,"NMDPlayerController","Charging",0x6a8,64) || !rain::field(pc,"NMDPlayerController","hook",0x70c))return;
    auto a=verify(pc,"StopAltFire",4,918),b=verify(pc,"toggleRod",0,329);
    if(!a.node||!b.node)return;
    auto entry=reinterpret_cast<void* volatile*>(image+0x29a0d24);
    auto expected=reinterpret_cast<void*>(image+0x1ce1d0);
    if(!stock){
        stock=reinterpret_cast<Convert>(expected);
        if(InterlockedCompareExchangePointer(entry,reinterpret_cast<void*>(&convert),expected)!=expected){stock=nullptr;return;}
    }
    if(*entry==reinterpret_cast<void*>(&convert)){bow=a;rod=b;++armed;}
}
inline void report(FILE* log){
    fprintf(log,"targeting ready=%u shots=%u lost=%u\n",armed.load(),count.load(),skipped.load());
    for(unsigned i=0;i<count.load();++i){
        const auto& a=rows[i];
        fprintf(log,"launch,%lu,%u,%u,%u,%d,%d",a.ms,a.seq,a.age,a.rod,a.yaw,a.pitch);
        for(auto p:{a.base,a.origin,a.dir,a.old})for(int k=0;k<3;++k)fprintf(log,",%.10g",p[k]);
        fprintf(log,",%u\n",a.cycles);
    }
}
}
