#include "../render/dimensions.h"
#pragma once
#include "renderer.h"
#include <d3d9.h>
#include <dxgi1_2.h>

namespace stereo9 {
inline const UINT &width=extent::packed, &height=extent::rows, &eyeWidth=extent::eye;
constexpr DWORD creationFlags = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
constexpr D3DFORMAT sourceFormat = D3DFMT_A8R8G8B8;

struct Window {
    HWND handle = CreateWindowExW(0, L"STATIC", L"EidolonVR transfer", WS_POPUP,
                                  0, 0, 64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ~Window() { if (handle) DestroyWindow(handle); }
};

struct Producer {
    Window window;
    ComPtr<IDirect3D9Ex> ex;
    ComPtr<IDirect3DDevice9Ex> device;
    ComPtr<IDirect3DTexture9> source;
    ComPtr<IDirect3DSurface9> surface, backBuffer;
    ComPtr<IDirect3DPixelShader9> scene;
    UINT ordinal = 0;

    D3DPRESENT_PARAMETERS parameters() const {
        D3DPRESENT_PARAMETERS p{};
        p.Windowed = TRUE;
        p.hDeviceWindow = window.handle;
        p.SwapEffect = D3DSWAPEFFECT_DISCARD;
        p.BackBufferWidth = p.BackBufferHeight = 64;
        p.BackBufferFormat = D3DFMT_UNKNOWN;
        p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        return p;
    }

    bool create(ID3D11Device* consumer) {
        if (!window.handle) {
            std::printf("Hidden D3D9 window failed, Win32=%lu\n",GetLastError());
            return false;
        }
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc{};
        if (!checked(consumer->QueryInterface(IID_PPV_ARGS(&dxgi)), "DXGI device") ||
            !checked(dxgi->GetAdapter(&adapter), "DXGI adapter") ||
            !checked(adapter->GetDesc(&desc), "DXGI description") ||
            !checked(Direct3DCreate9Ex(D3D_SDK_VERSION, &ex), "D3D9Ex enumeration")) return false;
        for (ordinal = 0; ordinal < ex->GetAdapterCount(); ++ordinal) {
            LUID luid{};
            if (SUCCEEDED(ex->GetAdapterLUID(ordinal, &luid)) &&
                luid.LowPart == desc.AdapterLuid.LowPart && luid.HighPart == desc.AdapterLuid.HighPart) break;
        }
        if (ordinal == ex->GetAdapterCount()) {
            std::puts("No D3D9Ex adapter matches the D3D11 LUID");
            return false;
        }
        std::printf("D3D9Ex HAL ordinal=%u, matching DXGI LUID, GPU=%04x:%04x\n",
                    ordinal, desc.VendorId, desc.DeviceId);
        auto p = parameters();
        if (!checked(ex->CreateDeviceEx(ordinal,D3DDEVTYPE_HAL,window.handle,creationFlags,
                     &p,nullptr,&device),"CreateDeviceEx") ||
            !checked(device->GetRenderTarget(0,&backBuffer),"back buffer") ||
            !checked(device->CreateTexture(width,height,1,D3DUSAGE_RENDERTARGET,sourceFormat,
                     D3DPOOL_DEFAULT,&source,nullptr), "private A8R8G8B8 source") ||
            !checked(source->GetSurfaceLevel(0,&surface), "private level zero")) return false;

        D3DCAPS9 caps{};
        if (!checked(device->GetDeviceCaps(&caps), "D3D9 caps") ||
            !(caps.DevCaps2 & D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES)) {
            std::puts("StretchRect from texture surfaces unavailable");
            return false;
        }
        const D3D_SHADER_MACRO defines[] = {{"SCENE_D3D9","1"},{nullptr,nullptr}};
        ComPtr<ID3DBlob> code, errors;
        const auto hr = D3DCompile(shader,sizeof(shader)-1,"stereo9",defines,nullptr,"ps9","ps_3_0",
                                   D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if (errors) std::puts(static_cast<const char*>(errors->GetBufferPointer()));
        return checked(hr,"D3D9 scene compile") &&
               checked(device->CreatePixelShader(static_cast<DWORD*>(code->GetBufferPointer()),&scene),"PS 3.0") &&
               checked(device->SetPixelShader(scene.Get()),"bind PS 3.0") &&
               checked(device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1),"screen vertex format") &&
               checked(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE),"disable culling") &&
               checked(device->SetRenderState(D3DRS_ZENABLE,FALSE),"disable depth");
    }

