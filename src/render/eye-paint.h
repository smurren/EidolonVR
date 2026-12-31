#pragma once
// Included by xr-copy after xr-runtime. All accesses to these resources are
// serialized on the existing OpenXR binding queue.
namespace trial {
struct PaintPlan {
    XrCompositionLayerQuad parts[3]{};
    unsigned count=0,write=0,generation=0;
    bool bowEdges=false;
    void add(const XrCompositionLayerQuad* q){if(q && count<3)parts[count++]=*q;}
    bool same(const PaintPlan& old)const{
        if(count!=old.count || bowEdges!=old.bowEdges)return false;
        if(!count)return true;
        if(write!=old.write || generation!=old.generation)return false;
        for(unsigned i=0;i<count;++i){
            const auto& a=parts[i];const auto& b=old.parts[i];
            if(memcmp(&a.pose,&b.pose,sizeof(a.pose)) || memcmp(&a.size,&b.size,sizeof(a.size)) ||
               memcmp(&a.subImage.imageRect,&b.subImage.imageRect,sizeof(XrRect2Di)))return false;
        }
        return true;
    }
};
struct EyePaint {
    static constexpr D3D12_RESOURCE_STATES shaderRead=static_cast<D3D12_RESOURCE_STATES>(
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    static constexpr char program[]=R"(
Texture2D<float4> art:register(t0);
Texture2D<uint> coverage:register(t1);
RWTexture2D<uint> outputCoverage:register(u0);
SamplerState smoothArt:register(s0);
cbuffer Geometry:register(b0){float4 corners[4];float4 rect;uint bowEdges;}
groupshared uint nonempty;
[numthreads(8,8,1)]
void scan(uint3 tile:SV_GroupID,uint3 lane:SV_GroupThreadID,uint id:SV_GroupIndex){
    if(id==0)nonempty=0;
    GroupMemoryBarrierWithGroupSync();
    // Include a one-pixel filter halo around each complete tile.
    bool hit=false;
    for(uint y=lane.y;y<34;y+=8)for(uint x=lane.x;x<34;x+=8){
        int2 p=clamp(int2(tile.xy*32+uint2(x,y))-1,int2(0,0),int2(2559,1439));
        hit = hit || art.Load(int3(p,0)).a>0;
    }
    if(hit)InterlockedOr(nonempty,1);
    GroupMemoryBarrierWithGroupSync();
    if(id==0)outputCoverage[tile.xy]=nonempty;
}
struct V{float4 p:SV_Position;float2 uv:TEXCOORD0;};
V vs(uint id:SV_VertexID,uint instance:SV_InstanceID){
    V v;
    uint columns=(uint)rect.z/32;
    uint2 tile=uint2(instance%columns,instance/columns);
    uint2 pixel=tile*32+uint2(id&1,id>>1)*32;
    float2 t=pixel/rect.zw;
    // The artwork ends mid-limb. Use existing tile rows to carry those
    // edges outside the field without enlarging the grip and aiming area.
    if(bowEdges){
        float dy=float(pixel.y)-720;
        float edge=max(abs(dy)-592,0)/128;
        t.y=.5+(dy*.00125+sign(dy)*.78*edge*edge)/3.36;
    }
    v.p=lerp(lerp(corners[0],corners[1],t.x),lerp(corners[2],corners[3],t.x),t.y);
    v.uv=(rect.xy+pixel)/float2(2560,1440);
    if(coverage.Load(int3(uint2(rect.xy)/32+tile,0))==0)v.p=float4(0,0,0,1);
    return v;
}
float4 ps(V v):SV_Target{
    float2 uv=clamp(v.uv,(rect.xy+.5)/float2(2560,1440),(rect.xy+rect.zw-.5)/float2(2560,1440));
    float4 c=art.Sample(smoothArt,uv);
    clip(c.a-.000001);
    return c;
}
)";
    ComPtr<ID3D12Resource> atlas,tiles;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipe,scan;
    ComPtr<ID3D12DescriptorHeap> views,rtv;
    unsigned writes=0,draws=0,parts=0;
    UINT64 bytes=0;
    bool setup(Runtime& xr){
        if(pipe)return true;
        auto d=world::engineDevice.Get();
        if(!d)return xr.error("eye paint device");
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC ds{};ds.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        ds.Width=2560;ds.Height=1440;ds.DepthOrArraySize=ds.MipLevels=ds.SampleDesc.Count=1;
        ds.Format=DXGI_FORMAT_B8G8R8A8_TYPELESS;
        bytes=d->GetResourceAllocationInfo(0,1,&ds).SizeInBytes;
        if(FAILED(d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&ds,shaderRead,nullptr,IID_PPV_ARGS(&atlas))))
            return xr.error("eye paint atlas");
        ds.Width=80;ds.Height=45;ds.Format=DXGI_FORMAT_R32_UINT;ds.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        bytes+=d->GetResourceAllocationInfo(0,1,&ds).SizeInBytes;
        if(FAILED(d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&ds,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&tiles))))
            return xr.error("eye paint coverage");
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        if(FAILED(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views))))return xr.error("eye paint views");
        heap={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        if(FAILED(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&rtv))))return xr.error("eye paint targets");
        auto cpu=views->GetCPUDescriptorHandleForHeapStart();
        const auto step=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};srv.Format=format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
        d->CreateShaderResourceView(atlas.Get(),&srv,cpu);cpu.ptr+=step;
        srv.Format=DXGI_FORMAT_R32_UINT;d->CreateShaderResourceView(tiles.Get(),&srv,cpu);cpu.ptr+=step;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};uav.Format=DXGI_FORMAT_R32_UINT;uav.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        d->CreateUnorderedAccessView(tiles.Get(),nullptr,&uav,cpu);
        D3D12_DESCRIPTOR_RANGE ranges[2]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,0}};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].DescriptorTable={1,&ranges[0]};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[1].Constants={0,0,21};
        params[2].DescriptorTable={1,&ranges[1]};
        D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;sampler.MaxAnisotropy=1;
        D3D12_ROOT_SIGNATURE_DESC desc{3,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> signature,vs,ps,cs;
        auto compile=[&](const char* entry,const char* profile,ID3DBlob** out){
            ComPtr<ID3DBlob> errors;
            const auto hr=D3DCompile(program,sizeof(program)-1,"eye-paint",nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,out,&errors);
            if(errors)fprintf(xr.log,"%s\n",static_cast<const char*>(errors->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr)) ||
           FAILED(d->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root))) ||
           !compile("vs","vs_5_0",&vs) || !compile("ps","ps_5_0",&ps) || !compile("scan","cs_5_0",&cs))
            return xr.error("eye paint shaders");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
        state.pRootSignature=root.Get();state.VS={vs->GetBufferPointer(),vs->GetBufferSize()};state.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        auto& blend=state.BlendState.RenderTarget[0];blend.BlendEnable=TRUE;
        blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        state.SampleMask=UINT_MAX;state.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        state.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;state.RasterizerState.DepthClipEnable=TRUE;
        state.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;state.SampleDesc.Count=1;state.NumRenderTargets=1;state.RTVFormats[0]=format;
        D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};compute.pRootSignature=root.Get();compute.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
        if(FAILED(d->CreateGraphicsPipelineState(&state,IID_PPV_ARGS(&pipe))) ||
           FAILED(d->CreateComputePipelineState(&compute,IID_PPV_ARGS(&scan))))return xr.error("eye paint pipeline");
        fprintf(xr.log,"eye paint allocation bytes=%llu tile=32\n",bytes);
        return true;
    }
    void upload(ID3D12GraphicsCommandList* cmd,ID3D12Resource* input){
        direct::barrier(cmd,atlas.Get(),shaderRead,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(atlas.Get(),input);
        direct::barrier(cmd,atlas.Get(),D3D12_RESOURCE_STATE_COPY_DEST,shaderRead);
        direct::barrier(cmd,tiles.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        auto handle=views->GetGPUDescriptorHandleForHeapStart(),uav=handle;
        uav.ptr+=2*world::engineDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        cmd->SetDescriptorHeaps(1,views.GetAddressOf());cmd->SetPipelineState(scan.Get());cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0,handle);cmd->SetComputeRootDescriptorTable(2,uav);cmd->Dispatch(80,45,1);
        direct::barrier(cmd,tiles.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ++writes;
    }
    static XrVector3f rotate(const XrQuaternionf& q,XrVector3f p){
        const XrVector3f v{2*(q.y*p.z-q.z*p.y),2*(q.z*p.x-q.x*p.z),2*(q.x*p.y-q.y*p.x)};
        return {p.x+q.w*v.x+q.y*v.z-q.z*v.y,p.y+q.w*v.y+q.z*v.x-q.x*v.z,p.z+q.w*v.z+q.x*v.y-q.y*v.x};
    }
    bool draw(Runtime& xr,ID3D12GraphicsCommandList* cmd,const PaintPlan& plan,const XrCompositionLayerProjectionView* eyes){
        if(!plan.count)return true;
        if(!writes || !eyes)return xr.error("eye paint source");
        auto d=world::engineDevice.Get();
        auto handle=rtv->GetCPUDescriptorHandleForHeapStart();
        cmd->SetDescriptorHeaps(1,views.GetAddressOf());cmd->SetPipelineState(pipe.Get());
        cmd->SetGraphicsRootSignature(root.Get());cmd->SetGraphicsRootDescriptorTable(0,views->GetGPUDescriptorHandleForHeapStart());
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        for(unsigned i=0;i<2;++i){
            const auto region=extent::layout.view[i];
            const D3D12_VIEWPORT vp{0,0,float(region.w),float(region.h),0,1};
            const D3D12_RECT scissor{0,0,LONG(region.w),LONG(region.h)};
            cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&scissor);
            const auto& eye=eyes[i];const auto q=eye.pose.orientation;
            const XrQuaternionf inverse{-q.x,-q.y,-q.z,q.w};
            const float l=tanf(eye.fov.angleLeft),r=tanf(eye.fov.angleRight),u=tanf(eye.fov.angleUp),b=tanf(eye.fov.angleDown);
            D3D12_RENDER_TARGET_VIEW_DESC view{};view.Format=format;view.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
            d->CreateRenderTargetView(xr.chains[i].writable,&view,handle);cmd->OMSetRenderTargets(1,&handle,FALSE,nullptr);
            for(unsigned j=0;j<plan.count;++j){
                const auto& p=plan.parts[j];const auto rect=p.subImage.imageRect;
                const int x=rect.offset.x,y=rect.offset.y,w=rect.extent.width,h=rect.extent.height;
                if(x<0 || y<0 || w<=0 || h<=0 || x+w>2560 || y+h>1440 || ((x|y|w|h)&31))
                    return xr.error("eye paint nonaligned crop");
                const auto n=rotate(p.pose.orientation,{0,0,1});
                if(n.x*(eye.pose.position.x-p.pose.position.x)+n.y*(eye.pose.position.y-p.pose.position.y)+
                   n.z*(eye.pose.position.z-p.pose.position.z)<=0)continue;
                float data[20]{};
                for(unsigned k=0;k<4;++k){
                    const auto local=rotate(p.pose.orientation,{(k&1?.5f:-.5f)*p.size.width,(k&2?-.5f:.5f)*p.size.height,0});
                    const auto v=rotate(inverse,{local.x+p.pose.position.x-eye.pose.position.x,local.y+p.pose.position.y-eye.pose.position.y,local.z+p.pose.position.z-eye.pose.position.z});
                    data[4*k]=(2*v.x+(r+l)*v.z)/(r-l);data[4*k+1]=(2*v.y+(u+b)*v.z)/(u-b);
                    data[4*k+2]=-v.z-.01f;data[4*k+3]=-v.z;
                }
                data[16]=float(x);data[17]=float(y);data[18]=float(w);data[19]=float(h);
                cmd->SetGraphicsRoot32BitConstant(1,plan.bowEdges && j==0,20);
                cmd->SetGraphicsRoot32BitConstants(1,20,data,0);cmd->DrawInstanced(4,(w/32)*(h/32),0,0);
                ++parts;
            }
            handle.ptr+=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        }
        ++draws;return true;
    }
};
}
