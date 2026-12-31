#pragma once
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <initializer_list>
namespace rain {
inline bool get(uintptr_t p,void* dst,size_t n) {
    SIZE_T got=0;
    return p>=0x10000 && ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(p),dst,n,&got)&&got==n;
}
inline unsigned word(unsigned p){unsigned v=0;get(p,&v,4);return v;}
struct Table {unsigned list,n,cap;};
inline Table names{};
inline void name(unsigned index,char (&s)[72]){
    s[0]=0;
    if(index>=names.n)return;
    unsigned p=word(names.list+index*4);
    if(!get(p+16,s,71)) s[0]=0;
    s[71]=0;
}
// The game thread is the sole writer. Publish complete immutable rows, then
// serialize once at worker shutdown. 20 Hz covers both manual safety windows.
inline bool itemTrial(){static bool on=GetEnvironmentVariableW(L"EIDOLONVR_ITEMS",nullptr,0)>0;return on;}
inline FILE* trace(const wchar_t* file){
    wchar_t p[MAX_PATH]{};
    auto n=GetEnvironmentVariableW(L"EIDOLONVR_ITEMS",p,MAX_PATH);
    if(!n || n>MAX_PATH-30)return nullptr;
    wcscat(p,L"\\");wcscat(p,file);return _wfopen(p,L"a");
}
inline unsigned pawnNow=0;
// Read on the game thread via the existing verified pawn lookup. The HUD
// can draw tooltips without owning the gamepad. Only modal movies take it.
enum Screen : unsigned { unknown, fieldView, tooltip, tutorial, inventory, startMenu, sleeping };
inline std::atomic<Screen> screen{};
struct Row {
    LONGLONG wall;
    unsigned seq,gameId,pawnId,compId,templateId,flags,attached,emitters;
    int weather,activeCount,first; float particle[15];
    float time,sky,increment,rendered,accum,timeout,xyz[3],bounds[7],origin[3];
};
inline Row rows[2]{};
inline std::atomic<unsigned> published{},lost{},missed{};
inline std::atomic<bool> enabled{};
inline unsigned level=0,slot=0,attempt=0,component=0,checkedClass=0;
inline LONGLONG start=0,period=0,last=0;
inline std::atomic<ULONG64> sampleCycles{};
struct SampleCost {
    ULONG64 begin=0;
    SampleCost(){QueryThreadCycleTime(GetCurrentThread(),&begin);}
    ~SampleCost(){ULONG64 end=0; if(begin&&QueryThreadCycleTime(GetCurrentThread(),&end)&&end>=begin)sampleCycles+=end-begin;}
};
inline bool is(unsigned p,const char* type) {
    char s[72]; name(word(p+44),s);return !strcmp(s,type);
}
inline bool kind(unsigned p,const char* type){return is(word(p+52),type);}
inline bool field(unsigned object,const char* owner,const char* nameWanted,unsigned offset,unsigned mask=0) {
    unsigned cls=word(object+52);
    for(int i=0;i<24&&cls;i++,cls=word(cls+72)) {
        if (!is(cls,owner))continue;
        unsigned p=word(cls+76);
        for(int j=0;j<1024&&p;j++,p=word(p+60))
            if (word(p+96)==offset && (!mask||word(p+112)==mask) && is(p,nameWanted)) return true;
        break;
    }
    return false;
}
inline unsigned aimPC=0;
inline std::atomic<bool> drawn{};
inline void inspectHUD(unsigned pawn){
    aimPC=0;
    static unsigned verified=0,owner=0;
    const unsigned pc=word(pawn+0x1ec), hud=word(pc+0x3ac);
    if(!pc || !hud){screen=unknown;return;}
    if(hud!=verified || pc!=owner){
        if(!kind(pc,"NMDPlayerController") || !kind(hud,"NMDHUD") ||
           !field(pawn,"Pawn","Controller",0x1ec) || !field(pc,"PlayerController","myHUD",0x3ac) ||
           !field(pc,"NMDPlayerController","gameActive",0x6a8,2048) ||
           !field(pc,"NMDPlayerController","Sleeping",0x6a8,4) ||
           !field(hud,"NMDHUD","IsPaused",0x604,2) || !field(hud,"NMDHUD","showingTabTut",0x604,8) ||
           !field(hud,"NMDHUD","_tooltips",0x610)) {screen=unknown;return;}
        verified=hud;owner=pc;
    }
    aimPC=pc;unsigned flags=word(hud+0x604);
    screen=(word(pc+0x6a8)&4)?sleeping:!(word(pc+0x6a8)&2048)?startMenu:flags&6?inventory:flags&8?tutorial:word(hud+0x614)?tooltip:fieldView;
}
inline bool valid(unsigned wi,unsigned game,unsigned pawn,unsigned p) {
    return field(wi,"WorldInfo","TimeSeconds",0x424) && field(wi,"WorldInfo","Game",0x4a8) &&
        field(game,"NMDGame","Weather",0x3a0) && field(game,"NMDGame","SkyColor",0x39c) &&
        field(game,"NMDGame","SkyIncrement",0x3a4) && field(pawn,"NMDPawn","rainComp",0x4a8) &&
        field(pawn,"Actor","Location",0x54) && field(p,"ActorComponent","Owner",0x4c) &&
        field(p,"ActorComponent","bAttached",0x50,1) && field(p,"PrimitiveComponent","Bounds",0x5c) &&
        field(p,"PrimitiveComponent","LocalToWorld",0x90) && field(p,"PrimitiveComponent","LastRenderTime",0x1d0) &&
        field(p,"ParticleSystemComponent","Template",0x1d8) && field(p,"ParticleSystemComponent","EmitterInstances",0x1e8) &&
        field(p,"ParticleSystemComponent","bIsActive",0x224,128) && field(p,"ParticleSystemComponent","bWasCompleted",0x224,2) &&
        field(p,"ParticleSystemComponent","bWasDeactivated",0x224,8) && field(p,"ParticleSystemComponent","bSuppressSpawning",0x224,4) &&
        field(p,"ParticleSystemComponent","bForcedInActive",0x224,65536) &&
        field(p,"ParticleSystemComponent","SecondsBeforeInactive",0x258) && field(p,"ParticleSystemComponent","AccumTickTime",0x26c);
}

