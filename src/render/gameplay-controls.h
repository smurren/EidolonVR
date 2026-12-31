#include "dimensions.h"
#pragma once
#include <xinput.h>
#include <algorithm>
#include <cmath>
#include "level-reference.h"
#include "world-update.h"
#include "display-grid.h"

#include "sony.h"
#include "TitlePrompts.h"

#include "launch.h"
namespace controls {
inline uintptr_t image=0;
using Inverse=void* (__thiscall*)(void*,const Rotation*);
inline void* __fastcall levelView(void* out,void*,const Rotation* rotation) {
    if (GetCurrentThreadId()==gameplay::gameThread && expected==rotation && rotation) {
        expected=nullptr;
        if (!eye) {
            launch::prepare(image);
            rain::drawn.store(launch::bow.node && (rain::word(launch::controller+0x6a8)&64),std::memory_order_relaxed);
            stock=*rotation;
            if (stockLocation) __builtin_memcpy(camera,stockLocation,sizeof(camera));
            heading={0,rotation->yaw,0};
        } else if (rotation->yaw!=heading.yaw) ++changedYaw;
        ++leveled[eye];
        rotation=&heading;
    }
    return reinterpret_cast<Inverse>(image+0x310f80)(out,rotation);
}

// Scope the game-local coordinates to the pad's own synchronous events.
// Stock controller handling and real mouse events keep the original getters.
inline void* sending=nullptr;
inline POINT point{};
// Learn the movie's absolute-position query on the centering axis event.
// Other viewport reads must never reset the integrated pad coordinates.
inline void *movieQuery=nullptr,*movieViewport=nullptr;
inline POINT mousePoint{};
inline bool mouseMoved=false;
inline const POINT* fixturePoint=nullptr;
inline bool sendingTo(void* viewport) {
    return GetCurrentThreadId()==gameplay::gameThread && sending==viewport;
}
using Position=void (__thiscall*)(void*,POINT*);
inline void __fastcall mouseXY(void* viewport,void*,POINT* p) {
    auto* caller=__builtin_return_address(0);
    if (sendingTo(viewport)) {
        if (!movieQuery) movieQuery=caller;
        ++readsXY; *p=point; return;
    }
    reinterpret_cast<Position>(image+0x1541db0)(viewport,p);
    if (GetCurrentThreadId()==gameplay::gameThread && caller==movieQuery &&
        viewport==movieViewport && (menuGeneration.load()&1)) {
        if (fixturePoint) *p=*fixturePoint;
        else if(fixturePad) { *p=point; return; } // stand-in owns this movie input sequence only
        else {
            // The original getter returns unscaled ScreenToClient coordinates.
            RECT r{};
            auto hwnd=*reinterpret_cast<HWND*>(uintptr_t(viewport)+0x70);
            if (GetClientRect(hwnd,&r) && r.right>0 && r.bottom>0) {
                p->x=2*extent::inset+MulDiv(p->x,2*extent::panelWidth,r.right);
                p->y=MulDiv(p->y,extent::rows,r.bottom);
            }
        }
        if (p->x>=0 && p->x<int(extent::packed) && p->y>=0 && p->y<int(extent::rows)) {
            mousePoint=*p;
            mouseMoved=true;
        }
    }
}
struct Name { uint32_t index,number; };
struct Mouse {
    void* viewport;
    void* client;
    void** methods;
    void move(unsigned name,float distance,float dt) const {
        using Axis=int (__thiscall*)(void*,void*,int,Name,float,float,int);
        reinterpret_cast<Axis>(methods[7])(client,viewport,0,*reinterpret_cast<const Name*>(image+name),distance,dt,0);
    }
    void tap(unsigned name) const {
        using Key=int (__thiscall*)(void*,void*,int,Name,int,float,int);
        const auto button=*reinterpret_cast<const Name*>(image+name);
        const auto key=reinterpret_cast<Key>(methods[5]);
        // Complete the pair in the same dispatch so closing the menu cannot strand a press.
        key(client,viewport,0,button,0,1.f,0);
        key(client,viewport,0,button,1,1.f,0);
    }
};
struct Cursor {
    ThumbChord thumbs;
    void recenter(WORD& buttons) {
        DWORD owner=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&owner);
        const bool allow=inputReady && (fixturePad || owner==GetCurrentProcessId());
        if (thumbs.poll(buttons,GetTickCount(),allow)) recenterRequest=true;
    }
    bool active=false,rearm=false,centered=false,pendingStart=false;
    DWORD startTime=0;
    unsigned generation=0;
    WORD previous=0;
    float x=0,y=0;
    void update(void* viewport,XINPUT_GAMEPAD& pad,float dt) {
        const auto menu=menuGeneration.load();
        const bool title=atTitle.load();
        if (!(menu&1) && !active && !rearm && !title) return;
        const float lx=pad.sThumbLX/32768.f,ly=pad.sThumbLY/32768.f;
        const float norm=std::sqrt(lx*lx+ly*ly);
        constexpr float dead=.25f;
        // Remove gameplay commands before edge detection and neutral checks.
        // View is stock inventory, not Escape.
        const WORD raw=pad.wButtons;
        constexpr WORD shortcuts=XINPUT_GAMEPAD_START|XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_BACK;
        if (title) pad.wButtons&=~shortcuts;
        const WORD buttons=pad.wButtons;
        constexpr WORD actions=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_START;
        const bool neutral=norm<=dead && !(buttons&actions);
        if ((buttons&XINPUT_GAMEPAD_A) && !(previous&XINPUT_GAMEPAD_A)) ++presses;
        if (generation!=menu) { centered=false; mouseMoved=false; movieViewport=nullptr; }
        DWORD owner=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&owner);
        // Only the silent loader supplies a local pad without desktop focus.
        POINT sample{-1,-1};
        const bool foreground=fixtureFocus ? fixtureFocus(&sample) : owner==GetCurrentProcessId();
        if (title && !foreground) ++titleBlocked;
        const bool eligible=inputReady && (menu&1) && shownGeneration.load()==menu && foreground;
        if (title && eligible) ++titleEligible;
        if (!eligible || generation!=menu || !active) {
            rearm=true;
            pendingStart=false;
        }
        generation=menu;
        active=eligible;
        pad.sThumbLX=pad.sThumbLY=0;
        pad.wButtons&=~actions;
        auto* client=*reinterpret_cast<void**>(static_cast<BYTE*>(viewport)+0x28);
        if (!client) { pendingStart=false; rearm=true; return; }
        const Mouse mouse{viewport,client,*static_cast<void***>(client)};
        if (!centered && (menu&1) && centerGeneration.load()==menu && (foreground || title)) {
            // Initialize the movie before publication. Physical input still
            // requires foreground ownership and a visible overlay.
            movieViewport=viewport;
            movieQuery=nullptr;
            // One absolute point at the active client center.
            // The same point drives hover and button dispatch in GFx.
            x=extent::eye; y=extent::rows/2;
            point={int(x),int(y)};
            sending=viewport;
            mouse.move(0x2a4c398,1.f,dt);
            sending=nullptr;
            centered=true;
            if (title) titleCentered=true;
            ++centers;
        }
        if (sample.x>=0 && eligible) {
            fixturePoint=&sample;
            mouse.move(0x2a4c398,1.f,dt);
            fixturePoint=nullptr;
        }
        if (mouseMoved && centered && movieViewport==viewport) {
            mouseMoved=false;
            point=mousePoint;
            x=float(point.x);
            y=float(point.y);
        }
        if (rearm) {
            previous=buttons;
            if (neutral && (eligible || (!(menu&1) && !(raw&shortcuts)))) rearm=false;
            return;
        }
        const WORD pressed=buttons&~previous;
        previous=buttons;
        // Gameplay still opens via OpenStartMenu. Only a fresh tap wholly
        // inside the visible movie can close it. Ignore holds and chords.
        if (buttons&XINPUT_GAMEPAD_START) {
            if (pressed&XINPUT_GAMEPAD_START) {
                pendingStart=true;
                startTime=GetTickCount();
            }
            if (buttons&(XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B)) pendingStart=false;
            return;
        }
        const bool toggle=pendingStart && GetTickCount()-startTime<500 && !(buttons&actions);
        pendingStart=false;
        if (toggle || (pressed&XINPUT_GAMEPAD_B)) {
            mouse.tap(0x2a4c408); // Escape, consumed by the stock movie
            rearm=true;
            if (toggle) ++toggles;
            else ++backs;
            return;
        }
        if (pressed&XINPUT_GAMEPAD_A) {
            if (!(GetAsyncKeyState(VK_LBUTTON)&0x8000)) {
                sending=viewport;
                if(title)rain::lettering::titleConfirm(); mouse.tap(0x2a4c3b8);
                sending=nullptr;
                ++clicks;
                pointerStamp=tracking::tick();
            }
            // A over empty title artwork must not suspend cursor motion.
            // The edge detector prevents repeats. Closing still rearms.
            if (!title) { rearm=true; return; }
        }
        if (norm>dead && dt>0) {
            // Quadratic response for small targets. Bound catches after stalls.
            const float u=(std::min(norm,1.f)-dead)/(1.f-dead);
            const float gain=1110.f*extent::scale*std::min(dt,.04f)*u*u/norm;
            // GFx asks for a full client point. At the reference resolution the arrow occupies
            // 13x30 packed pixels. Keep the whole cursor inside the movie.
            x=std::clamp(x+lx*gain,2.f*extent::inset,2.f*extent::inset+1890.f*extent::scale);
            y=std::clamp(y-ly*gain*(extent::scaleY/extent::scale),0.f,1048.f*extent::scaleY);
            const int dx=int(x)-point.x,dy=point.y-int(y);
            point={int(x),int(y)};
            sending=viewport;
            if (dx) mouse.move(0x2a4c398,float(dx),dt);
            if (dy) mouse.move(0x2a4c3a0,float(dy),dt);
            sending=nullptr;
            if (dx || dy) {
                ++cursorSteps;
                pointerStamp=tracking::tick();
                if (title) titleMotion.fetch_or(raw&(shortcuts|XINPUT_GAMEPAD_A));
            }
        }
    }
};
inline Cursor cursor;
#ifdef EIDOLON_ITEM_KEYS
// Comparison build only. Use the same stock client input dispatch as a physical click
// and Tab. Preserve both edges. Leave subsequent book, pause and locomotion on pad.
inline void itemKeys(void* viewport,XINPUT_GAMEPAD& pad){
    static WORD held=0;
    static bool done=false;
    static Name tab{};
    if(done || atTitle.load() || !rain::pawnNow) return;
    if(!tab.index) {
        static unsigned next=1;
        char s[72];
        for(unsigned n=0;next<rain::names.n && n<256;++n,++next) {
            rain::name(next,s);
            if(!_stricmp(s,"Tab")){tab={next,0};break;}
        }
    }
    auto* client=*reinterpret_cast<void**>(static_cast<BYTE*>(viewport)+0x28);
    if(!client)return;
    using Key=int (__thiscall*)(void*,void*,int,Name,int,float,int);
    auto key=reinterpret_cast<Key>((*static_cast<void***>(client))[5]);
    constexpr WORD keys=XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_BACK;
    WORD now=pad.wButtons&keys;
    pad.wButtons&=~keys;
    if(now==held)return;
    for(WORD button:{XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_BACK})if((now^held)&button) {
        Name name=button==XINPUT_GAMEPAD_X?*reinterpret_cast<const Name*>(image+0x2a4c3b8):tab;
        char label[72];rain::name(name.index,label);
        if(!name.index || _stricmp(label,button==XINPUT_GAMEPAD_X?"LeftMouseButton":"Tab"))continue;
        int down=(now&button)!=0;
        int handled=key(client,viewport,0,name,!down,down?1.f:0.f,0);
        if(auto f=rain::trace(L"keys.txt")){fprintf(f,"%s down=%d handled=%d\n",label,down,handled);fclose(f);}
        if(button==XINPUT_GAMEPAD_BACK&&!down)done=true;
    }
    held=now;
}
#endif
inline void itemRoute(XINPUT_GAMEPAD& pad){
    static DWORD begin=GetTickCount(),next=0;
    const auto t=GetTickCount()-begin;
    #ifdef EIDOLON_ITEM_KEYS
    // Tab opens the book on its default page. Return via the real B action,
    // then open inventory with the stock View shortcut before inspecting.
    if(t>=17300 && t<17430)pad.wButtons=XINPUT_GAMEPAD_B;
    if(t>=18000 && t<18130)pad.wButtons=XINPUT_GAMEPAD_BACK;
    if(t>=18600 && t<19900)pad.wButtons=t>=19700?XINPUT_GAMEPAD_A:0;
    if(((t>=3600 && t<5190) || (t>=18600 && t<19700)) && cursor.centered){
#else
    if(((t>=3600 && t<5190) || (t>=17300 && t<19200)) && cursor.centered){
#endif
        auto axis=[](float d)->SHORT { return std::fabs(d)<4.f?0:SHORT(std::copysign(std::min(32767.f,11900.f+std::sqrt(std::fabs(d))*1080.f),d)); };
        pad.sThumbLX=axis((extent::inset*2+extent::px(t<6000?75:516)-cursor.x)/extent::scale);
        pad.sThumbLY=axis((cursor.y-extent::py(t<6000?575:251))/extent::scaleY);
    }
    static const bool night=GetEnvironmentVariableW(L"EIDOLONVR_NIGHT",nullptr,0)>0;
    if(night && t>=19500){
        auto click=[&](DWORD from,DWORD at,int x,int y) {
            if(t>=at && t<at+120){pad.wButtons=XINPUT_GAMEPAD_A;return;}
            if(t<from || t>=at || !cursor.centered || !cursor.active || cursor.rearm)return;
            auto dx=(2*extent::inset+extent::px(x)-cursor.x)/extent::scale;
            auto dy=(cursor.y-extent::py(y))/extent::scaleY;
            float n=std::sqrt(dx*dx+dy*dy);
            if(n>6){float g=std::min(32767.f,11000.f+800*n)/n;pad.sThumbLX=SHORT(dx*g);pad.sThumbLY=SHORT(dy*g);}
        };
        click(19600,20900,712,262); // stock Eat
        click(21300,23400,282,272); // eye
        auto tap=[&](DWORD at,WORD key){if(t>=at&&t<at+120)pad.wButtons=key;};
        tap(28100,XINPUT_GAMEPAD_A);
        if(rain::screen==rain::sleeping)tap(31100,XINPUT_GAMEPAD_X);
        tap(34700,XINPUT_GAMEPAD_BACK);
        click(35000,36600,1650,380); // stock map tab
        tap(37900,XINPUT_GAMEPAD_B);
        tap(39000,XINPUT_GAMEPAD_START);
        tap(40800,XINPUT_GAMEPAD_START);
        if(t>41400 && t<45300)pad.sThumbLY=-32000;
        if(t>=48000 && t<330000){
            DWORD phase=(t-48000)%46000;
            if(phase<9000 || (phase>=17000 && phase<29000))pad.sThumbLY=32000;
            if(phase>=9000 && phase<13000)pad.sThumbRX=29000;
            if(phase>=29000 && phase<33000)pad.sThumbRX=-29000;
            if(phase>=34000 && phase<34140)pad.wButtons=XINPUT_GAMEPAD_BACK;
            if(t<93000)click(34500+48000,36600+48000,1650,720); // notes
            else if(phase>=35700 && phase<36700)pad.sThumbLX=25000;
            if(phase>=37900 && phase<38040)pad.wButtons=XINPUT_GAMEPAD_B;
            if((phase>=40000 && phase<40140)||(phase>=42800 && phase<42940))pad.wButtons=XINPUT_GAMEPAD_START;
        }
    }
    if(t<6100 || !rain::pawnNow)return;
    const auto pc=rain::word(rain::pawnNow+0x1ec),hud=rain::word(pc+0x3ac);
    if(!rain::kind(pc,"NMDPlayerController")||!rain::kind(hud,"NMDHUD"))return;
    const float dx=-149897.58f-camera[0],dy=-121108.79f-camera[1];
    float turn=std::remainder(std::atan2(dy,dx)-stock.yaw*(6.2831853f/65536.f),6.2831853f);
    float distance=std::sqrt(dx*dx+dy*dy);
    static bool arrived=false;
    if(distance<10.f)arrived=true;
    if(t>6400 && t<13900 && !arrived){
        if(std::fabs(turn)>.018f)pad.sThumbRX=short(std::copysign(11000.f+21760.f*std::min(1.f,std::fabs(turn)*4.f),turn));
        if(std::fabs(turn)<.32f)pad.sThumbLY=distance>32?32767:21000;
        if(t>=6500 && t<6640)pad.wButtons=XINPUT_GAMEPAD_LEFT_THUMB;
    }
    if(t<next)return;
    next=t+(t<48000?230:2000);
    if(auto f=rain::trace(L"route.txt")){
        fprintf(f,"%lu %.1f %.1f %.1f yaw=%d delta=%.3f pc=%x hud=%x tips=%u items=%u count=%u ignore=%u movies=%x/%x/%x key=%x\n",
            t,camera[0],camera[1],distance,stock.yaw,turn,rain::word(pc+0x6a8),rain::word(hud+0x604),rain::word(hud+0x614),rain::word(pc+0x6bc),
            rain::word(rain::word(pc+0x6c4)),rain::word(pc+0x36d)&255,rain::word(hud+0x5ec),rain::word(hud+0x5f0),rain::word(hud+0x5f4),pad.wButtons);
        fclose(f);
    }
}
#include "TitleInput.h"
using Poll=DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
extern "C" __attribute__((force_align_arg_pointer)) DWORD __cdecl MenuPoll(
        DWORD index,XINPUT_STATE* state,void* viewport,float dt) {
    const auto source=linkpad::mode();
    const bool adapted=source!=linkpad::PadType::stock;
    const bool motion=splitpad::enabled();
    if((adapted||motion) && index)return ERROR_DEVICE_NOT_CONNECTED;
    DWORD result=adapted?ERROR_SUCCESS:reinterpret_cast<Poll>(image+0x1952fdc)(index,state);
    if(adapted)*state={};
    if (!index && GetCurrentThreadId()==gameplay::gameThread && world::armed()) {
        if (tracking::automaticMovementSamples) {
            AcquireSRWLockShared(&fixtureGate);
            if (fixturePad) {
                *state={};
                fixturePad(&state->Gamepad,dt);
                if(rain::itemTrial()){
                    itemRoute(state->Gamepad);
#ifdef EIDOLON_ITEM_KEYS
                    itemKeys(viewport,state->Gamepad);
#endif
                }
                result=ERROR_SUCCESS;
            }
            ReleaseSRWLockShared(&fixtureGate);
        }
        const bool stockConnected=result==ERROR_SUCCESS; if(motion){
            bool eligible=inputReady.load();
            const DWORD now=GetTickCount();
            bool stockLive=result==ERROR_SUCCESS;
            DWORD pid=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&pid);
            eligible=eligible&&pid==GetCurrentProcessId();
            if(adapted||sense::requested())linkpad::service.allow(eligible);
            auto physical=adapted?linkpad::channel.read():linkpad::Snapshot{stockLive?state->Gamepad:linkpad::Pad{},now,0,stockLive};
            auto next=splitpad::choice.poll(physical,splitpad::motionChannel.read(),eligible,now,menuGeneration.load());
            if(next.cancel){cursor.thumbs={};cursor.pendingStart=false;}
            *state=next.state;result=ERROR_SUCCESS;
        }else if(adapted){
            bool eligible=inputReady.load();
            DWORD now=GetTickCount();
            DWORD owner=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&owner);
            eligible=eligible&&owner==GetCurrentProcessId();
            if(source!=linkpad::PadType::hands)linkpad::service.allow(eligible);
            auto before=linkpad::gamepad.packet;
            auto snapshot=linkpad::channel.read();
            if(!eligible || !snapshot.live || now-snapshot.tick>250 ||
                snapshot.epoch!=linkpad::gamepad.epoch){
                // Cancellation is not a standalone L3 release or a menu tap.
                cursor.thumbs={};cursor.pendingStart=false;
            }
            *state=linkpad::gamepad.poll(snapshot,eligible,now);
            ++linkpad::polls;
            if(state->dwPacketNumber!=before)++linkpad::changes;
        }
        if (!result && !inputReady) state->Gamepad={};
        if (trackingTrial && !result) cursor.recenter(state->Gamepad.wButtons);
        if (!result) cursor.update(viewport,state->Gamepad,dt);
        else cursor={}; if(atTitle.load())recordTitleInput(stockConnected);
        stickY=result?0:state->Gamepad.sThumbLY;
        stickRX=result?0:state->Gamepad.sThumbRX;
    }
    return result;
}
// Extra arguments come from the pinned WinDrv poll loop. The original
// stdcall consumes just the player index and the XINPUT_STATE pointer.
extern "C" __attribute__((naked)) void MenuPollThunk() {
    __asm__ volatile("pushl 8(%ebp)\n pushl %ebx\n pushl 16(%esp)\n pushl 16(%esp)\n"
                     "call _MenuPoll\n addl $16,%esp\n ret $8");
}
}
