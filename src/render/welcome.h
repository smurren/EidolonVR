#pragma once
namespace welcome {
inline std::atomic<HWND> created{},painted{};
inline DWORD viewportThread=0,createdAt=0;

// Called on the verified WinDrv device thread. Publish the identity once.
inline void captureViewport(HWND hwnd){
    if(created.load())return;
    viewportThread=GetCurrentThreadId();
    createdAt=GetTickCount();
    created.store(hwnd);
}

// The worker enters here once, when the launcher arms the initial title.
// No requests during preview, subsequent focus changes or gameplay.
inline void activateAtTitle(){
    static bool consumed=false;
    if(consumed)return;
    consumed=true;
    HWND w=created.load();
    DWORD pid=0;
    wchar_t name[96]{};
    RECT r{};
    const DWORD age=w?GetTickCount()-createdAt:0;
    const bool identity=w && GetWindowThreadProcessId(w,&pid)==viewportThread &&
        pid==GetCurrentProcessId() && GetClassNameW(w,name,96) && !wcscmp(name,L"LaunchUnrealUWindowsClient") &&
        GetAncestor(w,GA_ROOT)==w && !(GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_NOACTIVATE);
    const bool fitted=identity && IsWindowVisible(w) && !IsIconic(w) && GetClientRect(w,&r) &&
        r.right==1600 && r.bottom==900;
    HWND before=GetForegroundWindow();
    DWORD prior=0;
    GetWindowThreadProcessId(before,&prior);
    const char* action="invalid";
    int result=-1;
    if(fitted){
        if(before==w)action="already";
        else if(age>=12000)action="expired";
        else{
            action="attempt";
            result=SetForegroundWindow(w)!=FALSE;
        }
    }
    HWND after=GetForegroundWindow();
    DWORD foreground=0;
    GetWindowThreadProcessId(after,&foreground);
    wchar_t path[MAX_PATH]{};
    auto size=GetEnvironmentVariableW(L"EIDOLONVR_SESSION",path,MAX_PATH);
    if(!size || size>=MAX_PATH-24)return;
    wcscat(path,L"\\handoff.log");
    if(auto f=_wfopen(path,L"a")){
        fprintf(f,"title tick=%lu age=%lu viewport=%p pid=%lu identity=%d fitted=%d preview=%d before=%p priorPid=%lu action=%s api=%d after=%p pidForeground=%lu main=%d\n",
            GetTickCount(),age,w,pid,identity,fitted,painted.load()==w,before,prior,action,result,after,foreground,after==w);
        fclose(f);
    }
}
}
