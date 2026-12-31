#pragma once
#include "Automatic.h"
#include "sense-options.h"
// Built out of offline dispatch. Read only HID reports Windows already supplies.
// No device file, writes, pairing, mode switch, raw keyboard or mouse registration.
#if !defined(XR_OFFLINE)
namespace linkpad {
struct Reader {
    struct Device {
        HANDLE h=nullptr;
        DWORD vid=0,pid=0;
        PadType type=PadType::stock;
        unsigned id=0,size=0,reports=0,rejects=0;
    } cache[8]{};

    HWND window=nullptr;


    bool started=false;
    FILE* trace=nullptr;
    unsigned records=0;
    Pad last{}; DWORD lastTick=0;
    Device* resolve(HANDLE h){
        for(auto& d:cache)if(d.h==h)return &d;
        for(auto& d:cache)if(!d.h){
            RID_DEVICE_INFO info{};info.cbSize=sizeof(info);UINT n=sizeof(info);
            if(GetRawInputDeviceInfoW(h,RIDI_DEVICEINFO,&info,&n)==UINT(-1)||info.dwType!=RIM_TYPEHID)return nullptr;
            d.h=h;d.vid=info.hid.dwVendorId;d.pid=info.hid.dwProductId;
            for(auto t:{PadType::ds4,PadType::ds5})if(product(t,d.vid,d.pid))d.type=t;
            return &d;
        }
        return nullptr;
    }
    void feed(HRAWINPUT l){
        alignas(RAWINPUT) BYTE buf[4096];UINT len=sizeof(buf);
        const auto count=GetRawInputData(l,RID_INPUT,buf,&len,sizeof(RAWINPUTHEADER));
        if(count==UINT(-1)||count<sizeof(RAWINPUTHEADER)+8||count>sizeof(buf))return;
        auto* r=reinterpret_cast<RAWINPUT*>(buf);
        if(r->header.dwType!=RIM_TYPEHID||!r->header.hDevice)return;
        auto d=resolve(r->header.hDevice);
        if(!d)return;
        auto& h=r->data.hid;
        if(!h.dwSizeHid||h.dwCount>(count-sizeof(RAWINPUTHEADER)-8)/h.dwSizeHid)return;
        if(sense::requested()&&sense::right(d->vid,d->pid)){
            const DWORD timestamp=DWORD(GetMessageTime());
            d->size=h.dwSizeHid;
            for(unsigned j=0;j<h.dwCount;++j){
                auto data=h.bRawData+j*h.dwSizeHid;
                d->id=data[0];++d->reports;
                sense::reports.feed(uintptr_t(d->h),data,h.dwSizeHid,timestamp);
            }
            return;
        }
                if(d->type==PadType::stock)return;
        auto& source=d->type==PadType::ds4?ds4:ds5;
        DWORD now=GetTickCount();
        for(unsigned j=0;j<h.dwCount;++j){
            auto data=h.bRawData+j*h.dwSizeHid;
            d->id=*data;d->size=h.dwSizeHid;++d->reports;
            Pad p{};
            const auto key=uintptr_t(d->h);
            bool valid=source.feed(d->type,key,data,h.dwSizeHid,now,p);
            if(!valid)++d->rejects;

            if(trace&&records<8000&&(d->reports==1||p.wButtons!=last.wButtons||now-lastTick>=33)){
                ++records;last=p;lastTick=now;
                fprintf(trace,"%lu,%04lx,%04lx,%u,%u,%d,%u,%d,%d,%d,%d,%u,%u,",
                        now,d->vid,d->pid,d->id,d->size,int(valid),p.wButtons,
                        int(p.sThumbLX),int(p.sThumbLY),int(p.sThumbRX),int(p.sThumbRY),
                        unsigned(p.bLeftTrigger),unsigned(p.bRightTrigger));
                // Control bytes only, excluding serial, sensor and touch data.
                for(unsigned k=0;k<d->size&&k<12;++k)fprintf(trace,"%02x",unsigned(data[k]));
                fputc('\n',trace);
            }
        }
    }
    void clear(){
        sense::reports.clear();
        ds4.clear(GetTickCount());ds5.clear(GetTickCount());
    }
    void message(UINT msg,WPARAM w,LPARAM l){
        if(msg==WM_INPUT && GET_RAWINPUT_CODE_WPARAM(w)==RIM_INPUT)feed(HRAWINPUT(l));
        if(msg==WM_INPUT_DEVICE_CHANGE && w==GIDC_REMOVAL){
            sense::reports.clear(uintptr_t(l));
            ds4.remove(uintptr_t(l),GetTickCount());ds5.remove(uintptr_t(l),GetTickCount());
            for(auto& d:cache)if(d.h==HANDLE(l))d={};
        }
    }
    bool attach(HWND target){
        RAWINPUTDEVICE list[64];UINT n=64;
        auto registered=GetRegisteredRawInputDevices(list,&n,sizeof(list[0]));
        if(registered==UINT(-1)||registered>64)return false;
        for(unsigned i=0;i<registered;++i)if(list[i].usUsagePage==1 &&
            (list[i].usUsage==5 || list[i].usUsage==0))return false;
        RAWINPUTDEVICE req={1,5,RIDEV_DEVNOTIFY,target};
        if(!RegisterRawInputDevices(&req,1,sizeof(req)))return false;
        started=true;window=target;return true;
    }
    void detach(){
        clear();
        if(!started)return;
        RAWINPUTDEVICE list[64];UINT n=64;
        auto count=GetRegisteredRawInputDevices(list,&n,sizeof(list[0]));
        if(count<=64)for(unsigned i=0;i<count;++i)
            if(list[i].usUsagePage==1&&list[i].usUsage==5&&list[i].hwndTarget==window){
                RAWINPUTDEVICE req={1,5,RIDEV_REMOVE,nullptr};
                RegisterRawInputDevices(&req,1,sizeof(req));
            }
        started=false;
    }
};
#ifndef LINKPAD_PROBE
// Dedicated sleeping message thread for opt-in game mode. No device dispatch in Present.
struct Service {
    Reader reader{};
    HANDLE stop=nullptr,thread=nullptr;
    std::atomic<bool> permitted{false};
    std::atomic<unsigned> breaks{0};
    static DWORD WINAPI run(void* ptr){
        auto& self=*static_cast<Service*>(ptr);
        auto& r=self.reader;
        HWND w=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!w)return 1;
        if(!r.attach(w)){DestroyWindow(w);return 2;}
        unsigned serial=0;
        while(MsgWaitForMultipleObjectsEx(1,&self.stop,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_OBJECT_0+1){
            MSG m;
            for(int i=0;i<128&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){
                unsigned current=self.breaks.load();
                if(serial!=current){serial=current;r.clear();}
                if(m.message==WM_INPUT_DEVICE_CHANGE||self.permitted.load())r.message(m.message,m.wParam,m.lParam);
                DispatchMessageW(&m);
            }
        }
        r.detach();DestroyWindow(w);return 0;
    }
    void start(){
        auto m=mode();if(m!=PadType::ds4&&m!=PadType::ds5&&!sense::requested())return;

        stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(stop)thread=CreateThread(nullptr,0,run,this,0,nullptr);
    }
    void allow(bool b){if(permitted.exchange(b)&&!b)++breaks;}
    void finish(FILE* log){
        allow(false);
        if(thread){
            SetEvent(stop);WaitForSingleObject(thread,INFINITE);
            DWORD status=0;GetExitCodeThread(thread,&status);CloseHandle(thread);thread=nullptr;
            fprintf(log,"Sony reader status=%lu\n",status);
            if(sense::requested())fprintf(log,"sense reports valid=%u rejected=%u down=%u up=%u\n",
                sense::reports.valid,sense::reports.invalid,sense::reports.downs,sense::reports.ups);
            for(auto& d:reader.cache)if(d.reports)fprintf(log,"pad pid=%04lx report=%u size=%u count=%u invalid=%u\n",d.pid,d.id,d.size,d.reports,d.rejects);
        }
        if(stop){CloseHandle(stop);stop=nullptr;}
    }
};
inline Service service{};
#endif
}
#endif
