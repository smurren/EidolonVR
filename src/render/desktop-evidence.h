#pragma once
#include <cstdio>
#include <cwchar>
#include "welcome.h"

namespace world {
inline wchar_t desktopEvidence[MAX_PATH]{};
inline bool calibrateDesktopTitle=false;
inline bool mirrorDesktop=false;
inline unsigned mirrorFrames=0,mirrorErrors=0;
inline std::atomic<HWND> gameWindow{};
inline std::atomic<bool> gpuPreview{}, previewClosing{};
inline DWORD lastMirror=0;
inline ComPtr<IDirect3DSurface9> preview;
inline unsigned scaledFrames=0,scaleErrors=0;
inline constexpr int previewW=1600,previewH=900;
inline bool fitted=false, fittedLaunch=false;
inline WNDPROC previousWindowProc=nullptr;
inline LRESULT CALLBACK previewWindowProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const auto previous=previousWindowProc;
    const auto result=CallWindowProcW(previous,hwnd,msg,w,l);
    if(msg==WM_WINDOWPOSCHANGING && l){
        auto p=reinterpret_cast<WINDOWPOS*>(l);
        const LONG style=GetWindowLongW(hwnd,GWL_STYLE);
        RECT desired{0,0,previewW,previewH};
        if(!(p->flags&SWP_NOSIZE) && !(style&WS_CHILD) && p->cx>previewW && p->cy>previewH &&
           AdjustWindowRectEx(&desired,style&~WS_MINIMIZE,GetMenu(hwnd)!=nullptr,GetWindowLongW(hwnd,GWL_EXSTYLE)) &&
           (p->cx>desired.right-desired.left || p->cy>desired.bottom-desired.top)){
            if(rain::itemTrial())if(auto f=rain::trace(L"sizes.txt")){
                fprintf(f,"before resize %lu %dx%d flags=%x style=%lx\n",GetTickCount(),p->cx,p->cy,p->flags,style);fclose(f);}
            p->cx=desired.right-desired.left;p->cy=desired.bottom-desired.top;
        }
    }
    // Only the initial restore is outside the two authenticated WinDrv
    // call sites. Detach on that thread once the normal client is live.
    if(msg==WM_WINDOWPOSCHANGED && !IsIconic(hwnd) &&
       GetWindowLongPtrW(hwnd,GWLP_WNDPROC)==reinterpret_cast<LONG_PTR>(previewWindowProc)){
        RECT r{};
        if(GetClientRect(hwnd,&r) && r.right>0 && r.bottom>0 && r.right<=previewW && r.bottom<=previewH){
            SetWindowLongPtrW(hwnd,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(previous));
        }
    }
    return result;
}
inline void watchStartup(HWND hwnd){
    wchar_t name[96]{};DWORD pid=0;
    if(previousWindowProc || !hwnd || GetWindowThreadProcessId(hwnd,&pid)!=GetCurrentThreadId() ||
       pid!=GetCurrentProcessId() || !GetClassNameW(hwnd,name,96) || wcscmp(name,L"LaunchUnrealUWindowsClient"))return;
    welcome::captureViewport(hwnd);
    // WinDrv created the HWND before the proxy saw its device. Its first
    // ShowWindow can restore the cached normal placement without hitting
    // the subsequent WinDrv SetWindowPos call site. Keep the HWND iconic.
    WINDOWPLACEMENT wp{};wp.length=sizeof(wp);
    RECT frame{0,0,previewW,previewH};
    auto style=GetWindowLongW(hwnd,GWL_STYLE);
    if((style&WS_MINIMIZE) && GetWindowPlacement(hwnd,&wp) &&
       AdjustWindowRectEx(&frame,style&~WS_MINIMIZE,GetMenu(hwnd)!=nullptr,GetWindowLongW(hwnd,GWL_EXSTYLE))){
        auto& n=wp.rcNormalPosition;
        const int w=n.right-n.left,h=n.bottom-n.top;
        bool bounded=false;
        if(w>frame.right-frame.left && h>frame.bottom-frame.top){
            n.right=n.left+(frame.right-frame.left);
            n.bottom=n.top+(frame.bottom-frame.top);
            wp.showCmd=SW_SHOWMINNOACTIVE;
            bounded=SetWindowPlacement(hwnd,&wp)!=0;
        }
        if(rain::itemTrial())if(auto f=rain::trace(L"sizes.txt")){
            fprintf(f,"iconic normal=%dx%d target=%ldx%ld bounded=%d iconic=%d\n",w,h,n.right-n.left,n.bottom-n.top,bounded,IsIconic(hwnd));fclose(f);}
    }
    previousWindowProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(previewWindowProc)));
}
inline void startupSnapshot(IDirect3DSurface9* image);
inline void fitPreview(HWND target) {
    RECT frame{},client{};
    if (!target || !GetWindowRect(target,&frame) || !GetClientRect(target,&client) ||
        (client.right<=previewW && client.bottom<=previewH)) return;
    SetWindowPos(target,nullptr,0,0,previewW+frame.right-frame.left-client.right,
        previewH+frame.bottom-frame.top-client.bottom,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
}
inline HRESULT lastPresent=S_FALSE;

// Windowed COPY retains the composed image across Present. Read only that
// backbuffer, on its owning thread, and release both DCs before returning.
inline bool deliverDesktop(IDirect3DDevice9* d,const RECT* src,const RECT* dst,
                           HWND target,const RGNDATA* dirty,bool active) {
    if(active && target)gameWindow=target;
    if(active && gpuPreview)return false;
    const DWORD now=GetTickCount();
    if (now-lastMirror<(active?67u:33u)) return false;
    lastMirror=now;
    if (!target || dirty || dst || !src || src->left || src->top ||
        src->right!=LONG(width) || src->bottom!=LONG(height) || !IsWindowVisible(target) || IsIconic(target)) return false;
    D3DPRESENT_PARAMETERS p{};
    RECT client{};
    if (!effectivePresentation(d,p) || !p.Windowed || p.hDeviceWindow!=target ||
        p.SwapEffect!=D3DSWAPEFFECT_COPY || !(p.Flags&D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) ||
        p.BackBufferWidth!=width || p.BackBufferHeight!=height || p.BackBufferFormat!=sourceFormat ||
        !GetClientRect(target,&client) || client.right<=0 || client.bottom<=0 || client.right>LONG(width) || client.bottom>LONG(height)) return false;
    ComPtr<IDirect3DSurface9> back;
    if (FAILED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))) { ++mirrorErrors; return true; }
    auto* image=back.Get();
    LONG w=width,h=height;
