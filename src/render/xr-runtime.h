#pragma once
#include "xr-api.h"
#include "ViewLimits.h"
#include "direct.h"
#include "split-actions.h"
namespace trial {
using Microsoft::WRL::ComPtr;
struct Chain {
    XrSwapchain handle{};
    std::vector<XrSwapchainImageD3D12KHR> images;
    XrSwapchainSubImage region{};
    unsigned lastIndex=0;
    ID3D12Resource* writable=nullptr;bool pending=false,waited=false;
};
struct Runtime {
    DWORD started=GetTickCount();
    unsigned transitions=0;
    unsigned samples=0;
    struct Sample {DWORD at; unsigned frame,layers; bool world,panel;} history[48]{};
    void flushSamples(){
        for(unsigned i=0;i<samples;++i){
            auto s=history[i];
            char label[100]{};
            snprintf(label,sizeof(label),"frame=%u at=%lu projection=%d panel=%d",s.frame,s.at,s.world,s.panel);
            milestone(label,s.layers);
        }
        samples=0;
    }
    void milestone(const char* stage,long result=0){
        wchar_t path[MAX_PATH]{};
        auto n=GetEnvironmentVariableW(L"EIDOLONVR_SESSION",path,MAX_PATH);
        if(!n || n>MAX_PATH-20)return;
        wcscat(path,L"/runtime.log");
        if(auto f=_wfopen(path,L"a")){
            fprintf(f,"%lu ms %.120s value=%ld hex=0x%08lx state=%d frames=%u empty=%u\n",
                GetTickCount()-started,stage,result,static_cast<unsigned long>(result),int(state),ends,empty);
            fclose(f);
        }
    }
    bool bindingError(const char* stage,HRESULT result,ID3D12Device* device){
        // Capture the failing operation before close() starts releasing objects.
        const HRESULT reason=device->GetDeviceRemovedReason();
        milestone("device status",reason);
        return error(stage,result);
    }
    unsigned layersAvailable=0;
    FILE* log;
    splitpad::Driver actions{};
    splitpad::ControllerExtensions controllerExtensions{};
    unsigned recordedChanges=0;
    bool usingHands=false;
    void connectHands(){
        if(!splitpad::enabled())return;
        auto lookup=get;
        // One attached action set includes every accepted controller suggestion.
        usingHands=actions.start(lookup,instance,session,log,controllerExtensions.enabled);
        fprintf(log,"xr-actions setup=%d\n",usingHands);
    }
    void readHands(bool enabled,unsigned context=0){
        if(!usingHands)return;
        linkpad::Pad p{};
        const bool menuBlocked=menuChangeAt!=0;
        if(menuBlocked&&frame.predictedDisplayTime>=menuChangeAt)menuChangeAt=0;
        const bool live=actions.sample(enabled,p,context,!menuBlocked&&!splitpad::choice.conventionalBusy.load());
                // One bounded record for startup/rebinding, never a per-frame trace.
        if(actions.changes!=recordedChanges && recordedChanges<8){
            recordedChanges=actions.changes;
            char summary[120];
            auto shortName=[](unsigned id){
                return id<splitpad::profileCount?splitpad::profiles[id].name:"unknown";
            };
            snprintf(summary,sizeof(summary),"hands %s %s menu=%u cross=%u accepted=%x",
                     shortName(actions.leftProfile),shortName(actions.rightProfile),actions.menuSourceCount,
                     unsigned(actions.sonyRight),actions.suggested);
            milestone(summary,actions.suggested);
        }
        splitpad::choice.crossBinding.store(live && actions.sonyRight);
        splitpad::choice.frameLayout.store(live && actions.xboxLabels);
        splitpad::motionChannel.send(p,live,GetTickCount(),context);
    }
    HMODULE loader{};
    PFN_xrGetInstanceProcAddr get{};
#define DECLARE(name) PFN_xr##name name{};
    XR_GLOBALS(DECLARE)
    XR_CALLS(DECLARE)
#undef DECLARE
    XrInstance instance{};
    XrSystemId system{};
    XrSession session{};
    XrSpace space{};
    XrSessionState state=XR_SESSION_STATE_UNKNOWN;
    bool running=false,requested=false,stopped=false,failed=false;
    bool frameOpen=false;
    bool visible()const{return state==XR_SESSION_STATE_VISIBLE || state==XR_SESSION_STATE_FOCUSED;}
    XrTime logOverlapUntil=0,changeAt=0,menuChangeAt=0;
    XrPosef origin{};
    bool canBridge=false,overlap=false;
    XrFrameState frame{};
    uint32_t waits=0,begins=0,ends=0,acquires=0,releases=0,retries=0,quads=0,empty=0,discarded=0;
    uint32_t focused=0,visibleOnly=0,suppressed=0,invalid=0;
    Chain chains[3];
    struct ChainTiming {unsigned n=0,timeouts=0;double acquire=0,wait=0,maxWait=0;};
    ChainTiming chainTiming[3]{};
    static constexpr unsigned panelChain=2;
    unsigned uiGeneration=0,edge=0,edges=0;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> finished;
    UINT64 ticket=0;
    int adapter=-1;
    FILE* detail=nullptr;
    explicit Runtime(FILE* file):log(file),detail(file){
    }
    ~Runtime(){if(detail && detail!=log)fclose(detail);}
    bool error(const char* op,long result=-1){
                wchar_t path[MAX_PATH]{};
        milestone(op,result);
        auto len=GetEnvironmentVariableW(L"EIDOLONVR_ERROR",path,MAX_PATH);
        if(len && len<MAX_PATH)if(auto f=_wfopen(path,L"wx")){
            fprintf(f,"%.120s (%ld)\n",op,result);
            fclose(f);
        }
        failed=true;
        return false;
    }
    bool check(XrResult result,const char* op){return result==XR_SUCCESS || error(op,result);}
    template<class T> bool resolve(T& ptr,const char* name){
        PFN_xrVoidFunction raw{};
        if(!check(get(instance,name,&raw),name) || !raw)return error(name);
        ptr=reinterpret_cast<T>(raw);
        return true;
    }
    bool open(const wchar_t* path){
        const auto leaf=wcsrchr(path,L'\\');
        if(!leaf || wcscmp(leaf+1,L"openxr_loader.dll") ||
           GetEnvironmentVariableW(L"EIDOLONVR_XR_OFFLINE",nullptr,0) ||
           !GetEnvironmentVariableW(L"EIDOLONVR_XR_MANUAL",nullptr,0))return error("manual launch required");
        // Reject SteamVR exit/restart during the game's desktop startup.
        for(const auto name:{L"EIDOLONVR_PID_vrserver",L"EIDOLONVR_PID_vrcompositor",L"EIDOLONVR_PID_vrmonitor"}){
            wchar_t text[16]{};
            auto n=GetEnvironmentVariableW(name,text,16);
            if(!n || n>=16)return error("SteamVR prerequisite");
            auto handle=OpenProcess(SYNCHRONIZE,FALSE,wcstoul(text,nullptr,10));
            if(!handle)return error("SteamVR unavailable");
            auto status=WaitForSingleObject(handle,0);
            CloseHandle(handle);
            if(status!=WAIT_TIMEOUT)return error("SteamVR exited");
        }
        constexpr auto entry="xrGetInstanceProcAddr";
        loader=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!loader)return error("LoadLibrary",GetLastError());
        get=reinterpret_cast<PFN_xrGetInstanceProcAddr>(GetProcAddress(loader,entry));
        if(!get)return error(entry);
#define LOAD(name) if(!resolve(name,"xr" #name))return false;
        XR_GLOBALS(LOAD)
        uint32_t count=0;
        if(!check(EnumerateInstanceExtensionProperties(nullptr,0,&count,nullptr),"extension count") ||
            !count || count>4096)return error("extension count");
        std::vector<XrExtensionProperties> extensions(count);
        for(auto& e:extensions)e.type=XR_TYPE_EXTENSION_PROPERTIES;
        if(!check(EnumerateInstanceExtensionProperties(nullptr,count,&count,extensions.data()),"extensions"))return false;
        const char* names[2+splitpad::profileCount]={XR_KHR_D3D12_ENABLE_EXTENSION_NAME,XR_KHR_WIN32_CONVERT_PERFORMANCE_COUNTER_TIME_EXTENSION_NAME};
        for(unsigned i=0;i<2;++i){
            auto name=names[i];
            if(std::none_of(extensions.begin(),extensions.end(),[&](auto& e){return !strcmp(e.extensionName,name);}))
                return error(name);
        }
        XrInstanceCreateInfo info{};
        info.type=XR_TYPE_INSTANCE_CREATE_INFO;
        strcpy(info.applicationInfo.applicationName,"EidolonVR");
        info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
        info.enabledExtensionCount=splitpad::enabled()?controllerExtensions.append(extensions,names,2):2;
        info.enabledExtensionNames=names;
        auto result=CreateInstance(&info,&instance);
        if(result==XR_ERROR_EXTENSION_NOT_PRESENT && info.enabledExtensionCount>2){
            controllerExtensions.enabled=0;
            info.enabledExtensionCount=2;
            result=CreateInstance(&info,&instance);
        }
        if(!check(result,"create instance"))return false;
        XR_CALLS(LOAD)
#undef LOAD
        XrSystemGetInfo hmd{};
        hmd.type=XR_TYPE_SYSTEM_GET_INFO;
        hmd.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XrSystemProperties props{};
        props.type=XR_TYPE_SYSTEM_PROPERTIES;
        if(!check(GetSystem(instance,&hmd,&system),"system") ||
           !check(GetSystemProperties(instance,system,&props),"properties"))return false;
        XrViewConfigurationView sizes[2]{};
        for(auto& v:sizes)v.type=XR_TYPE_VIEW_CONFIGURATION_VIEW;
        XrEnvironmentBlendMode modes[16]{};
        layersAvailable=props.graphicsProperties.maxLayerCount;
        if(
            !check(EnumerateEnvironmentBlendModes(instance,system,stereo,16,&count,modes),"blend") ||
            count>16 || std::find(modes,modes+count,XR_ENVIRONMENT_BLEND_MODE_OPAQUE)==modes+count ||
            !check(EnumerateViewConfigurationViews(instance,system,stereo,2,&count,sizes),"views") ||
            count!=2)return error("stereo configuration");
        static_assert(D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION==16384);
        viewLimits::Layout layout;
        if(auto why=viewLimits::select(props.graphicsProperties,sizes,count,layout))return error(why);
        extent::configure(layout);
        char dimensions[120];
        snprintf(dimensions,sizeof(dimensions),"eyes %ux%u %ux%u packed %ux%u scene %ux%u single sample",
            layout.view[0].w,layout.view[0].h,layout.view[1].w,layout.view[1].h,
            layout.packed(),layout.rows,layout.packed(),layout.sceneRows());
        milestone(dimensions);
        return true;
    }
    bool bind(){
        uint32_t count=0;
        XrGraphicsRequirementsD3D12KHR req{};
        req.type=XR_TYPE_GRAPHICS_REQUIREMENTS_D3D12_KHR;
        if(!check(GetD3D12GraphicsRequirementsKHR(instance,system,&req),"requirements"))return false;
        auto device=world::engineDevice.Get();
        if(!device || device->GetNodeCount()!=1)return error("engine device");
        const auto luid=device->GetAdapterLuid();
        D3D12_FEATURE_DATA_FEATURE_LEVELS levels{1,&req.minFeatureLevel,{}};
        if(memcmp(&luid,&req.adapterLuid,sizeof(luid)) ||
            FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS,&levels,sizeof(levels))) ||
            levels.MaxSupportedFeatureLevel<req.minFeatureLevel)return error("adapter or feature level");
        ComPtr<IDXGIFactory1> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return error("DXGI");
        for(UINT i=0;i<32;++i){
            ComPtr<IDXGIAdapter1> item;
            DXGI_ADAPTER_DESC1 desc{};
            if(FAILED(factory->EnumAdapters1(i,&item)))break;
            if(SUCCEEDED(item->GetDesc1(&desc)) && !memcmp(&desc.AdapterLuid,&luid,sizeof(luid))){adapter=i;break;}
        }
        if(adapter<0)return error("adapter");
        D3D12_COMMAND_QUEUE_DESC desc{};
        milestone("system, adapter and views ready");
        HRESULT hrQueue=device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue));
        if(FAILED(hrQueue))return bindingError("D3D12 command queue",hrQueue,device);
        HRESULT hrFence=device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&finished));
        if(FAILED(hrFence))return bindingError("D3D12 completion fence",hrFence,device);
        milestone("binding ready");
