// Shared UI routing for the repeated menu draw lists.
// The two opaque world blits precede equal right and left UI batches.
// Keep the right batch as the stock control. Route the left draws once.
namespace ui {
inline unsigned index=0, blits=0, right=0, left=0;
inline UINT triangles[512]{};
inline bool active=false, failed=false, composited=false;
inline DWORD lastCheck=0;
inline ComPtr<IDirect3DTexture9> layer, reduced;
inline ComPtr<IDirect3DSurface9> surface, background, small;
inline ComPtr<IDirect3DStateBlock9> saved;
inline HRESULT saveState(IDirect3DDevice9* d) {
    return saved ? saved->Capture() : d->CreateStateBlock(D3DSBT_ALL,&saved);
}
#ifdef EIDOLON_MENU
#include "menu-transfer.h"
#else
inline void path(wchar_t (&name)[MAX_PATH],const wchar_t* suffix) {
    swprintf(name,MAX_PATH,L"%ls\\ui-%u.%ls",desktopEvidence,index,suffix);
}
inline void begin() {
    if (active || !desktopEvidence[0] || index>=7 || GetTickCount()-lastCheck<90) return;
    lastCheck=GetTickCount();
    wchar_t name[MAX_PATH];
    path(name,L"request");
    if (GetFileAttributesW(name)==INVALID_FILE_ATTRIBUTES) return;
    active=true;
    failed=composited=false;
    blits=right=left=0;
}
#endif
inline bool state(IDirect3DDevice9* d,D3DRENDERSTATETYPE key,DWORD expected) {
    DWORD value=0;
    return SUCCEEDED(d->GetRenderState(key,&value)) && value==expected;
}
#ifdef EIDOLON_MENU
// The redirect is still eye-sized here. The original D24S8 surface stays
// bound. Each left mask writes once at stock coordinates before its fills.
// Preserve the scissor-free Scaleform viewport until the final HUD crop.
// Compare the operation and eye-local bounds at matching batch indices.
struct BookClip {
    UINT x,y,w,h;
    bool mask;
};
inline BookClip masks[512]{};
inline bool clippedBook(IDirect3DDevice9* d,const D3DVIEWPORT9& vp,bool second) {
    if (rain::screen.load()!=rain::inventory || vp.MinZ!=0 || vp.MaxZ!=.001f ||
        !vp.Width || vp.Width>=eyeWidth || !vp.Height || vp.Height>=height ||
        vp.Y>height-vp.Height || vp.X>width-vp.Width) return false;
    const UINT x=vp.X-(second?eyeWidth:0);
    const UINT i=second?right:left;
    if (x>eyeWidth-vp.Width || !i || i>=_countof(masks) ||
        (second?left!=0:i>=right)) return false;
    const bool write=state(d,D3DRS_COLORWRITEENABLE,0);
    if ((!write && !state(d,D3DRS_COLORWRITEENABLE,15)) ||
        !state(d,D3DRS_STENCILENABLE,TRUE) || !state(d,D3DRS_TWOSIDEDSTENCILMODE,FALSE) ||
        !state(d,D3DRS_STENCILMASK,0xffffffff) || !state(d,D3DRS_STENCILWRITEMASK,0xffffffff) ||
        !state(d,D3DRS_STENCILFAIL,D3DSTENCILOP_KEEP) || !state(d,D3DRS_STENCILZFAIL,D3DSTENCILOP_KEEP) ||
        !state(d,D3DRS_STENCILFUNC,write?D3DCMP_EQUAL:D3DCMP_LESSEQUAL) ||
        !state(d,D3DRS_STENCILPASS,write?D3DSTENCILOP_INCR:D3DSTENCILOP_KEEP) ||
        !state(d,D3DRS_STENCILREF,write?0:1) ||
        !state(d,D3DRS_ZENABLE,FALSE) || !state(d,D3DRS_ZWRITEENABLE,FALSE) ||
        !state(d,D3DRS_SCISSORTESTENABLE,FALSE) || !state(d,D3DRS_ALPHATESTENABLE,FALSE)) return false;
    const auto same=[&](const BookClip& a){return a.x==x && a.y==vp.Y && a.w==vp.Width && a.h==vp.Height;};
    if (write) {
        ComPtr<IDirect3DSurface9> ds;
        D3DSURFACE_DESC s{};
        if (FAILED(d->GetDepthStencilSurface(&ds)) || !ds || FAILED(ds->GetDesc(&s)) ||
            s.Format!=D3DFMT_D24S8 || s.Width<width || s.Height<height || s.MultiSampleType!=D3DMULTISAMPLE_NONE)return false;
    } else if (!same(masks[i-1])) return false;
    if (second) masks[i]={x,vp.Y,vp.Width,vp.Height,write};
    return same(masks[i]) && masks[i].mask==write;
}
#endif

inline void worldDraw(IDirect3DDevice9* d,UINT count) {
    ComPtr<IDirect3DBaseTexture9> source;
    if (++blits>2 || count!=2 || !state(d,D3DRS_ALPHABLENDENABLE,FALSE) ||
        FAILED(d->GetTexture(0,&source)) || reinterpret_cast<uintptr_t>(source.Get())!=candidate.color)
        failed=true;
}

// Restore the left desktop half with one premultiplied source-over quad.
// The state block restores the game's shaders, stream 0, textures and sampler.
inline HRESULT composite(IDirect3DDevice9* d) {
    HRESULT hr=saveState(d);
    if (FAILED(hr)) return hr;
    struct Vertex { float x,y,z,w,u,v; };
    const float x=eyeWidth-.5f,y=height-.5f;
    const Vertex quad[]={{-.5f,-.5f,0,1,0,0},{x,-.5f,0,1,1,0},{-.5f,y,0,1,0,1},{x,y,0,1,1,1}};
    auto set=[&](HRESULT value) { if (FAILED(value) && SUCCEEDED(hr)) hr=value; };
    set(d->SetVertexShader(nullptr));
    set(d->SetPixelShader(nullptr));
    set(d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1));
    set(d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    set(d->SetRenderState(D3DRS_LIGHTING,FALSE));
    set(d->SetRenderState(D3DRS_FOGENABLE,FALSE));
    set(d->SetRenderState(D3DRS_ZENABLE,FALSE));
    set(d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE));
    set(d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE));
    set(d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE));
    set(d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE));
    set(d->SetRenderState(D3DRS_COLORWRITEENABLE,7));
    set(d->SetTexture(0,layer.Get()));
    set(d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1));
    set(d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE));
    set(d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1));
    set(d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE));
    set(d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0));
    set(d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    set(d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE));
    set(d->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE));
    set(d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_POINT));
    set(d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
    if (SUCCEEDED(hr)) hr=d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
    set(saved->Apply());
    return hr;
}