// Observed UE3 PSC tick (RVA aef0e4) uses max(component, template).
// Leave shared template, LastRenderTime, flags and emission completely alone.
inline bool correction=false,delayed=false;
inline std::atomic<bool> images{};
inline std::atomic<unsigned> eventMs{},live{},begins{},restores{};
// This is the inactivity timeout only. No emitter duration, visibility flag,
// render timestamp or template is changed. A finite day exceeds both trial
// windows even when the template contributes its own nonzero lower bound.
inline constexpr float localTimeout=86400.f;
struct RainLease {
    unsigned owned=0,identity=0;
    float request(unsigned c,const Row& r,bool active,bool allow) {
        if(owned && (owned!=c || identity!=r.compId || r.timeout!=localTimeout))owned=0;
        // A stock stop can suppress new births before existing particles finish.
        // Restoring the stale one-second cutoff then would freeze the fade.
        // Never start an override in this phase, only let a live tail retire.
        const bool draining=r.attached && (r.flags&128) && !(r.flags&2) &&
            (r.flags&(4|8)) && r.emitters==1 && r.activeCount>0;
        if(owned && !active && !draining){owned=0;return 1.f;}
        if(!owned && allow && active && r.activeCount>0 && r.timeout==1.f){
            owned=c;identity=r.compId;return localTimeout;
        }
        return r.timeout;
    }
};
inline RainLease lease;
inline float activation=-1.f;
inline bool activeRain(const Row& r) {
    return r.attached && (r.flags&128) && !(r.flags&(2|4|8)) && r.emitters==1;
}
inline void maintain(unsigned c,unsigned t,Row& r) {
    const bool active=activeRain(r);
    if(active && activation<0)activation=r.time;
    if(!active)activation=-1.f;
    const float age=active?r.time-activation:0;
    if(images) {
        live.store(active&&r.activeCount>0?unsigned(r.activeCount):0);
        eventMs.store(active&&age>=0?unsigned(age*1000)+1:0);
    }
    if(!correction || !(r.timeout>=0.f))return;
    const bool allow=!lease.owned && active && r.activeCount>0 && (!delayed||age>2.6f) && kind(t,"ParticleSystem");
    const float next=lease.request(c,r,active,allow);
    if(next==r.timeout)return;
    // Same verified object, game thread only, after the outer world update.
    *reinterpret_cast<float*>(c+0x258)=next;
    r.timeout=next;
    if(next==localTimeout)++begins;else ++restores;
}

