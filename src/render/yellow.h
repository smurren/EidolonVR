// Only the verified instanced blade light uses this c0 multiplier.
namespace yellow {
constexpr float gain=.392f;
inline ComPtr<IDirect3DPixelShader9> ps;
inline ComPtr<IDirect3DVertexShader9> vs;
template<class T> bool matches(T* s,ComPtr<T>& cached,unsigned expected){
 if(!s)return false;
 if(s==cached.Get())return true;
 DWORD words[4096];UINT bytes=sizeof words;
 if(FAILED(s->GetFunction(words,&bytes))||bytes>sizeof words||bytes%4)return false;
 unsigned h=2166136261u;
 for(unsigned i=0;i<bytes/4;i++)h=(h^words[i])*16777619u;
 if(h!=expected)return false;
 cached=s;return true;
}
template<class Draw> HRESULT apply(IDirect3DDevice9* d,Draw draw){
 D3DVIEWPORT9 vp{};
 if(FAILED(d->GetViewport(&vp))||vp.Width!=eyeWidth||vp.Height!=height||vp.Y||(vp.X&&vp.X!=eyeWidth))return draw();
 ComPtr<IDirect3DPixelShader9> p;
 if(FAILED(d->GetPixelShader(&p))||!matches(p.Get(),ps,0x029c8faeu))return draw();
 ComPtr<IDirect3DVertexShader9> v;
 if(FAILED(d->GetVertexShader(&v))||!matches(v.Get(),vs,0x60dfb58au))return draw();
 UINT fq=0,inst=0;float fade[4];ComPtr<IDirect3DBaseTexture9> tex;D3DSURFACE_DESC desc{};
 if(FAILED(d->GetStreamSourceFreq(0,&fq))||fq!=(D3DSTREAMSOURCE_INDEXEDDATA|100)||
    FAILED(d->GetStreamSourceFreq(3,&inst))||inst!=(D3DSTREAMSOURCE_INSTANCEDATA|1)||
    FAILED(d->GetVertexShaderConstantF(9,fade,1))||fade[0]!=1000||fabsf(fade[1]-.002f)>1.e-6f||
    FAILED(d->GetTexture(2,&tex))||!tex||tex->GetType()!=D3DRTYPE_TEXTURE||tex->GetLevelCount()!=11||
    FAILED(static_cast<IDirect3DTexture9*>(tex.Get())->GetLevelDesc(0,&desc))||
    desc.Width!=1024||desc.Height!=1024||desc.Format!=D3DFMT_DXT5)return draw();
 float old[4],scaled[4];
 if(FAILED(d->GetPixelShaderConstantF(0,old,1)))return draw();
 memcpy(scaled,old,sizeof old);
 for(int j=0;j<3;j++)scaled[j]*=gain;
 if(FAILED(d->SetPixelShaderConstantF(0,scaled,1)))return draw();
 auto hr=draw();
 auto restore=d->SetPixelShaderConstantF(0,old,1);
 if(FAILED(restore))restore=d->SetPixelShaderConstantF(0,old,1);
 return FAILED(hr)?hr:restore;
}
}
