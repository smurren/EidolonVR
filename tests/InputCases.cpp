// Exercise the actual adapter and existing software OpenXR dispatch only.
#define XR_OFFLINE
#include "render/Automatic.h"
#include "render/level-reference.h"
#include "action-sim.h"

#include <cassert>
#undef assert
#define assert(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);}}while(0)

using linkpad::Pad;
using linkpad::PadType;
using prompts::Style;
using splitpad::Automatic;

// No hardware or desktop events. Exercise the game's existing cursor rules
// with local substitutes for the window, gesture and movie endpoints.
#define EIDOLON_HIGH
#include "render/dimensions.h"
namespace tracking { inline LONGLONG tick(){return 1;} }
namespace rain::lettering { inline unsigned titles=0; void titleConfirm(){++titles;} }
namespace controls {
void *movieViewport=nullptr,*movieQuery=nullptr,*sending=nullptr;
bool mouseMoved=false,down=false;
POINT point{},mousePoint{};
const POINT* fixturePoint=nullptr;
unsigned tapped=0;
struct Mouse {
    void* viewport;void* client;void** methods;
    void move(unsigned,float,float)const{}
    void tap(unsigned name)const{tapped=name;}
};
#define GetAsyncKeyState(k) (down?0x8000:0)
#define GetForegroundWindow() nullptr
bool foreground=true;
#define GetWindowThreadProcessId(w,p) (*(p)=foreground?GetCurrentProcessId():0)
#include "CursorCases.h"
#undef GetWindowThreadProcessId
#undef GetForegroundWindow
#undef GetAsyncKeyState
void menuCases(){
    Cursor cursor{};
    void* viewport[12]{};
    void** methods=nullptr;
    viewport[10]=&methods;
    auto step=[&](WORD buttons){
        Pad p{};p.wButtons=buttons;
        cursor.update(viewport,p,.01f);
        return p.wButtons;
    };
    atTitle=inputReady=true;
    centerGeneration=shownGeneration=menuGeneration=1;
    foreground=false;
    step(linkpad::accept);
    assert(!tapped&&!cursor.active&&cursor.rearm&&titleBlocked==1);
    foreground=true;
    step(linkpad::accept);
    assert(!tapped&&cursor.active&&cursor.rearm);
    step(0);
    assert(!cursor.rearm);
    mousePoint={3010,970};mouseMoved=true;
    step(0);
    assert(point.x==3010&&point.y==970);
    down=true;step(linkpad::accept);assert(!tapped);
    down=false;step(0);step(linkpad::accept);
    assert(tapped==0x2a4c3b8&&rain::lettering::titles==1);
    atTitle=false;menuGeneration=2;
    step(0);assert(step(linkpad::pack)==linkpad::pack);
    tapped=0;centerGeneration=shownGeneration=menuGeneration=3;
    step(linkpad::cancel);assert(!tapped);
    step(0);step(linkpad::cancel);assert(tapped==0x2a4c408);
    tapped=0;step(0);step(linkpad::pause);step(0);
    assert(tapped==0x2a4c408&&toggles==1);
    puts("PASS desktop cursor adoption, held-click exclusion, title, backpack, menu rearm, Back and pause");
}
}

static void sources(){
    Automatic route;
    auto tick=[&](WORD xbox,WORD xr,bool ready=true,int noise=0){
        linkpad::Snapshot s{{},100,1,true};
        s.pad.wButtons=xbox;
        s.pad.sThumbLX=SHORT(noise);
        splitpad::MotionSnapshot hands{};
        hands.input={{},100,1,true};
        hands.input.pad.wButtons=xr;
        return route.poll(s,hands,ready,100,1).state.Gamepad.wButtons;
    };
    BYTE usb[64]={1,128,128,128,128,8};
    BYTE bt[78]={0x31,1,128,128,128,128,0,0,0,8};
    Pad decoded{};
    auto sony=[&](BYTE ds4,BYTE ds5){
        usb[5]=ds4|8;bt[9]=ds5|8;
        assert(linkpad::ds4.feed(PadType::ds4,1,usb,sizeof(usb),100,decoded));
        assert(linkpad::ds5.feed(PadType::ds5,2,bt,sizeof(bt),100,decoded));
    };
    sony(0,0);
    assert(!tick(0,0)&&!tick(0,0,true,4200)&&route.artwork()==Style::authored);
    assert(tick(linkpad::accept,0)==linkpad::accept&&route.artwork()==Style::xbox);
    assert(!tick(0,0));
    assert(tick(0,linkpad::pack)==linkpad::pack&&route.artwork()==Style::authored);
    route.crossBinding=true;
    assert(route.artwork()==Style::sense);
    assert(!tick(0,0)&&tick(linkpad::pause,0)==linkpad::pause&&route.artwork()==Style::xbox);
    assert(!tick(0,0));
    sony(32,0);
    assert(tick(linkpad::accept,0)==linkpad::accept&&route.artwork()==Style::dualshock4);
    sony(0,0);
    assert(!tick(linkpad::accept,0)); // delayed release from duplicate translation
    assert(!tick(0,0));
    sony(0,16);
    assert(tick(0,0)==linkpad::primary&&route.artwork()==Style::dualsense);
    assert(!tick(0,0,false)&&!tick(0,0));
    sony(0,0);
    assert(!tick(0,0));
    sony(0,16);
    assert(tick(0,0)==linkpad::primary);
    assert(!linkpad::ds5.feed(PadType::ds5,2,bt,77,100,decoded));
    assert(!tick(0,0)&&route.active==Automatic::total);
    assert(tick(linkpad::pack,0)==linkpad::pack);
    assert(tick(linkpad::pack,linkpad::accept)==linkpad::pack);
    assert(!tick(0,linkpad::accept)&&!tick(0,0));
    assert(tick(0,linkpad::accept)==linkpad::accept);
    puts("PASS idle/noise, four sources, overlap, disconnect, focus, confirm, backpack and prompt selection");
}

