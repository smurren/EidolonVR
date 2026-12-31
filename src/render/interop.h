#pragma once
#include "../graphics/transfer.h"
#include <d3d11_1.h>
#include <d3d12.h>
#include <utility>

namespace world {
// x86 declarations for the Windows d3d9on12.h ABI missing in this MinGW SDK.
struct Override { BOOL enable; IUnknown* device; IUnknown* queues[2]; UINT count, mask; };
static_assert(sizeof(Override)==24);
struct On12 : IUnknown {
    virtual HRESULT WINAPI GetD3D12Device(REFIID,void**) = 0;
    virtual HRESULT WINAPI UnwrapUnderlyingResource(IDirect3DResource9*,ID3D12CommandQueue*,REFIID,void**) = 0;
    virtual HRESULT WINAPI ReturnUnderlyingResource(IDirect3DResource9*,UINT,UINT64*,ID3D12Fence**) = 0;
};
constexpr GUID interopId{0xe7fda234,0xb589,0x4049,{0x94,0x0d,0x88,0x78,0x97,0x75,0x31,0xc8}};
inline IDirect3D9* factory(HMODULE system9, UINT sdk) {
    using Create = IDirect3D9* (WINAPI*)(UINT,Override*,UINT);
    auto create = reinterpret_cast<Create>(GetProcAddress(system9,"Direct3DCreate9On12"));
    Override args{};
    args.enable = TRUE;
    return create ? create(sdk,&args,1) : nullptr;
}
using namespace stereo9;

// Independent resources per slot, submitted to one direct queue in capture order.
struct Slot {
    ComPtr<ID3D12Device> gpu;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12Resource> image, source;
    ComPtr<ID3D12QueryHeap> copyStamps;
    ComPtr<ID3D12Resource> stampResults;
    UINT64 timestampHz=0;
    UINT64 value = 0;
    HRESULT error = S_OK;
    bool ok(HRESULT hr,const char* name) {
        if (FAILED(hr)) error = hr;
        return checked(hr,name);
    }

