#pragma once
// Private D3D9 upload experiment. Device-thread owned, no retained caller memory.
struct StreamUP {
    static constexpr UINT V=1024*1024,I=512*1024;
    ComPtr<IDirect3DVertexBuffer9> vb;
    ComPtr<IDirect3DIndexBuffer9> ib;
    UINT v=0,i=0;
    bool failed=false;
    std::atomic<unsigned> calls{},groups{},large{},wraps{},errors{},fallback{};
    void reset(){vb.Reset();ib.Reset();i=v=0;failed=false;}
    bool ensure(IDirect3DDevice9* d){
        if(vb&&ib)return true;
        D3DCAPS9 caps{};
        constexpr DWORD use=D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY;
        if(FAILED(d->GetDeviceCaps(&caps))||!(caps.DevCaps2&D3DDEVCAPS2_STREAMOFFSET)||
            FAILED(d->CreateVertexBuffer(V,use,0,D3DPOOL_DEFAULT,&vb,nullptr))||
            FAILED(d->CreateIndexBuffer(I,use,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&ib,nullptr))){
            reset();failed=true;++errors;return false;
        }
        return true;
    }
    template<typename T> static bool put(T* buffer,UINT offset,const void* source,UINT size){
        void* p=nullptr;
        if(FAILED(buffer->Lock(offset,size,&p,offset?D3DLOCK_NOOVERWRITE:D3DLOCK_DISCARD)))return false;
        std::memcpy(p,source,size);
        return SUCCEEDED(buffer->Unlock());
    }
    bool submit(IDirect3DDevice9* d,UINT n,UINT count,const void* indices,const void* data,UINT stride,HRESULT& hr){
        UINT freq=0;
        if(failed||FAILED(d->GetStreamSourceFreq(0,&freq))||freq!=1||!ensure(d))return false;
        const UINT bytes=n*stride,words=count*6;
        if(v+bytes>V||i+words>I){v=i=0;++wraps;}
        auto startV=v,startI=i;
        v+=(bytes+15)&~15u;i+=(words+3)&~3u;
        if(!put(vb.Get(),startV,data,bytes)||!put(ib.Get(),startI,indices,words)){
            failed=true;++errors;return false;
        }
        using Fn=HRESULT (WINAPI*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT);
        auto fn=reinterpret_cast<Fn>(deviceOriginal[82]);
        bool bound=SUCCEEDED(d->SetStreamSource(0,vb.Get(),startV,stride))&&SUCCEEDED(d->SetIndices(ib.Get()));
        if(bound){
            hr=fn(d,D3DPT_TRIANGLELIST,0,0,n,startI/2,count);
            ++calls;groups+=count==96;large+=count>96;
        }
        // Reproduce both documented post-UP unbindings, including failure cleanup.
        auto a=d->SetStreamSource(0,nullptr,0,0),b=d->SetIndices(nullptr);
        if(!bound||FAILED(a)||FAILED(b)||(bound&&FAILED(hr))){
            failed=true;++errors;
            if(bound&&SUCCEEDED(hr))hr=FAILED(a)?a:b;
        }
        return bound; // never submit twice after a dispatch
    }
};
inline StreamUP streamUP;
