#pragma once
#include "print.h"
#include "Automatic.h"
#include "TitleArgument.h"

namespace rain::lettering {
// Only before the normal title click, on the verified game thread.
// The single game-owned string argument is used later by the existing
// StartGame event. Leave all GFx objects and dispatch targets untouched.
inline int bindChoice(Table pool,unsigned movieIdx,prompts::Style style){
    if(!pawnNow||
        pool.n<=46066||movieIdx>=pool.n)return 11;
    auto at=[&](unsigned idx){return word(pool.list+idx*4);};
    unsigned fun=at(46066),owner=word(fun+40);
    unsigned hud=word(word(pawnNow+0x1ec)+0x3ac),o=word(hud+0x5ec);
    if(!fun||!owner||!hud||!o||word(fun+32)!=46066||!kind(fun,"Function")||
       !is(fun,"StartGame")||!is(owner,"NMDHudMovie")||!kind(owner,"Class")||!kind(hud,"NMDHUD")||word(o+32)>=pool.n||at(word(o+32))!=o||
       word(o+52)!=owner||!word(o+0x3c)||word(o+0xc4)!=at(movieIdx)||!(word(o+0xc8)&1))return 12;
    Table sc{};
    if(!get(fun+0x54,&sc,12)||sc.n!=30||sc.cap!=30||sc.list<0x10000||sc.list>0xffffffe0)return 13;
    MEMORY_BASIC_INFORMATION mi{};
    auto p=reinterpret_cast<unsigned char*>(sc.list);
    if(!VirtualQuery(p,&mi,sizeof mi)||mi.Type!=MEM_PRIVATE||mi.State!=MEM_COMMIT||
        mi.Protect!=PAGE_READWRITE||reinterpret_cast<uintptr_t>(mi.BaseAddress)+mi.RegionSize-sc.list<sc.n)return 14;
    unsigned target=word(sc.list+1);
    if(!target||!kind(target,"Function")||!is(target,"ActionScriptVoid")||
       !is(word(target+40),"GFxMoviePlayer")||word(target+32)>=pool.n||at(word(target+32))!=target)return 15;
    return prompts::select(p,sc.n,style)?0:16;
}
// Only the first confirmation before the game receives the title click.
// An unrecognized event or movie leaves startGame and authored frames intact.
inline void titleConfirm(){
    static bool attempted=false;
    if(attempted)return;
    attempted=true;
    const auto style=splitpad::choice.artwork();
    int result=0;
    if(style!=prompts::Style::authored){
        result=1;
        if(preparedThread==GetCurrentThreadId() && preparedMovie){
            const auto saved=names;Table pool{};
            if(tables(pool)){
                unsigned idx=0;
                result=movie(pool,false,idx);
                if(!result)result=bindChoice(pool,idx,style);
            }
            names=saved;
        }
    }
    wchar_t path[MAX_PATH]{};
    auto n=GetEnvironmentVariableW(L"EIDOLONVR_SESSION",path,MAX_PATH);
    if(n&&n<MAX_PATH-20){
        wcscat(path,L"\\print.txt");
        if(auto f=_wfopen(path,L"a")){
            fprintf(f,"title glyphs=%u result=%d authored=%u\n",unsigned(style),result,unsigned(result!=0||style==prompts::Style::authored));
            fclose(f);
        }
    }
}
}