    bool draw(const Anchor& anchor, const vr::Transform& head, const Eye (&eyes)[2]) {
        MSG message{};
        while (PeekMessageW(&message,window.handle,0,0,PM_REMOVE)) DispatchMessageW(&message);
        if (!checked(device->SetRenderTarget(0,surface.Get()),"bind private stereo target") ||
            !checked(device->BeginScene(),"BeginScene")) return false;
        bool ok = true;
        for (int eye=0; eye<2 && ok; ++eye) {
            // D3D9 pixel centers are integer coordinates. Interpolate NDC across each half.
            const float x = eye*eyeWidth-.5f, right = x+eyeWidth, bottom = height-.5f;
            struct Vertex { float x,y,z,w,u,v; };
            const Vertex quad[] = {{x,-.5f,0,1,-1,1}, {right,-.5f,0,1,1,1},
                                   {x,bottom,0,1,-1,-1}, {right,bottom,0,1,1,-1}};
            const Rays rays = view(anchor,head,eyes[eye],eye);
            ok = checked(device->SetPixelShaderConstantF(0,reinterpret_cast<const float*>(&rays),4),"eye rays") &&
                 checked(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)),"draw stereo half");
        }
        const bool ended = checked(device->EndScene(),"EndScene");
        return checked(device->SetRenderTarget(0,backBuffer.Get()),"restore back buffer") && ended && ok;
    }
};