inline void begin() {
    if(!GetEnvironmentVariableW(L"EIDOLONVR_RAIN",nullptr,0))return;
    LARGE_INTEGER q,f;QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
    correction=GetEnvironmentVariableW(L"EIDOLONVR_RAIN_FIX",nullptr,0)>0;
    images=GetEnvironmentVariableW(L"EIDOLONVR_RAIN_IMAGES",nullptr,0)>0;
    delayed=images && GetEnvironmentVariableW(L"EIDOLONVR_RAIN_DELAY",nullptr,0);
    start=q.QuadPart; period=f.QuadPart/20; enabled=true;
}
inline void observe(uintptr_t world,unsigned seq) {
    if(!enabled.load(std::memory_order_acquire)||!world||!seq) return;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    unsigned i=published.load(std::memory_order_relaxed);
    if(now.QuadPart-last<period && (!component|| !i || word(component+0x224)==rows[i-1].flags))return;
    last=now.QuadPart;
    SampleCost perf;
    if(i>=_countof(rows))i=0;
    auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!get(base+0x29ee0c0,&names,12)||names.n>names.cap||names.n>1000000||!kind(world,"World")){++missed;return;}
    unsigned l=word(world+0x50);
    if(l!=level){screen=unknown;pawnNow=0;level=l;slot=0;attempt=0;checkedClass=component=0;}
    Table a{};
    if(!is(l,"PersistentLevel") || !get(l+0x3c,&a,sizeof(a)) || !a.n || a.n>a.cap || a.n>200000) {++missed;return;}
    unsigned wi=word(a.list),game=word(wi+0x4a8);
    if (!is(wi,"WorldInfo")||!kind(game,"NMDGame")) {++missed;return;}
    unsigned pawn=slot<a.n?word(a.list+4*slot):0;
    if(!slot||!kind(pawn,"NMDPawn")) {
        slot=component=0;
        for(unsigned j=0;j<128;j++){
            unsigned k=(1024+attempt++)%a.n,p=word(a.list+4*k);
            if(p&&is(p,"NMDPawn")&&kind(p,"NMDPawn")){slot=k;pawn=p;break;}
        }
        if(!slot){++missed;return;}
    }
    pawnNow=pawn;
    inspectHUD(pawn);
    const auto c=word(pawn+0x4a8),t=word(c+0x1d8);
    if(!c || word(c+0x4c)!=pawn || !kind(c,"ParticleSystemComponent") || !is(t,"RainParticleSystem")) {
        component=0; ++missed;return;
    }
    if(checkedClass!=word(c+52)){
        if(!valid(wi,game,pawn,c)){++missed;enabled=false;return;}
        checkedClass=word(c+52);
    }
    component=c;
    Row& r=rows[i]; r={};
    r.wall=now.QuadPart-start;r.seq=seq;
    r.gameId=word(game+32);r.pawnId=word(pawn+32);r.compId=word(c+32);r.templateId=word(t+32);
    r.flags=word(c+0x224); r.attached=word(c+0x50)&1; r.emitters=word(c+0x1ec);
    if(!get(wi+0x424,&r.time,4)||!get(game+0x3a0,&r.weather,4)||!get(game+0x39c,&r.sky,4)||
       !get(game+0x3a4,&r.increment,4)||!get(c+0x1d0,&r.rendered,4)||!get(c+0x26c,&r.accum,4)||
       !get(c+0x258,&r.timeout,4)||!get(pawn+0x54,r.xyz,12)||!get(c+0x5c,r.bounds,28)||
       !get(c+0xc0,r.origin,12)){++missed;return;}
    r.activeCount=-1; r.first=-1;
    // Only the verified sprite emitter. KillParticlesForced dispatches through
    // slot 0x90, indexing the live array [0,d4) via 16-bit indices at 44.
    const auto inst=r.emitters==1 ? word(word(c+0x1e8)):0;
    if(inst && word(word(inst)+0x90)==base+0xaa48b0 && word(inst+8)==c){
        unsigned count=0;
        if(get(inst+0xd4,&count,4)&&count<65536) {
            r.activeCount=int(count);
            if(count){
                unsigned short index=0;
                unsigned stride=word(inst+0xd0),data=word(inst+0x40);
                if(data && stride>=64 && stride<=8192 && get(word(inst+0x44),&index,2) &&
                   get(data+index*stride,r.particle,sizeof(r.particle))) r.first=index;
            }
        }
    }
    maintain(c,t,r);
    published.store(i+1,std::memory_order_release);
}
inline void dump(const wchar_t* dir,FILE* log) {
    if(!start) return;
    enabled=false;
    const auto n=published.load(std::memory_order_acquire);
    std::fprintf(log,"weather correction=%d applied=%u restored=%u\n",correction,begins.load(),restores.load());
    std::fprintf(log,"weather rows=%u missing=%u capacityLost=%u verified=%d\n",n,missed.load(),lost.load(),n!=0);
    if(n)std::fprintf(log,"weather meanCyclesPerRecord=%llu\n",sampleCycles.load()/n);
    if(!dir || !*dir || wcslen(dir)>MAX_PATH-18) return;
    wchar_t path[MAX_PATH]; swprintf(path,MAX_PATH,L"%ls\\rain.csv",dir);
    FILE* f=_wfopen(path,L"w");
    if(!f){std::fprintf(log,"weather archive failed\n");return;}
    std::fprintf(f,"wallMs,worldUpdate,worldSeconds,game,pawn,component,template,weather,sky,increment,flags,active,completed,wasDeactivated,suppressSpawning,forcedInactive,attached,emitterSlots,lastRendered,accumTick,timeout,pawnX,pawnY,pawnZ,boundX,boundY,boundZ,extentX,extentY,extentZ,radius,worldX,worldY,worldZ,liveParticles,firstIndex,previousX,previousY,previousZ,lifeProgress,particleX,particleY,particleZ,velocityX,velocityY,velocityZ\n");
    LARGE_INTEGER hz;QueryPerformanceFrequency(&hz);
    for(unsigned i=0;i<n;i++){
        const auto& r=rows[i]; const auto flags=r.flags;
        std::fprintf(f,"%.3f,%u,%.4f,%u,%u,%u,%u,%d,%.7g,%.7g,%u,%d,%d,%d,%d,%d,%u,%u,%.5f,%.6f,%.3f",
          r.wall*1000./hz.QuadPart,r.seq,r.time,r.gameId,r.pawnId,r.compId,r.templateId,r.weather,r.sky,r.increment,flags,
          !!(flags&128),!!(flags&2),!!(flags&8),!!(flags&4),!!(flags&65536),r.attached,r.emitters,r.rendered,r.accum,r.timeout);
        for(auto v:r.xyz)std::fprintf(f,",%.3f",v);
        for(auto v:r.bounds)std::fprintf(f,",%.3f",v);
        for(auto v:r.origin)std::fprintf(f,",%.3f",v);
        std::fprintf(f,",%d,%d",r.activeCount,r.first);
        for(unsigned j:{0u,1u,2u,3u,4u,5u,6u,12u,13u,14u})std::fprintf(f,",%.7g",r.particle[j]);
        std::fputc('\n',f);
    }
    if(fclose(f))std::fprintf(log,"weather archive close failed\n");
}
}