inline bool prepare(IDirect3DDevice9* d,IDirect3DSurface9* back) {
#ifdef EIDOLON_MENU
    (void)back;
    if (!layer && FAILED(d->CreateTexture(eyeWidth,height,1,D3DUSAGE_RENDERTARGET,sourceFormat,D3DPOOL_DEFAULT,&layer,nullptr))) return false;
    if (!surface && FAILED(layer->GetSurfaceLevel(0,&surface))) return false;
    return SUCCEEDED(d->ColorFill(surface.Get(),nullptr,0));
#else
    // The background copy is a fixture reference for checking both eyes.
    return SUCCEEDED(d->CreateRenderTarget(width,height,sourceFormat,D3DMULTISAMPLE_NONE,0,FALSE,&background,nullptr)) &&
        SUCCEEDED(d->StretchRect(back,nullptr,background.Get(),nullptr,D3DTEXF_NONE)) &&
        SUCCEEDED(d->CreateTexture(eyeWidth,height,1,D3DUSAGE_RENDERTARGET,sourceFormat,D3DPOOL_DEFAULT,&layer,nullptr)) &&
        SUCCEEDED(layer->GetSurfaceLevel(0,&surface)) &&
        SUCCEEDED(d->ColorFill(surface.Get(),nullptr,0));
#endif
}
#include "yellow.h"
inline HRESULT WINAPI indexed(IDirect3DDevice9* d,D3DPRIMITIVETYPE type,INT base,UINT min,UINT verts,UINT first,UINT n) {
    auto original=[&] { return reinterpret_cast<decltype(&indexed)>(deviceOriginal[82])(d,type,base,min,verts,first,n); };
#ifdef EIDOLON_CONTROLS
    if(rain::images)drops::inspect(d,verts,n,0,nullptr,82);
    if (d==selected && !active && candidate.seen && armed()) { targets.inspect(d); targets.census(d,n);
        if(verts==4&&n==2&&type==D3DPT_TRIANGLELIST)return yellow::apply(d,original);
        if (work::probe(82)){auto start=cycles();auto hr=original();work::api[82].add(start);return hr;} }
#endif
    if (!active || failed || d!=selected) return original();
#ifdef EIDOLON_MENU
    MeasureDraw measured;
#endif
    D3DVIEWPORT9 vp{};
    ComPtr<IDirect3DSurface9> rt,back;
    // Scaleform may populate a small cache surface in the middle of a
    // stereo batch. Its draws are neither eye, and must stay on that RT.
    if(FAILED(d->GetRenderTarget(0,&rt)) ||
       FAILED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))){ failed=true; return original(); }
    if(rt.Get()!=back.Get()){
#ifdef EIDOLON_MENU
        ++offscreen;
#endif
        return original();
    }
    const bool got=SUCCEEDED(d->GetViewport(&vp));
    const bool full=got && vp.Width==eyeWidth && vp.Height==height && !vp.Y && (!vp.X || vp.X==eyeWidth);
    const bool rightEye=vp.X>=eyeWidth;
    if (blits!=2 || composited || !got ||
        (full ? (!state(d,D3DRS_COLORWRITEENABLE,15) || !state(d,D3DRS_STENCILENABLE,FALSE)) :
#ifdef EIDOLON_MENU
           !clippedBook(d,vp,rightEye)
#else
           true
#endif
        ) ||
        !state(d,D3DRS_ALPHABLENDENABLE,TRUE) || !state(d,D3DRS_SRCBLEND,D3DBLEND_SRCALPHA) ||
        !state(d,D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA) || !state(d,D3DRS_BLENDOP,D3DBLENDOP_ADD) ||
        !state(d,D3DRS_SEPARATEALPHABLENDENABLE,FALSE) || !state(d,D3DRS_SRGBWRITEENABLE,FALSE)) {
#ifdef EIDOLON_MENU
        if(rain::itemTrial() && stateRejects<8){
            if(auto f=rain::trace(L"reject.txt")){
                fprintf(f,"ctx=%u R/L=%u/%u n=%u vp=%lu/%lu/%lu/%lu rt=%d states",unsigned(rain::screen.load()),right,left,n,vp.X,vp.Y,vp.Width,vp.Height,int(rt.Get()==back.Get()));
                for(auto k:{D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,D3DRS_DESTBLEND,D3DRS_BLENDOP,D3DRS_SEPARATEALPHABLENDENABLE,D3DRS_COLORWRITEENABLE,D3DRS_STENCILENABLE,D3DRS_SRGBWRITEENABLE}){
                    DWORD v=0;d->GetRenderState(k,&v);fprintf(f," %lu",v);
                }
                fprintf(f,"\n");fclose(f);
            }
        }
#endif
        failed=true;
        return original();
    }
    if (rightEye) {
#ifdef EIDOLON_MENU
        observeShader(d);
        if (left || right>=_countof(triangles)) failed=true;
#else
        if (left || right>=_countof(triangles) || (!right && !prepare(d,back.Get()))) failed=true;
#endif
        else {
#ifdef EIDOLON_MENU
            if(full)masks[right].w=0;
#endif
            triangles[right++]=n;
        }
        const HRESULT hr=original();
        if (FAILED(hr)) failed=true;
        return hr;
    }
