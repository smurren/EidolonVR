#pragma once
// Producer only. No new GPU commands or waits. Single writer per serialized
// viewport. A release publishes each immutable row. Export after disconnect.
namespace meter {
struct Point { LONGLONG q; UINT64 c; };
inline Point point(){return {tracking::tick(),cycles()};}
struct Poll {
    unsigned calls,pending,flush,errors,groups,pre,in,post;
    UINT64 c,preC,inC,postC;
    LONGLONG elapsed;
};
struct Frame {
    Point mark[9];
    Poll event,occlusion;
    unsigned index,beginCount,up,ordered,busy,late,reset,bypass,screen,clocked;
    LONGLONG origin,period;
};
inline Frame rows[12288]{};
inline std::atomic<unsigned> written{},seen{},allocFailed{};
inline thread_local Frame line{};
inline thread_local unsigned stage=0;
inline void stamp(unsigned i){
    if(line.mark[0].q && !line.mark[i].q){line.mark[i]=point();stage=i;}
}
inline HRESULT WINAPI scene(IDirect3DDevice9* d){
    if(d==selected){stamp(1);++line.beginCount;}
    return reinterpret_cast<decltype(&scene)>(deviceOriginal[41])(d);
}
// Time every event read, pending occlusion retry trains and a sparse
// rotating sample of all reads. Do not instrument the inner retry loop.
struct Watch final:public IDirect3DQuery9{
    IDirect3DQuery9* src;
    LONG refs=1;
    bool event;
    Point started{};
    unsigned idx=0;
    explicit Watch(IDirect3DQuery9* p,bool e):src(p),event(e){}
    HRESULT WINAPI QueryInterface(REFIID id,void** v) noexcept override{
        if(!v)return E_POINTER;
        if(IsEqualIID(id,__uuidof(IUnknown))||IsEqualIID(id,__uuidof(IDirect3DQuery9))){
            *v=this;AddRef();return S_OK;
        }
        return src->QueryInterface(id,v);
    }
    ULONG WINAPI AddRef() noexcept override{return InterlockedIncrement(&refs);}
    ULONG WINAPI Release() noexcept override{
        auto n=InterlockedDecrement(&refs);
        if(!n){src->Release();delete this;}return n;
    }
    HRESULT WINAPI GetDevice(IDirect3DDevice9** p) noexcept override{return src->GetDevice(p);}
    D3DQUERYTYPE WINAPI GetType() noexcept override{return src->GetType();}
    DWORD WINAPI GetDataSize() noexcept override{return src->GetDataSize();}
    HRESULT WINAPI Issue(DWORD flags) noexcept override{
        started={};return src->Issue(flags);
    }
    HRESULT WINAPI GetData(void* data,DWORD size,DWORD flags) noexcept override{
        if(!line.mark[0].q)return src->GetData(data,size,flags);
        auto& m=event?line.event:line.occlusion;
        ++m.calls;m.flush+=bool(flags&D3DGETDATA_FLUSH);
        if(idx!=line.index){started={};idx=line.index;}
        if(!started.q&&(event||line.clocked))started=point();
        auto hr=src->GetData(data,size,flags);
        if(hr==S_FALSE){
            ++m.pending;
            if(!started.q)started=point();
            if(stage<2)++m.pre;else if(stage<3)++m.in;else ++m.post;
        }else{
            if(FAILED(hr))++m.errors;
            if(started.q){
                auto end=point();++m.groups;
                const UINT64 cost=end.c>=started.c?end.c-started.c:0;
                m.c+=cost;m.elapsed+=end.q-started.q;
                if(stage<2)m.preC+=cost;else if(stage<3)m.inC+=cost;else m.postC+=cost;
                started={};
            }
        }
        return hr;
    }
};
inline HRESULT WINAPI create(IDirect3DDevice9* d,D3DQUERYTYPE k,IDirect3DQuery9** out){
    auto hr=reinterpret_cast<decltype(&create)>(deviceOriginal[118])(d,k,out);
    if(SUCCEEDED(hr)&&out&&*out&&d==selected&&(k==D3DQUERYTYPE_OCCLUSION||k==D3DQUERYTYPE_EVENT)){
        auto* w=new(std::nothrow) Watch(*out,k==D3DQUERYTYPE_EVENT);
        if(w)*out=w;else ++allocFailed;
    }
    return hr;
}
inline void finish(unsigned nLate,unsigned nReset,unsigned nBypass){
    const auto p=point();
    const auto frame=seen.fetch_add(1,std::memory_order_relaxed)+1;
    if(line.mark[0].q && line.index==frame){
        line.mark[8]=p;
        line.late=displayGrid::late.load()-nLate;
        line.reset=displayGrid::resync.load()-nReset;
        line.bypass=displayGrid::bypass.load()-nBypass;
        line.screen=unsigned(rain::screen.load());
        // Dense startup, then every seventh. Keep rotating full-poll
        // samples separately. Independent of the 8-frame timestamp stride.
        if(frame<=720||frame%7==0||line.clocked){
            auto n=written.load(std::memory_order_relaxed);
            if(n<_countof(rows)){rows[n]=line;written.store(n+1,std::memory_order_release);}
        }
    }
    line={};line.mark[0]=p;stage=0;
    line.index=frame+1;line.clocked=(frame%61==37);
}
inline void save(FILE* log,LONGLONG epoch,double ms){
    auto count=written.load(std::memory_order_acquire);
    fprintf(log,"return meter frames=%u rows=%u capacity=%u wrapFailures=%u\n",seen.load(),count,unsigned(_countof(rows)),allocFailed.load());
    wchar_t name[MAX_PATH]{};
    if(swprintf(name,MAX_PATH,L"%ls\\return.csv",desktopEvidence)<=0||!desktopEvidence[0])return;
    auto f=_wfopen(name,L"wx");if(!f)return;
    fprintf(f,"index,gate_ms,origin_ms,period_ms,late,reset,bypass,screen,beginCount,up,ordered,busy,clocked");
    for(auto s:{"start","scene","eye","endWorld","offer","presentEntry","runtime","gate","return"})fprintf(f,",%s_us,%s_k",s,s);
    for(auto s:{"event","occ"})fprintf(f,",%sCalls,%sPending,%sFlush,%sErrors,%sGroups,%sPre,%sIn,%sPost,%sK,%sPreK,%sInK,%sPostK,%sUs",s,s,s,s,s,s,s,s,s,s,s,s,s);
    fputc('\n',f);
    for(unsigned j=0;j<count;j++){
        const auto& r=rows[j];
        fprintf(f,"%u,%.4f,%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u,%u,%u",r.index,(r.mark[7].q-epoch)*ms,r.origin?(r.origin-epoch)*ms:0.,r.period*ms,r.late,r.reset,r.bypass,r.screen,r.beginCount,r.up,r.ordered,r.busy,r.clocked);
        for(auto& p:r.mark)fprintf(f,",%.1f,%.2f",p.q?(p.q-r.mark[0].q)*ms*1000.:-1.,p.q&&p.c>=r.mark[0].c?(p.c-r.mark[0].c)*.001:-1.);
        for(auto m:{r.event,r.occlusion})fprintf(f,",%u,%u,%u,%u,%u,%u,%u,%u,%.2f,%.2f,%.2f,%.2f,%.1f",m.calls,m.pending,m.flush,m.errors,m.groups,m.pre,m.in,m.post,m.c*.001,m.preC*.001,m.inC*.001,m.postC*.001,m.elapsed*ms*1000.);
        fputc('\n',f);
    }
    fclose(f);
}
}
