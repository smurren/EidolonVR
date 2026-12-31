#pragma once
// Only installed on the local stand-in. Ranges are inclusive of the underlying
// API and cycle probe cost. No overlap between distinct leaf dispatches assumed.
namespace work {
inline bool enabled=false;
inline unsigned frames=0;
inline unsigned calls[119]{},duplicates[119]{},states[512]{},stamp[512]{};
inline void observe(int s,unsigned i,unsigned value) {
    if(i>=512)return;
    if(stamp[i]==frames && states[i]==value)++duplicates[s];
    stamp[i]=frames;states[i]=value;
}
inline void state(DWORD slot,D3DSAMPLERSTATETYPE type,DWORD v){observe(69,slot*16+unsigned(type),v);}
inline void state(D3DRENDERSTATETYPE type,DWORD v){observe(57,256+unsigned(type),v);}
inline bool measuring();
inline bool probe(unsigned i){return measuring() && (++calls[i]%71==1);}

inline Cost api[119],total,empty;
inline UINT64 start=0;
inline bool measuring() { return enabled && renderProfile.worldStart && renderProfile.frames%64==23; }
inline void begin() {
    if (!measuring()) return;
    ++frames; start=cycles();
    for(unsigned i=0;i<64;i++) empty.add(cycles());
}
inline void finish() {
    if (!measuring() || !start) return;
    total.add(start); start=0;
}
template<int Slot,typename... Args>
HRESULT WINAPI timed(IDirect3DDevice9* d,Args... args) {
    auto real=reinterpret_cast<decltype(&timed<Slot,Args...>)>(deviceOriginal[Slot]);
    if (!measuring()) return real(d,args...);
    if constexpr(Slot==69||Slot==57)state(args...);
    if(!probe(Slot)) return real(d,args...);
    auto t=cycles(); auto hr=real(d,args...); api[Slot].add(t); return hr;
}
template<int Slot,typename... Args>
void install(void** table,HRESULT (STDMETHODCALLTYPE IDirect3DDevice9::*)(Args...)) {
    table[Slot]=reinterpret_cast<void*>(&timed<Slot,Args...>);
}
inline void attach(void** t) {
    if(!GetEnvironmentVariableW(L"EIDOLONVR_COST_FIXTURE",nullptr,0)) return;
    enabled=true;
    install<23>(t,&IDirect3DDevice9::CreateTexture);
    install<26>(t,&IDirect3DDevice9::CreateVertexBuffer);
    install<27>(t,&IDirect3DDevice9::CreateIndexBuffer);
    install<28>(t,&IDirect3DDevice9::CreateRenderTarget);
    install<29>(t,&IDirect3DDevice9::CreateDepthStencilSurface);
    install<34>(t,&IDirect3DDevice9::StretchRect);
    install<39>(t,&IDirect3DDevice9::SetDepthStencilSurface);
    install<43>(t,&IDirect3DDevice9::Clear);
    install<47>(t,&IDirect3DDevice9::SetViewport);
    install<57>(t,&IDirect3DDevice9::SetRenderState);
    install<65>(t,&IDirect3DDevice9::SetTexture);
    install<67>(t,&IDirect3DDevice9::SetTextureStageState);
    install<69>(t,&IDirect3DDevice9::SetSamplerState);
    install<75>(t,&IDirect3DDevice9::SetScissorRect);
    install<81>(t,&IDirect3DDevice9::DrawPrimitive);
    install<83>(t,&IDirect3DDevice9::DrawPrimitiveUP);
    install<87>(t,&IDirect3DDevice9::SetVertexDeclaration);
    install<92>(t,&IDirect3DDevice9::SetVertexShader);
    install<100>(t,&IDirect3DDevice9::SetStreamSource);
    install<104>(t,&IDirect3DDevice9::SetIndices);
    install<107>(t,&IDirect3DDevice9::SetPixelShader);
    install<109>(t,&IDirect3DDevice9::SetPixelShaderConstantF);
}
inline void report(FILE* f) {
    if (!enabled) return;
    fprintf(f,"api frames %u measured %u Mcycles %.4f blank %.1f\n",frames,total.n,total.mean(),empty.mean()*1e6);
    for(unsigned i=0;i<119;i++) if(api[i].n) fprintf(f,"api slot %u calls %u Mcycles %.4f total %u same %u\n",i,api[i].n,api[i].sum*1e-6,calls[i],duplicates[i]);
}
}
