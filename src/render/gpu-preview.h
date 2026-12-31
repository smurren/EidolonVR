#pragma once
// The worker owns the private eye textures, overlay images and this optional
// windowed swap chain. No shared world slot survives for desktop presentation.
namespace world {
struct GpuPreview {
    HWND window=nullptr;
    bool disabled=GetEnvironmentVariableW(L"EIDOLONVR_LEGACY_PREVIEW",nullptr,0)>0;
    DWORD last=0;
    unsigned shown=0,skips=0,withUI=0;
    HRESULT failure=S_OK;
    Timing elapsed;
    Cost cpu;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11ShaderResourceView> eye, panel[2];

    HRESULT create(Renderer& out,ui::MenuOverlay& menu,HWND hwnd) {
        auto dev=out.device.Get();
        ComPtr<IDXGIDevice> dx;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory> factory;
        HRESULT hr=dev->QueryInterface(IID_PPV_ARGS(&dx));
        if(SUCCEEDED(hr))hr=dx->GetAdapter(&adapter);
        if(SUCCEEDED(hr))hr=adapter->GetParent(IID_PPV_ARGS(&factory));
        if(FAILED(hr))return hr;
        DXGI_SWAP_CHAIN_DESC swap{};
        swap.BufferCount=1;swap.SampleDesc.Count=1;
        swap.BufferDesc.Width=previewW;swap.BufferDesc.Height=previewH;
        swap.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        swap.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swap.OutputWindow=hwnd;swap.Windowed=TRUE;
        swap.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        if(FAILED(hr=factory->CreateSwapChain(dev,&swap,&chain)))return hr;
        // Do not allow this secondary chain to handle window commands.
        if(FAILED(hr=factory->MakeWindowAssociation(hwnd,DXGI_MWA_NO_WINDOW_CHANGES)))return hr;
        ComPtr<ID3D11Texture2D> buffer;
        if(FAILED(hr=chain->GetBuffer(0,IID_PPV_ARGS(&buffer))) ||
           FAILED(hr=dev->CreateRenderTargetView(buffer.Get(),nullptr,&target)) ||
           FAILED(hr=dev->CreateShaderResourceView(out.textures[0].Get(),nullptr,&eye)))return hr;
        for(unsigned i=0;i<2;++i)
            if(FAILED(hr=dev->CreateShaderResourceView(menu.images[i].texture.Get(),nullptr,&panel[i])))return hr;
        D3D11_SAMPLER_DESC s{};
        s.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        s.ComparisonFunc=D3D11_COMPARISON_NEVER;s.MaxAnisotropy=1;
        if(FAILED(hr=dev->CreateSamplerState(&s,&sampler)))return hr;

        // Equal horizontal and vertical screen pixels per unit tangent.
        // Keep the entire stock movie in its own 16:9 space.
        const auto p=optics::plan.target[0];
        if(!(p.fx>0 && p.fy>0))return E_INVALIDARG;
        const float sy=p.fy*previewH/(p.fx*previewW), scale=sy>1.f?1.f/sy:1.f;
        char program[1024];
        const auto len=snprintf(program,sizeof(program),R"(
            Texture2D source:register(t0); Texture2D movie:register(t1);
            SamplerState linearSampler:register(s0);
            float4 main(float4 pixel:SV_Position):SV_Target {
                float2 uv=pixel.xy/float2(%d,%d);
                float3 color=source.SampleLevel(linearSampler,0.5+(uv-0.5)*float2(%.8f,%.8f),0).rgb;
                float4 ui=movie.SampleLevel(linearSampler,uv,0);
                return float4(ui.rgb+(1-ui.a)*color,1);
            })",previewW,previewH,scale,sy*scale);
        if(len<1 || size_t(len)>=sizeof(program))return E_FAIL;
        ComPtr<ID3DBlob> code;
        if(FAILED(hr=D3DCompile(program,len,"preview",nullptr,nullptr,"main","ps_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,nullptr)))return hr;
        window=hwnd;
        return dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps);
    }
    // Only the silent item test samples the owned, unobscured client area.
    // Log aggregate contrast in the title logo and stock book regions.
    unsigned measured=0;
    void verifyWindow() {
        unsigned mode=rain::screen.load();
        if((measured&(1u<<mode)) || !window || GetForegroundWindow()!=window)return;
        RECT r{}; POINT p{};
        if(!GetClientRect(window,&r)||!ClientToScreen(window,&p)||r.right!=previewW||r.bottom!=previewH)return;
        auto dc=GetDC(window);
        if(!dc)return;
        unsigned bright=0,dark=0,valid=0,nonblack=0;
        unsigned low=255,high=0;
        for(int y=0;y<10;y++)for(int x=0;x<36;x++){
            POINT q=mode==rain::startMenu?POINT{12+10*x,775+y*9}:POINT{600+11*x,300+23*y};
            if(WindowFromPoint(POINT{p.x+q.x,p.y+q.y})!=window)continue;
            auto v=GetPixel(dc,q.x,q.y); if(v==CLR_INVALID)continue;
            bright+=GetRValue(v)>215 && GetGValue(v)>205;
            dark+=GetRValue(v)<100 && GetGValue(v)<100;
            nonblack+=v!=0;
            unsigned value=GetGValue(v);
            if(value<low)low=value;
            if(value>high)high=value;
            ++valid;
        }
        ReleaseDC(window,dc);
        if(valid){
            measured|=1u<<mode;
            if(auto f=rain::trace(L"client.txt")){
                fprintf(f,"mode=%u shown=%u valid=%u bright=%u dark=%u lit=%u range=%u-%u\n",mode,shown,valid,bright,dark,nonblack,low,high);
                fclose(f);
            }
        }
    }
    void display(Renderer& out,ui::MenuOverlay& menu,double ms){
        const auto now=GetTickCount();
        if(disabled || now-last<67)return;
        auto hwnd=gameWindow.load();
        if(!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd))return;
        last=now;
        if(rain::itemTrial() && shown>10 && (shown%7)==1)verifyWindow();
        if(!window) {
            failure=create(out,menu,hwnd);
            if(FAILED(failure)){disabled=true;return;}
        }
        if(window!=hwnd){gpuPreview=false;disabled=true;return;}
        const auto start=tracking::tick();
        const auto c=cycles();
        auto ctx=out.context.Get();
        const bool use=menu.visible && menu.current && menu.anchor==menu.transfer.generation.load();
        ID3D11ShaderResourceView* srv[]={eye.Get(),use?panel[menu.current-menu.images].Get():nullptr};
        const D3D11_VIEWPORT small{0,0,previewW,previewH,0,1}, full{0,0,float(eyeWidth),float(height),0,1};
        ctx->RSSetViewports(1,&small);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetShaderResources(0,2,srv);
        ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        ctx->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ID3D11ShaderResourceView* none[2]{};
        ctx->PSSetShaderResources(0,2,none);
        ctx->RSSetViewports(1,&full);
        auto hr=chain->Present(0,DXGI_PRESENT_DO_NOT_WAIT);
        if(hr==S_OK){gpuPreview=true;++shown;withUI+=use;}
        else if(hr==DXGI_ERROR_WAS_STILL_DRAWING || hr==DXGI_STATUS_OCCLUDED)++skips;
        else {failure=hr;disabled=true;gpuPreview=false;}
        cpu.add(c);
        elapsed.add((tracking::tick()-start)*ms);
    }
};
}