#if defined(EIDOLON_HIGH)
    // Decouple only the desktop preview. UE's packed image is left intact.
    if (!scaleErrors) {
        if (!active && !fittedLaunch && (client.right>previewW || client.bottom>previewH)) { fitPreview(target); fittedLaunch=true; }
        if (!fitted && active) { fitPreview(target); fitted=true; }
        // The intro is one 16:9 movie spanning the packed buffer, before any stereo blits.
        const RECT movie=optics::calibrated.load()?RECT{LONG(extent::inset),0,LONG(eyeWidth-extent::inset),LONG(height)}
            :RECT{LONG(2*extent::inset),0,LONG(width-2*extent::inset),LONG(height)};
        if ((preview || SUCCEEDED(d->CreateRenderTarget(previewW,previewH,sourceFormat,
                D3DMULTISAMPLE_NONE,0,TRUE,&preview,nullptr))) &&
            SUCCEEDED(d->StretchRect(back.Get(),&movie,preview.Get(),nullptr,D3DTEXF_LINEAR))) {
            image=preview.Get(); w=previewW; h=previewH; ++scaledFrames;
            if(scaledFrames==68 && rain::itemTrial() && desktopEvidence[0])startupSnapshot(image);
        } else ++scaleErrors;
    }
#endif
    HDC source=nullptr;
    if (FAILED(image->GetDC(&source))) {
        ++mirrorErrors;
        return true;
    }
    HDC clientDC=GetDC(target);
    const bool copied=clientDC && ((client.right==w && client.bottom==h) ?
        BitBlt(clientDC,0,0,w,h,source,0,0,SRCCOPY) :
        StretchBlt(clientDC,0,0,client.right,client.bottom,source,0,0,w,h,SRCCOPY));
    if (clientDC) ReleaseDC(target,clientDC);
    if (FAILED(image->ReleaseDC(source)) || !copied) ++mirrorErrors;
    else {
        ++mirrorFrames;
        // Hand off only after a complete, correctly sized pre-XR preview.
        if(!active && !scaleErrors && w==previewW && h==previewH &&
           client.right==w && client.bottom==h && target==welcome::created.load())
            welcome::painted.store(target);
    }
    return true;
}
inline unsigned desktopSample=0;
inline DWORD desktopPollAt=0;
inline bool desktopEvidenceEnabled() {
    const auto len=GetEnvironmentVariableW(L"EIDOLONVR_DESKTOP_EVIDENCE",desktopEvidence,MAX_PATH);
    if (len<3 || len>=MAX_PATH-36 || desktopEvidence[1]!=L':' || desktopEvidence[2]!=L'\\') {
        desktopEvidence[0]=0;
        return false;
    }
    return true;
}

