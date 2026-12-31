#pragma once
#include "input-model.h"
#include "prompt-art.h"
namespace rain::lettering {
inline DWORD preparedThread=0;
inline unsigned preparedMovie=0;
struct Field{
    unsigned id,start,extent,height,original;
    int left,top,bottom; // twips in the journal
};
inline bool set(unsigned char* b,const Field& f,unsigned size){
    auto r=b+f.start+2;
    unsigned width=r[0]>>3;
    if(width<10||width>16 || (f.start+2+(5+4*width+7)/8+4)!=f.height ||
        b[f.start]!=unsigned(f.id&255)||b[f.start+1]!=(f.id>>8)||
        (b[f.height]|(unsigned(b[f.height+1])<<8))!=20*f.original)return false;
    const int limit=1<<(width-1);
    for(int v:{f.left,f.top,f.bottom})if(v < -limit || v>=limit)return false;
    auto write=[&](int n,int v){
        for(unsigned j=0;j<width;++j){
            unsigned k=5+n*width+j,mask=128>>(k&7);
            auto& c=r[k/8]; c=(c&~mask)|((unsigned(v)&(1u<<(width-j-1)))?mask:0);
        }
    };
    write(0,f.left);write(2,f.top);write(3,f.bottom);
    b[f.height]=size*20&255u;b[f.height+1]=(size*20)>>8;
    constexpr char mark[]="size=\"18\"";
    for(unsigned j=f.height+2;j+sizeof(mark)-1<=f.start+f.extent;++j){
        if(!memcmp(b+j,mark,sizeof(mark)-1)){b[j+6]='0'+size/10;b[j+7]='0'+size%10;}
    }
    return true;
}

inline bool tables(Table& pool){
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    return get(base+0x29ee0c0,&names,12)&&names.n<=names.cap&&names.n<=1000000&&
           get(base+0x2a305d8,&pool,12)&&pool.n<=pool.cap&&pool.n<=200000;
}
inline int movie(Table pool,bool journal,unsigned& idx){
    const char* key=journal?"nmd_journal":"nmd_hud";
    unsigned p=0;
    // Restrict discovery to the observed load neighborhood. Require one exact
    // class, outer, name, matching object index, array and movie fingerprint.
    const unsigned known=journal?46628u:46120u;
    for(unsigned j=known-128;j<pool.n&&j<=known+128;j++){
        auto v=word(pool.list+j*4);
        if(v&&is(v,key)&&kind(v,"SwfMovie")&&is(word(v+40),"nomadhud")&&word(v+32)==j){
            if(p)return 2;
            p=v;idx=j;
        }
    }
    Table t{};
    if(!p||!get(p+0x3c,&t,12)||t.n!=(journal?6446085u:100059u)||t.n>t.cap||
        word(t.list)!=0x15584647||word(t.list+4)!=t.n)return 3;
    auto b=reinterpret_cast<unsigned char*>(t.list);
    MEMORY_BASIC_INFORMATION info{};
    if(!VirtualQuery(b,&info,sizeof(info))||info.Type!=MEM_PRIVATE||info.Protect!=PAGE_READWRITE||
        reinterpret_cast<uintptr_t>(info.BaseAddress)+info.RegionSize-t.list<t.n)return 4;
    unsigned h=2166136261u;
    for(unsigned n=0;n<t.n;n++)h=(h^b[n])*16777619u;
    if(h!=(journal?0xa74a22d8u:0x0b084e84u))return 5;
    if(!journal){
        if(preparedMovie && preparedMovie!=p)return 6;
        preparedMovie=p;
        return 0;
    }
    return set(b,{1608,6259644,149,6259658,18,-40,-132,570},26)?0:7;
}
inline void prepare(){
    static bool done=false;if(done)return;done=true;
    auto saved=names;Table pool{};unsigned j=0,k=0;
    int a=1,b=1;
    if(tables(pool)){
        a=movie(pool,false,j);
        b=movie(pool,true,k);
        if(!a)preparedThread=GetCurrentThreadId();
    }
    names=saved;
    wchar_t path[MAX_PATH]{};
    auto n=GetEnvironmentVariableW(L"EIDOLONVR_SESSION",path,MAX_PATH);
    if(!n||n>=MAX_PATH-20)return;
    wcscat(path,L"\\print.txt");
    if(auto f=_wfopen(path,L"wx")){
        fprintf(f,"HUD %d index %u journal %d index %u sizes 36 30 30 26\n",a,j,b,k);
        fclose(f);
    }
}
}