static void actions(){
    splitpad::Driver driver;
    assert(driver.start(splitpad::sim::get,1,1,nullptr,false));
    Pad out{};
    auto step=[&](WORD buttons,bool focused=true){
        Pad p{};p.wButtons=buttons;
        splitpad::sim::intent.send(p,true,GetTickCount());
        return driver.sample(focused,out,4,true);
    };
    assert(!step(0)&&step(0));
    assert(driver.sonyRight&&driver.missingMenu);
    for(WORD bit:{linkpad::accept,linkpad::cancel,linkpad::primary,linkpad::pack,linkpad::prev,linkpad::next})
        assert(step(bit)&&out.wButtons==bit);
    assert(step(0)&&step(linkpad::pause)&&!out.wButtons);
    Sleep(35);
    assert(step(0)&&out.wButtons==linkpad::pause);
    assert(step(0)&&!out.wButtons);
    // Simulate a driver that exposes an actual menu binding. Raw Options
    // must be suppressed even while the validated report stream continues.
    driver.bound=[](XrSession session,const XrBoundSourcesForActionEnumerateInfo* info,
                    uint32_t n,uint32_t* count,XrPath* paths) XRAPI_PTR -> XrResult {
        if(info->action==splitpad::menu+1&&n){*count=1;*paths=1;return XR_SUCCESS;}
        return splitpad::sim::sources(session,info,n,count,paths);
    };
    driver.describe();
    assert(!driver.missingMenu&&driver.menuSource);
    assert(step(0)&&step(linkpad::pause));
    Sleep(35);
    assert(step(0)&&!out.wButtons);
    driver.bound=splitpad::sim::sources;
    driver.describe();
    assert(step(linkpad::pause)&&!step(0,false));
    assert(!step(0)&&step(0)&&!out.wButtons);
    splitpad::sim::detached=1u<<splitpad::look;
    assert(step(linkpad::accept) && out.wButtons==linkpad::accept && !out.sThumbRX);
    driver.stop();
    splitpad::MotionChannel motion;
    Automatic route;
    motion.send({},true,100);
    auto read=[&](unsigned context){return route.poll({},motion.read(),true,100,context).state.Gamepad.wButtons;};
    assert(!read(4));
    Pad p{};p.wButtons=linkpad::pause;
    motion.send(p,true,100,4);
    assert(!read(5)); // menu transition
    motion.send(p,true,100,5);
    assert(read(5)==linkpad::pause&&!read(5));
    puts("PASS simulated XR actions, missing-menu Options release, interruption, context and single consumption");
}

static void gestures(){
    assert(sense::right(0x54c,0x0e46)&&!sense::right(0x54c,0xce6));
    sense::Reports reports;
    sense::Gesture gesture;
    BYTE data[78]={0x31,1};
    auto feed=[&](DWORD t,bool down){
        data[10]=down?2:0;reports.feed(1,data,78,t);
        return gesture.poll(reports.read(),t,true);
    };
    assert(!feed(0,false)&&!feed(20,true));
    for(unsigned i=1;i<=5;i++)assert(!feed(20+i*80,true));
    assert(!feed(450,false)&&gesture.holds==1);
    assert(!feed(460,true));
    data[1]=0;reports.feed(1,data,78,470);
    assert(!gesture.poll(reports.read(),480,true)&&!reports.read().live);
    controls::ThumbChord chord;
    auto held=[&](DWORD t){WORD keys=linkpad::ls|linkpad::rs;return chord.poll(keys,t,true);};
    assert(!held(1)&&!held(650)&&held(651)&&!held(800));
    puts("PASS right Sense identity/report guard, long hold suppression, L3+R3 single recenter");
}

#include "ArtworkCases.h"
static void glyphs(){checkArtwork();}

#include "ProfileCases.h"

int main(){
    SetEnvironmentVariableW(L"EIDOLONVR_SENSE_OPTIONS",L"1");
    sources();actions();gestures();glyphs();controls::menuCases();
    coverage::check();
}