#ifdef EIDOLON_MENU
    if (left>=right || (full && masks[left].w)) { failed=true; return original(); }
    if (!left) {
        redirect=matchesMenu() && canCapture();
        if (redirect && !prepare(d,back.Get())) failed=true;
        if(redirect && !failed)observeDraw(d);
    }
    // Latch the decision for this whole eye. The worker may retire a
    // transfer or the 25 ms gate may expire between two glyph draws.
    // Never start redirecting halfway through an untouched movie.
    if (!redirect || failed) {
        ++left;
        return original();
    }
#endif
    #ifdef EIDOLON_MENU
    if(left>=right || triangles[left]!=n)lastReason=2;
#endif
    if (left>=right || triangles[left]!=n || FAILED(saveState(d)) ||
        FAILED(d->SetRenderTarget(0,surface.Get()))) {
        failed=true;
        return original();
    }
    // Stock SRCALPHA RGB yields premultiplied color on transparent black.
    // Alpha needs ONE so coverage isn't squared.
    const bool ready=SUCCEEDED(d->SetViewport(&vp)) &&
        SUCCEEDED(d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,TRUE)) &&
        SUCCEEDED(d->SetRenderState(D3DRS_SRCBLENDALPHA,D3DBLEND_ONE)) &&
        SUCCEEDED(d->SetRenderState(D3DRS_DESTBLENDALPHA,D3DBLEND_INVSRCALPHA)) &&
        SUCCEEDED(d->SetRenderState(D3DRS_BLENDOPALPHA,D3DBLENDOP_ADD));
    HRESULT hr=ready ? original() : E_FAIL;
    const HRESULT restore=d->SetRenderTarget(0,back.Get());
    const HRESULT restoredState=saved->Apply();
    if (FAILED(restore) || FAILED(restoredState)) {
        failed=true;
        return FAILED(restore) ? restore : restoredState;
    }
    if (FAILED(hr)) {
        failed=true;
        return ready ? hr : original();
    }
    if (++left==right) {
        composited=SUCCEEDED(composite(d));
        if (!composited) failed=true;
    }
    return hr;
}

inline void release() {
    yellow::ps.Reset();yellow::vs.Reset();
    saved.Reset();
#ifdef EIDOLON_MENU
    closeMenu();
#endif
    active=false;
    surface.Reset();
    layer.Reset(); small.Reset(); reduced.Reset();
    background.Reset();
}
inline void finish(IDirect3DDevice9* d) {
#ifdef EIDOLON_MENU
    publish(d);
    active=false;
    if (!armed() && layer) release();
#else
    if (!active) return;
    wchar_t name[MAX_PATH];
    path(name,L"bmp");
    HRESULT hr=saveBackBuffer(d,name);
    if (SUCCEEDED(hr) && surface) hr=readback(d,surface.Get(),eyeWidth,L"layer.bmp");
    if (SUCCEEDED(hr) && background) hr=readback(d,background.Get(),width,L"world.bmp");
    path(name,L"done");
    release();
    if (auto f=_wfopen(name,L"wx")) {
        fprintf(f,"blits=%u right=%u left=%u failed=%d composite=%d readback=%lx\n",blits,right,left,failed,composited,hr);
        fclose(f);
    }
    ++index;
#endif
}
}
