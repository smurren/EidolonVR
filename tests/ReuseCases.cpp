// Dispatch-only regression. Compile with exactly the renderer's feature flags.
#if !defined(EIDOLON_MENU) || !defined(EIDOLON_WORLD) || !defined(EIDOLON_HIGH) || !defined(EIDOLON_GAMEPLAY) || !defined(EIDOLON_CONTROLS)
#error Incomplete player features
#endif
#include <windows.h>
#include <cstdio>
#include "ResetObservers.h"

enum D3DSTATEBLOCKTYPE { D3DSBT_ALL=1 };
constexpr HRESULT D3D_OK=S_OK;
struct IDirect3DStateBlock9 {};
struct IDirect3DDevice9 {
    HRESULT GetVertexShaderConstantF(UINT,float*,UINT){return E_FAIL;}
    HRESULT GetPixelShaderConstantF(UINT,float*,UINT){return E_FAIL;}
};
namespace ui { bool active=false; }
namespace work { struct Sink{void add(UINT64){}} api[120]; bool probe(int){return false;} }
UINT64 cycles(){return 0;}
IDirect3DDevice9 stub;
IDirect3DDevice9* selected=&stub;
void* deviceOriginal[120]{};
unsigned writes=0,creates=0,begins=0;
HRESULT WINAPI set(IDirect3DDevice9*,UINT,const float*,UINT){++writes;return S_OK;}
HRESULT WINAPI create(IDirect3DDevice9*,D3DSTATEBLOCKTYPE,IDirect3DStateBlock9**){++creates;return S_OK;}
HRESULT WINAPI begin(IDirect3DDevice9*){++begins;return S_OK;}
#include "state-reuse.h"

static unsigned worldWrites(){
    float vec[4]={1,2,3,4};
    writes=0;
    stateReuse::begin();
    for(int i=0;i<2;++i){
        stateReuse::constants<94>(selected,0,vec,1);
        stateReuse::constants<109>(selected,0,vec,1);
    }
    stateReuse::invalidate();
    return writes;
}
#define REQUIRE(expr) do{ if(!(expr)){printf("FAIL %s\n",#expr);return 1;} }while(false)
int main(int argc,char**){
    deviceOriginal[94]=deviceOriginal[109]=reinterpret_cast<void*>(&set);
    deviceOriginal[59]=reinterpret_cast<void*>(&create);
    deviceOriginal[60]=reinterpret_cast<void*>(&begin);
    REQUIRE(SetEnvironmentVariableW(L"EIDOLONVR_CONSTANTS",L"1"));
    SetEnvironmentVariableW(L"EIDOLONVR_AUDIT_FIXTURE",nullptr);
    void* table[120]{};
    stateReuse::attach(table);
    REQUIRE(table[59]&&table[60]&&table[109]);
    auto save=reinterpret_cast<decltype(&create)>(table[59]);
    REQUIRE(worldWrites()==2);
    table[94]=reinterpret_cast<void*>(&stateReuse::constants<94>);
    resetObservers::Binding binding{table,table[17],table[37],table[84],table[94],table[109]};
    for(int i=0;i<2;++i){
        ui::active=true;
        REQUIRE(save(selected,D3DSBT_ALL,nullptr)==S_OK);
        ui::active=false;
        REQUIRE(stateReuse::blocks==0 && worldWrites()==2 && worldWrites()==2);
        resetObservers::Snapshot reset(binding,table);
        table[94]=table[109]=deviceOriginal[94];
        REQUIRE(!reset.finish(table,deviceOriginal));
        REQUIRE(stateReuse::eligible(selected)==false && worldWrites()==2);
    }
    REQUIRE(creates==2 && stateReuse::vertexHits==7 && stateReuse::pixelHits==7);
    if(argc==1){
        REQUIRE(save(selected,D3DSBT_ALL,nullptr)==S_OK && creates==3);
    }else{
        REQUIRE(reinterpret_cast<decltype(&begin)>(table[60])(selected)==S_OK && begins==1);
    }
    REQUIRE(stateReuse::blocks==1 && worldWrites()==4 && worldWrites()==4);
    printf("PASS UI save and reset retain reuse, %s disables it\n",argc==1?"unexpected CreateStateBlock":"BeginStateBlock");
}