    bool create(On12* on,const Slot* sharedQueue=nullptr,UINT textureWidth=width,UINT h=height) {
        D3D12_COMMAND_QUEUE_DESC q{};
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = textureWidth;
        desc.Height = h;
        desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (sharedQueue) {
            gpu=sharedQueue->gpu;
            queue=sharedQueue->queue;
        } else if (!ok(on->GetD3D12Device(IID_PPV_ARGS(&gpu)),"D3D12 device") ||
                   !ok(gpu->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"direct queue")) return false;
        const bool created=
               ok(gpu->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)),"allocator") &&
               ok(gpu->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"copy commands") &&
               ok(list->Close(),"empty list") &&
               ok(gpu->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"completion fence") &&
               ok(gpu->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,D3D12_RESOURCE_STATE_COMMON,
                  nullptr,IID_PPV_ARGS(&image)),"shared BGRA8");
        if (created) {
            D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};
            D3D12_RESOURCE_DESC buffer{};
            buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            buffer.Width=2*sizeof(UINT64);
            buffer.Height=buffer.DepthOrArraySize=buffer.MipLevels=buffer.SampleDesc.Count=1;
            buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            heap.Type=D3D12_HEAP_TYPE_READBACK;
            if (SUCCEEDED(gpu->CreateQueryHeap(&query,IID_PPV_ARGS(&copyStamps))) &&
                SUCCEEDED(gpu->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
                    D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&stampResults))))
                queue->GetTimestampFrequency(&timestampHz);
        }
        return created;
    }

    bool sampleCopy() const { return timestampHz && value && value%32==0; }
    double copyGpuMs() {
        if (!sampleCopy()) return -1.;
        void* data=nullptr;
        const D3D12_RANGE read{0,2*sizeof(UINT64)}, none{0,0};
        if (FAILED(stampResults->Map(0,&read,&data))) return -1.;
        UINT64 stamps[2];
        std::memcpy(stamps,data,sizeof(stamps));
        stampResults->Unmap(0,&none);
        return stamps[1]>=stamps[0]?1000.*(stamps[1]-stamps[0])/timestampHz:-1.;
    }

    bool openReader(Renderer& target,ComPtr<ID3D11Texture2D>& reader,UINT textureWidth,UINT h=height) {
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D11Device1> consumer;
        DXGI_ADAPTER_DESC info{};
        if (!checked(target.device.As(&dxgi),"DXGI") ||
            !checked(dxgi->GetAdapter(&adapter),"DXGI adapter") ||
            !checked(adapter->GetDesc(&info),"adapter description") ||
            !checked(target.device.As(&consumer),"D3D11.1")) return false;
        const auto id=gpu->GetAdapterLuid();
        if (id.HighPart!=info.AdapterLuid.HighPart || id.LowPart!=info.AdapterLuid.LowPart ||
            info.VendorId==0x1414) return false;
        std::printf("Matched DXGI LUID, GPU %04x:%04x\n",info.VendorId,info.DeviceId);
        HANDLE nt{};
        if (!checked(gpu->CreateSharedHandle(image.Get(),nullptr,GENERIC_ALL,nullptr,&nt),"NT handle")) return false;
        HRESULT hr=consumer->OpenSharedResource1(nt,IID_PPV_ARGS(&reader));
        CloseHandle(nt);
        if (!checked(hr,"D3D11 OpenSharedResource1")) return false;
        D3D11_TEXTURE2D_DESC desc{};
        reader->GetDesc(&desc);
        return desc.Width==textureWidth && desc.Height==h && desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM &&
               desc.MipLevels==1 && desc.ArraySize==1 && desc.SampleDesc.Count==1 &&
               (desc.BindFlags&D3D11_BIND_SHADER_RESOURCE);
    }
    bool open(Renderer& target,Bridge& split) {
        return openReader(target,split.reader,width) && split.prepareSplit(target);
    }

    bool capture(On12* on,IDirect3DTexture9* texture,UINT textureWidth=0,UINT h=height) {
        const bool scene=!textureWidth;
        if(scene)textureWidth=width;
        if (!ok(allocator->Reset(),"allocator reset") ||
            !ok(list->Reset(allocator.Get(),nullptr),"list reset") ||
            !ok(on->UnwrapUnderlyingResource(texture,queue.Get(),IID_PPV_ARGS(&source)),"unwrap")) return false;
        const auto d=source->GetDesc();
        bool valid=d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Width==textureWidth && d.Height==(scene?extent::sceneRows:h) &&
            d.DepthOrArraySize==1 && d.MipLevels==1 && d.SampleDesc.Count==1 &&
            (d.Format==DXGI_FORMAT_B8G8R8A8_UNORM || d.Format==DXGI_FORMAT_B8G8R8A8_TYPELESS);
        if (!value) std::printf("Unwrapped %llux%u DXGI format %u\n",d.Width,d.Height,d.Format);
        if (valid) {
            const bool stamp=timestampHz && (value+1)%32==0;
            if (stamp) list->EndQuery(copyStamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
            D3D12_RESOURCE_BARRIER b[2]{};
            b[0].Transition.pResource=source.Get();
            b[0].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
            b[1].Transition.pResource=image.Get();
            b[1].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
            list->ResourceBarrier(2,b);
            if (d.Height==h) list->CopyResource(image.Get(),source.Get());
            else {
                D3D12_TEXTURE_COPY_LOCATION dst{},src{};
                dst.pResource=image.Get(); src.pResource=source.Get();
                dst.Type=src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                const D3D12_BOX validRows{0,0,0,textureWidth,h,1};
                list->CopyTextureRegion(&dst,0,0,0,&src,&validRows);
            }
            for (auto& barrier:b) std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
            list->ResourceBarrier(2,b);
            if (stamp) {
                list->EndQuery(copyStamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
                list->ResolveQueryData(copyStamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,stampResults.Get(),0);
            }
        } else error=E_INVALIDARG;
        bool signaled=false;
        if (ok(list->Close(),"list close") && valid) {
            ID3D12CommandList* commands[]={list.Get()};
            queue->ExecuteCommandLists(1,commands);
            signaled=ok(queue->Signal(fence.Get(),++value),"queue signal");
        }
        // No D3D9 work while checked out. Return even on a descriptor mismatch.
        return ok(on->ReturnUnderlyingResource(texture,signaled?1:0,signaled?&value:nullptr,
                  signaled?fence.GetAddressOf():nullptr),"return source") && signaled;
    }
    bool consume(Renderer& target,Bridge& split) {
        if (fence->GetCompletedValue()!=value) return false;
        source.Reset();
        return split.splitEyes(target) && split.retire(target.context.Get());
    }
};
}