// A single handoff slot. The D3D9 producer owns the legacy shared handle via
// the texture lifetime. D3D11 reads it only between the two completion events.
struct Bridge {
    ComPtr<IDirect3DTexture9> shared;
    ComPtr<IDirect3DSurface9> surface;
    ComPtr<ID3D11Texture2D> reader;
    ComPtr<ID3D11ShaderResourceView> input;
    ComPtr<IDirect3DQuery9> written;
    ComPtr<ID3D11Query> copied;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> split[2];
    bool reading = false;
    ComPtr<IDXGIDevice2> signalDevice;
    HANDLE complete=nullptr;
    unsigned sleeps=0;
    struct SplitClock {
        ComPtr<ID3D11Query> begin,end,freq;
        bool pending=false,disabled=false;
        unsigned count=0,seen=0,rejected=0;
        double samples[1024]{};
        void start(ID3D11DeviceContext* ctx,ID3D11Device* dev) {
            if(disabled || count>=_countof(samples) || seen++%16) return;
            if(!freq){
                D3D11_QUERY_DESC d{D3D11_QUERY_TIMESTAMP,0};
                if(FAILED(dev->CreateQuery(&d,&begin))||FAILED(dev->CreateQuery(&d,&end))){disabled=true;return;}
                d.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
                if(FAILED(dev->CreateQuery(&d,&freq))){disabled=true;return;}
            }
            ctx->Begin(freq.Get()); ctx->End(begin.Get()); pending=true;
        }
        void finish(ID3D11DeviceContext* ctx) {
            if(pending){ctx->End(end.Get());ctx->End(freq.Get());}
        }
        void observe(ID3D11DeviceContext* ctx) {
            if(!pending) return;
            pending=false;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};
            UINT64 a=0,b=0;
            constexpr UINT f=D3D11_ASYNC_GETDATA_DONOTFLUSH;
            if(ctx->GetData(freq.Get(),&d,sizeof(d),f)==S_OK && d.Frequency && !d.Disjoint &&
               ctx->GetData(begin.Get(),&a,sizeof(a),f)==S_OK && ctx->GetData(end.Get(),&b,sizeof(b),f)==S_OK &&
               b>a) samples[count++]=1000.*double(b-a)/d.Frequency;
            else ++rejected;
        }
    } gpuTime;
    Bridge()=default;
    Bridge(const Bridge&)=delete;
    Bridge& operator=(const Bridge&)=delete;
    ~Bridge() { if (complete) CloseHandle(complete); }

    bool create(Producer& producer, Renderer& target, D3DFORMAT format = sourceFormat) {
        HANDLE handle = nullptr;
        if (!checked(producer.device->CreateTexture(width,height,1,D3DUSAGE_RENDERTARGET,format,
                     D3DPOOL_DEFAULT,&shared,&handle), "shared CreateTexture") || !handle ||
            !checked(shared->GetSurfaceLevel(0,&surface), "shared level zero") ||
            !checked(target.device->OpenSharedResource(handle,IID_PPV_ARGS(&reader)), "OpenSharedResource"))
            return false;
        D3D11_TEXTURE2D_DESC d{};
        reader->GetDesc(&d);
        std::printf("D3D9 format=%u -> DXGI format=%u bind=0x%x misc=0x%x %ux%u\n",
                    format,d.Format,d.BindFlags,d.MiscFlags,d.Width,d.Height);
        constexpr UINT binds = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        const auto expected = format == sourceFormat ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT;
        if (d.Format != expected || d.Width != width || d.Height != height || d.MipLevels != 1 ||
            d.ArraySize != 1 || d.SampleDesc.Count != 1 || d.Usage != D3D11_USAGE_DEFAULT ||
            d.CPUAccessFlags || (d.BindFlags & binds) != binds) {
            std::puts("Unexpected shared texture descriptor");
            return false;
        }
        return checked(producer.device->CreateQuery(D3DQUERYTYPE_EVENT,&written), "D3D9 event") &&
               prepareSplit(target);
    }

    bool prepareSplit(Renderer& target) {
        if (!GetEnvironmentVariableW(L"EIDOLONVR_FIXTURE_POLL",nullptr,0) &&
            SUCCEEDED(target.device.As(&signalDevice))) complete=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        const D3D11_QUERY_DESC event{D3D11_QUERY_EVENT,0};
        if (!checked(target.device->CreateQuery(&event,&copied), "D3D11 event") ||
            !checked(target.device->CreateShaderResourceView(reader.Get(),nullptr,&input),"stereo SRV")) return false;
        // Typed loads return logical RGBA, including for a BGRA8 backing store.
        constexpr char code[] = R"(
            Texture2D<float4> stereo : register(t0);
            float4 vs(uint id : SV_VertexID) : SV_Position {
                return float4(id==1 ? 3 : -1, id==2 ? -3 : 1, 0, 1);
            }
            float4 left(float4 p : SV_Position) : SV_Target { return stereo.Load(int3(p.xy,0)); }
            float4 right(float4 p : SV_Position) : SV_Target { uint w,h; stereo.GetDimensions(w,h); return stereo.Load(int3(p.xy,0)+int3(w/2,0,0)); }
        )";
        auto compile = [&](const char* entry, const char* profile, ID3DBlob** output) {
            ComPtr<ID3DBlob> errors;
            HRESULT hr = D3DCompile(code,sizeof(code)-1,"split",nullptr,nullptr,entry,profile,0,0,output,&errors);
            if (errors) std::puts(static_cast<const char*>(errors->GetBufferPointer()));
            return checked(hr,entry);
        };
        ComPtr<ID3DBlob> vs;
        if (!compile("vs","vs_5_0",&vs) ||
            !checked(target.device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex),"split VS"))
            return false;
        for (int eye=0; eye<2; ++eye) {
            ComPtr<ID3DBlob> ps;
            if (!compile(eye ? "right" : "left","ps_5_0",&ps) ||
                !checked(target.device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&split[eye]),"split PS"))
                return false;
        }
        return true;
    }

    // Only this standalone probe waits for a single slot. An engine hook
    // should poll once and defer the pair if a slot is still busy.
    template<class Poll>
    bool wait(Poll poll, const char* operation) {
        const auto deadline = GetTickCount64()+1000;
        for (;;) {
            const HRESULT hr = poll();
            if (hr == S_OK) return true;
            if (hr != S_FALSE) return checked(hr,operation);
            if (GetTickCount64() >= deadline) {
                std::printf("%s timed out\n",operation);
                return false;
            }
            SwitchToThread();
        }
    }

    bool retire(ID3D11DeviceContext* context) {
        if (!reading) return true;
        // Sleep only on the consumer. The event is a wakeup, not permission
        // to reuse a slot. Keep the original completion query authoritative.
        if (complete && context->GetData(copied.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_FALSE) {
            if (FAILED(signalDevice->EnqueueSetEvent(complete)) ||
                WaitForSingleObject(complete,1000)!=WAIT_OBJECT_0) return false;
            ++sleeps;
        }
        if (!wait([&] { return context->GetData(copied.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH); },
                  "D3D11 read completion")) return false;
        gpuTime.observe(context);
        reading = false;
        return true;
    }

    bool capture(Producer& producer, Renderer& target) {
        return retire(target.context.Get()) &&
               checked(producer.device->StretchRect(producer.surface.Get(),nullptr,surface.Get(),nullptr,
                       D3DTEXF_NONE),"stereo StretchRect") &&
               checked(written->Issue(D3DISSUE_END),"D3D9 event issue");
    }

    bool extract(Renderer& target) {
        DWORD flags = D3DGETDATA_FLUSH;
        if (!wait([&] {
            const auto result = written->GetData(nullptr,0,flags);
            flags = 0;
            return result;
        }, "D3D9 write completion")) return false;

        return splitEyes(target);
    }

    bool splitEyes(Renderer& target,bool flush=true) {
        auto* context = target.context.Get();
        gpuTime.start(context,target.device.Get());
        context->VSSetShader(vertex.Get(),nullptr,0);
        context->PSSetShaderResources(0,1,input.GetAddressOf());
        for (int eye=0; eye<2; ++eye) {
            context->PSSetShader(split[eye].Get(),nullptr,0);
            context->OMSetRenderTargets(1,target.targets[eye].GetAddressOf(),nullptr);
            context->Draw(3,0);
        }
        ID3D11ShaderResourceView* none = nullptr;
        context->PSSetShaderResources(0,1,&none);
        context->OMSetRenderTargets(0,nullptr,nullptr);
        gpuTime.finish(context);
        context->End(copied.Get());
        if (flush) context->Flush();
        reading = true;
        return true;
    }
};

struct TransferRenderer : Renderer {
    Producer producer;
    Bridge bridge;

    bool createOnAdapter(UINT index, UINT outputWidth, UINT outputHeight) {
        return outputWidth == eyeWidth && outputHeight == height &&
               Renderer::createOnAdapter(index,outputWidth,outputHeight) &&
               producer.create(device.Get()) && bridge.create(producer,*this);
    }
    bool render(const Anchor& anchor, const vr::Transform& head, const Eye (&eyes)[2]) {
        return producer.draw(anchor,head,eyes) && bridge.capture(producer,*this) && bridge.extract(*this);
    }
};
} // namespace stereo9