inline HRESULT saveBackBuffer(IDirect3DDevice9* d,const wchar_t* path) {
    ComPtr<IDirect3DSurface9> back;
    D3DSURFACE_DESC desc{};
    D3DLOCKED_RECT pixels{};
    HRESULT hr=d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back);
    if (FAILED(hr)) return hr;
    if (FAILED(hr=back->GetDesc(&desc))) return hr;
    if (desc.Width!=width || desc.Height!=height || desc.Format!=sourceFormat) return E_INVALIDARG;
    if (FAILED(hr=back->LockRect(&pixels,nullptr,D3DLOCK_READONLY))) return hr;
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    auto write=[&](const void* data,DWORD bytes) {
        DWORD written=0;
        return WriteFile(file,data,bytes,&written,nullptr) && written==bytes;
    };
    const BITMAPFILEHEADER header{0x4d42,sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER)+width*height*4,
                                  0,0,sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER)};
    BITMAPINFOHEADER info{};
    info.biSize=sizeof(info);
    info.biWidth=width;
    info.biHeight=-static_cast<LONG>(height);
    info.biPlanes=1;
    info.biBitCount=32;
    bool ok=file!=INVALID_HANDLE_VALUE && write(&header,sizeof(header)) && write(&info,sizeof(info));
    for (unsigned y=0;ok && y<height;++y) {
        const auto* row=static_cast<const char*>(pixels.pBits)+y*pixels.Pitch;
        ok=write(row,width*4);
    }
    if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
    const auto unlock=back->UnlockRect();
    return ok ? unlock : E_FAIL;
}


inline void startupSnapshot(IDirect3DSurface9* image) {
    wchar_t path[MAX_PATH];std::swprintf(path,MAX_PATH,L"%ls\\intro.bmp",desktopEvidence);
    D3DLOCKED_RECT data{};
    if(FAILED(image->LockRect(&data,nullptr,D3DLOCK_READONLY)))return;
    if(auto file=_wfopen(path,L"wbx")){
        BITMAPFILEHEADER header{0x4d42,54+previewW*previewH*4,0,0,54};
        BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=previewW;info.biHeight=-previewH;info.biPlanes=1;info.biBitCount=32;
        fwrite(&header,sizeof(header),1,file);fwrite(&info,sizeof(info),1,file);
        for(int y=0;y<previewH;y++)fwrite(static_cast<const char*>(data.pBits)+data.Pitch*y,4,previewW,file);
        fclose(file);
    }
    image->UnlockRect();
}
// Sample at most twice on launcher request. This readback is diagnostic only.
inline void sampleDesktop(IDirect3DDevice9* d,const RECT* src,const RECT* dst,HWND overrideWindow,bool active) {
    if (!desktopEvidence[0] || desktopSample>=2) return;
    const DWORD now=GetTickCount();
    if (now-desktopPollAt<200) return;
    desktopPollAt=now;
    wchar_t path[MAX_PATH];
    std::swprintf(path,MAX_PATH,L"%ls\\desktop-%u.request",desktopEvidence,desktopSample);
    if (GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES) return;
    const auto sample=desktopSample++;
    std::swprintf(path,MAX_PATH,L"%ls\\desktop-%u.backbuffer.bmp",desktopEvidence,sample);
    // Keep pre-arm proof. During XR use only metadata, never a lock or BMP write.
    const auto readback=active?S_FALSE:saveBackBuffer(d,path);
    std::swprintf(path,MAX_PATH,L"%ls\\desktop-%u.swap-chain.txt",desktopEvidence,sample);
    FILE* log=_wfopen(path,L"w");
    if (!log) return;
    D3DPRESENT_PARAMETERS p{};
    D3DDEVICE_CREATION_PARAMETERS created{};
    const bool known=effectivePresentation(d,p);
    const bool creation=SUCCEEDED(d->GetCreationParameters(&created));
    const HWND target=overrideWindow ? overrideWindow : p.hDeviceWindow ? p.hDeviceWindow : created.hFocusWindow;
    const bool foreground=target && GetAncestor(target,GA_ROOT)==GetForegroundWindow();
    const auto focusRoot=GetAncestor(created.hFocusWindow,GA_ROOT);
    const auto targetRoot=GetAncestor(target,GA_ROOT);
    RECT client{};
    GetClientRect(target,&client);
    std::fprintf(log,"readback=0x%08lx swap_known=%d creation_known=%d interval=0x%08x swap=%d "
                     "windowed=%d visible=%d minimized=%d foreground=%d override=%d "
                     "focus_root_matches=%d client=%ldx%ld dst=%d\n",
        readback,known,creation,p.PresentationInterval,p.SwapEffect,p.Windowed,IsWindowVisible(target),
        IsIconic(target),foreground,overrideWindow!=nullptr,focusRoot && focusRoot==targetRoot,
        client.right-client.left,client.bottom-client.top,dst!=nullptr);
    if(active)std::fputs("active_metadata_only=1\n",log);
    if (src) std::fprintf(log,"source=%ld,%ld,%ld,%ld\n",src->left,src->top,src->right,src->bottom);
    std::fprintf(log,"prior_present=0x%08lx exact_device_window=%d mirror_frames=%u mirror_errors=%u\n",
        lastPresent,target==p.hDeviceWindow,mirrorFrames,mirrorErrors);
    std::fprintf(log,"title_projection_calibrated=%d headset_armed=%d\n",optics::calibrated.load(),
        active);
    std::fclose(log);
}
}