XrGraphicsBindingD3D12KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D12_KHR,nullptr,device,queue.Get()};
        XrSessionCreateInfo create{XR_TYPE_SESSION_CREATE_INFO,&binding,0,system};
        XrReferenceSpaceCreateInfo local{XR_TYPE_REFERENCE_SPACE_CREATE_INFO,nullptr,XR_REFERENCE_SPACE_TYPE_LOCAL,identity()};
        int64_t formats[256]{};
        if(!check(CreateSession(instance,&create,&session),"session") ||
           !check(CreateReferenceSpace(session,&local,&space),"LOCAL") ||
           !check(EnumerateSwapchainFormats(session,256,&count,formats),"formats") ||
           count>256 || std::find(formats,formats+count,format)==formats+count)return error("session/format");
        return make(chains[0],extent::layout.view[0].w,extent::layout.view[0].h) && make(chains[1],extent::layout.view[1].w,extent::layout.view[1].h) &&
               make(chains[2],extent::outW(),extent::outH());
    }
    bool make(Chain& chain,uint32_t w,uint32_t h){
        XrSwapchainCreateInfo spec{XR_TYPE_SWAPCHAIN_CREATE_INFO,nullptr,0,usage,format,1,w,h,1,1,1};
        if(&chain==&chains[2])
            spec.usageFlags|=XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
        uint32_t n=0;
        if(!check(CreateSwapchain(session,&spec,&chain.handle),"swapchain") ||
           !check(EnumerateSwapchainImages(chain.handle,0,&n,nullptr),"image count") || !n || n>32)return error("images");
        chain.images.resize(n);
        for(auto& image:chain.images)image.type=XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR;
        if(!check(EnumerateSwapchainImages(chain.handle,n,&n,
             reinterpret_cast<XrSwapchainImageBaseHeader*>(chain.images.data())),"enumerate images") ||
             n!=chain.images.size())return error("image list");
        for(auto& image:chain.images){
            if(!image.texture)return error("empty image");
            const auto desc=image.texture->GetDesc();
            if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.Width!=w || desc.Height!=h || desc.SampleDesc.Count!=1 || desc.DepthOrArraySize!=1 ||
               desc.MipLevels!=1 || (desc.Format!=format && desc.Format!=DXGI_FORMAT_B8G8R8A8_TYPELESS))
                return error("image descriptor");
        }
        chain.region={chain.handle,{{0,0},{int(w),int(h)}},0};
        fprintf(log,"XR chain %ux%u images=%u format=%d samples=1\n",w,h,n,int(format));
        return true;
    }
    bool poll(){
        for(;;){
            XrEventDataBuffer data{};
            data.type=XR_TYPE_EVENT_DATA_BUFFER;
            auto result=PollEvent(instance,&data);
            if(result==XR_EVENT_UNAVAILABLE)return true;
            if(!check(result,"poll"))return false;
            if(data.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING || data.type==XR_TYPE_EVENT_DATA_EVENTS_LOST)
                return error("runtime or event loss");
            if(data.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
                auto& change=reinterpret_cast<XrEventDataReferenceSpaceChangePending&>(data);
                if(change.session==session && change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL)
                    {
                    overlap=changeAt!=0;
                    canBridge=!overlap && change.poseValid==XR_TRUE;
                    LARGE_INTEGER receipt{};QueryPerformanceCounter(&receipt);
                    fprintf(log,"local event qpc=%lld target=%lld time=%lld poseValid=%u overlap=%d\n",receipt.QuadPart,frame.predictedDisplayTime,change.changeTime,change.poseValid,overlap);
                    if(canBridge)origin=change.poseInPreviousSpace;
                    if(changeAt)logOverlapUntil=std::max({logOverlapUntil,changeAt,change.changeTime});
                    changeAt=changeAt?std::min(changeAt,change.changeTime):change.changeTime;
                }
                if(change.session==session&&usingHands){
                    menuChangeAt=std::max(menuChangeAt,change.changeTime);
                    fprintf(log,"xr-actions reference change space=%d effective_delta_ns=%lld\n",
                        int(change.referenceSpaceType),static_cast<long long>(change.changeTime-frame.predictedDisplayTime));
                    readHands(false);
                }
            }
            if(data.type==XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED&&usingHands){
                actions.dirty=true;readHands(false);
            }
            if(data.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)continue;
            auto& change=reinterpret_cast<XrEventDataSessionStateChanged&>(data);
            if(change.session!=session)return error("event session");
            if(usingHands&&change.state==XR_SESSION_STATE_FOCUSED&&state!=change.state)
                actions.dirty=true;
            state=change.state; if(transitions++<16)milestone("session state");
            if(usingHands&&state!=XR_SESSION_STATE_FOCUSED)readHands(false);
            fprintf(log,"XR state=%d\n",int(state));
            if(state==XR_SESSION_STATE_READY && !running){
                XrSessionBeginInfo info{XR_TYPE_SESSION_BEGIN_INFO,nullptr,stereo};
                if(!check(BeginSession(session,&info),"begin session"))return false;
                running=true;
            }else if(state==XR_SESSION_STATE_STOPPING){
                if(!running || !check(EndSession(session),"end session"))return error("unexpected stop");
                running=false;
                stopped=true;
                return true;
            }else if(state==XR_SESSION_STATE_EXITING || state==XR_SESSION_STATE_LOSS_PENDING)
                return error("session exit or loss");
        }
    }
    bool begin(){
        const auto previous=frame.predictedDisplayTime;
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO,nullptr};
        XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO,nullptr};
        frame.type=XR_TYPE_FRAME_STATE;
        if(!check(WaitFrame(session,&wait,&frame),"wait frame"))return false;
        ++waits;
        auto result=BeginFrame(session,&beginInfo);
        if(result==XR_FRAME_DISCARDED)++discarded;
        else if(!check(result,"begin frame"))return false;
        ++begins;
        frameOpen=true;
        if(frame.predictedDisplayPeriod<=0 || frame.predictedDisplayTime<=previous)return error("prediction order");
        if(!frame.shouldRender)++suppressed;
        if(state==XR_SESSION_STATE_VISIBLE)++visibleOnly;
        if(state==XR_SESSION_STATE_FOCUSED)++focused;
        return true;
    }
    unsigned panelWrite=0,panelSerial=0,panelSource=0,lastWrite=0,lastQuad=0,steps=0;
    struct Step {unsigned frame,write,serial,source,index,visible,which;};
    inline static Step stepsData[4096];
    bool end(const XrCompositionLayerProjection* projection,const XrCompositionLayerQuad* quad,const XrCompositionLayerQuad* hud=nullptr,const XrCompositionLayerQuad* icons=nullptr){
        const XrCompositionLayerBaseHeader* layers[4]{};
        XrFrameEndInfo info{};
        info.type=XR_TYPE_FRAME_END_INFO;
        info.displayTime=frame.predictedDisplayTime;
        info.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        if(projection)layers[info.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(projection);
        if(quad)layers[info.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(quad);
        if(hud)layers[info.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(hud);
        if(icons)layers[info.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(icons);
        if(info.layerCount)info.layers=layers;
        frameOpen=false; // An unsuccessful xrEndFrame must never be retried.
        if(!check(EndFrame(session,&info),"end frame"))return false;
        ++ends;
        if(ends<=360 && samples<_countof(history) && (ends<=4 || !samples ||
            history[samples-1].layers!=info.layerCount || history[samples-1].world!=bool(projection) ||
            history[samples-1].panel!=bool(quad) || GetTickCount()-started-history[samples-1].at>60))
            history[samples++]={GetTickCount()-started,ends,info.layerCount,bool(projection),bool(quad)};
        if(lastWrite!=panelWrite || lastQuad!=unsigned(quad!=nullptr)){
            lastWrite=panelWrite;lastQuad=quad!=nullptr;
            if(steps<_countof(stepsData))stepsData[steps]={waits,panelWrite,panelSerial,panelSource,chains[panelChain].lastIndex,lastQuad,panelChain};
            ++steps;
        }
        if(quad)++quads;
        if(!info.layerCount)++empty;
        return true;
    }
    bool acquire(Chain& chain){
        XrSwapchainImageAcquireInfo info{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO,nullptr};
        if(chain.pending)return error("acquire already owned");
        uint32_t index=0;
        const auto id=&chain-chains;
        LARGE_INTEGER start{},acquired{},waited{};
        QueryPerformanceCounter(&start);
        if(!check(AcquireSwapchainImage(chain.handle,&info,&index),"acquire"))return false;
        ++acquires;
        chain.pending=true;
        QueryPerformanceCounter(&acquired);
        XrSwapchainImageWaitInfo limit{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,5000000};
        for(int attempt=0;attempt<20;++attempt){
            auto status=WaitSwapchainImage(chain.handle,&limit);
            if(status==XR_TIMEOUT_EXPIRED){++retries;++chainTiming[id].timeouts;continue;}
            if(!check(status,"wait image"))return false;
            chain.waited=true;
            if(index>=chain.images.size())return error("invalid acquisition");
            chain.lastIndex=index;
            chain.writable=chain.images[index].texture;
            {
                QueryPerformanceCounter(&waited);
                LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
                auto& t=chainTiming[id];const double us=1000000./hz.QuadPart;
                ++t.n;t.acquire+=(acquired.QuadPart-start.QuadPart)*us;
                const double elapsed=(waited.QuadPart-acquired.QuadPart)*us;t.wait+=elapsed;t.maxWait=std::max(t.maxWait,elapsed);
            }
            return true;
        }
        return error("image wait timeout");
    }
    bool release(Chain& chain){
        if(!chain.waited)return true;
        chain.writable=nullptr;
        XrSwapchainImageReleaseInfo info{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO,nullptr};
        if(!check(ReleaseSwapchainImage(chain.handle,&info),"release"))return false;
        ++releases;chain.pending=chain.waited=false;
        return true;
    }
    bool request(){
        if(requested)return true;
        requested=check(RequestExitSession(session),"request exit");
        return requested;
    }
    void close(){
        if(frameOpen)end(nullptr,nullptr);
        fprintf(log,"ledger count=%u capacity=4096\n",steps);
        for(unsigned i=0;i<steps && i<_countof(stepsData);++i){
            auto s=stepsData[i];
            fprintf(detail,"layer %u %u %u %u %u %u %u\n",s.frame,s.write,s.serial,s.source,s.index,s.visible,s.which);
        }
        if(running && !failed && request()){
            const auto start=GetTickCount();
            while(running && GetTickCount()-start<3000){
                if(!poll() || !running)break;
                if(!begin() || !end(nullptr,nullptr))break;
            }
        }
        if(queue && finished && (FAILED(queue->Signal(finished.Get(),++ticket)) ||
           !direct::drain(finished.Get(),ticket)))error("GPU drain");
        for(auto& chain:chains)if(chain.pending){
            if(!chain.waited){
                const XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,5000000};
                if(WaitSwapchainImage(chain.handle,&wait)==XR_SUCCESS){chain.waited=true;release(chain);}
            }else release(chain);
        }
        for(auto& chain:chains)if(chain.handle)check(DestroySwapchain(chain.handle),"destroy chain");
        for(unsigned i=0;i<3;++i){
            const auto& t=chainTiming[i];
            if(t.n)fprintf(log,"direct chain timing %u n=%u acquire_us=%.3f wait_us=%.3f max_wait_us=%.3f timeouts=%u\n",
                i,t.n,t.acquire/t.n,t.wait/t.n,t.maxWait,t.timeouts);
        }
        if(space)check(DestroySpace(space),"destroy space");
        if(session)check(DestroySession(session),"destroy session");
        if(actions.set)actions.stop();
        if(instance && DestroyInstance)check(DestroyInstance(instance),"destroy instance");
        if(loader){FreeLibrary(loader);loader=nullptr;}
        flushSamples();
        milestone("runtime closed",failed);
        if(!focused && visibleOnly)fputs("XR remained VISIBLE without input focus\n",log);
        fprintf(log,"XR wait=%u begin=%u end=%u empty=%u suppressed=%u discarded=%u acquire=%u release=%u retries=%u quad=%u visible_only=%u focused=%u invalid=%u stopped=%d\n",
            waits,begins,ends,empty,suppressed,discarded,acquires,releases,retries,quads,visibleOnly,focused,invalid,stopped);
        if(failed || !stopped || !waits || waits!=begins || begins!=ends || acquires!=releases)error("incomplete lifecycle");
        else fputs("shutdown OpenXR client\n",log);
    }
};
}
