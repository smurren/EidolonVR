// World-only cache for the private classic device. A block can capture or
// apply implicit state. Permanently bypass on stock block use. The verified
// UI save and restore is outside this scope and invalidated every world.
namespace stateReuse {
inline bool configured=false,enabled=false,audit=false;
inline DWORD epoch=0,owner=0;
inline UINT64 vertexHits=0,pixelHits=0;
inline unsigned disagree=0,blocks=0;
inline void invalidate(){owner=0;}
inline void begin(){
    if(!configured || blocks || epoch==0xffffffffu){enabled=false;return;}
    ++epoch; owner=GetCurrentThreadId(); enabled=true;
}
inline bool eligible(IDirect3DDevice9* d){
    if(!enabled || !owner || d!=selected)return false;
    if(owner==GetCurrentThreadId())return true;
    invalidate(); configured=false; return false;
}
// Tags cover individual float4 registers, including overlapping writes.
// The camera hook still processes all writes to the projection registers.
struct Set { DWORD values[256*4],stamp[256]; };
inline Set vs{},ps{};
template<int Slot> inline HRESULT WINAPI constants(IDirect3DDevice9* d,UINT start,const float* data,UINT n){
    struct Probe109 {
        UINT64 start;
        ~Probe109(){if(start)work::api[109].add(start);}
    } measure{Slot==109 && work::probe(109)?cycles():0};
    auto orig=reinterpret_cast<HRESULT(WINAPI*)(IDirect3DDevice9*,UINT,const float*,UINT)>(deviceOriginal[Slot]);
    constexpr UINT top=Slot==94?256:224;
    if(!eligible(d))return orig(d,start,data,n);
    if(!n || !data || start>=top || n>top-start){
        invalidate();
        return orig(d,start,data,n);
    }
    auto& group=Slot==94?vs:ps;
    auto* values=group.values+4*start;
    auto* tags=&group.stamp[start];
    bool same=true;
    for(UINT i=0;i<n&&same;++i) same=tags[i]==epoch;
    if(same && !memcmp(data,values,n*16)){
        bool ok=true;
        if(audit){
            float actual[256*4];
            auto result=Slot==94?d->GetVertexShaderConstantF(start,actual,n):d->GetPixelShaderConstantF(start,actual,n);
            ok=result==D3D_OK&&!memcmp(data,actual,n*16);
        }
        if(ok){++(Slot==94?vertexHits:pixelHits);return D3D_OK;}
        ++disagree;enabled=configured=false;
    }
    auto hr=orig(d,start,data,n);
    if(hr==D3D_OK)memcpy(values,data,n*16);
    for(UINT i=0;i<n;++i)tags[i]=hr==D3D_OK?epoch:0;
    return hr;
}
inline HRESULT WINAPI createBlock(IDirect3DDevice9* d,D3DSTATEBLOCKTYPE type,IDirect3DStateBlock9** block){
#ifdef EIDOLON_MENU
    if (!ui::active)
#endif
    {++blocks; invalidate();}
    return reinterpret_cast<decltype(&createBlock)>(deviceOriginal[59])(d,type,block);
}
inline HRESULT WINAPI beginBlock(IDirect3DDevice9* d) {
    ++blocks;invalidate();
    return reinterpret_cast<decltype(&beginBlock)>(deviceOriginal[60])(d);
}
inline void attach(void** t){
    if(!GetEnvironmentVariableW(L"EIDOLONVR_CONSTANTS",nullptr,0))return;
    audit=GetEnvironmentVariableW(L"EIDOLONVR_AUDIT_FIXTURE",nullptr,0)>0;
    configured=true;
    t[59]=reinterpret_cast<void*>(&createBlock); t[60]=reinterpret_cast<void*>(&beginBlock);
    t[109]=reinterpret_cast<void*>(&constants<109>);
}
}
