#pragma once
#include "interop.h"
namespace direct {
using namespace stereo9;
using namespace world;
constexpr auto ps=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
inline void barrier(ID3D12GraphicsCommandList* cmd,ID3D12Resource* item,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
    D3D12_RESOURCE_BARRIER b{};
    b.Transition.pResource=item;
    b.Transition.StateBefore=before;
    b.Transition.StateAfter=after;
    cmd->ResourceBarrier(1,&b);
}
inline bool done(ID3D12Fence* f,UINT64 n) {
    if (!n) return true;
    const auto value=f->GetCompletedValue();
    return value!=UINT64_MAX && value>=n;
}
inline bool drain(ID3D12Fence* f,UINT64 n) {
    if(done(f,n))return true;
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!event)return false;
    bool ok=SUCCEEDED(f->SetEventOnCompletion(n,event)) &&
            WaitForSingleObject(event,4000)==WAIT_OBJECT_0 && done(f,n);
    CloseHandle(event);
    return ok;
}
// Two private shader-readable eyes per source slot. A worker-owned DIRECT
// queue, distinct from the D3D9On12 render and interop copy queues.
// The offline consumer enqueues all reads before returning to this caller.
struct Pair {
    ComPtr<ID3D12CommandQueue> q;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Resource> eye[2];
    ComPtr<ID3D12Fence> retired;
    ComPtr<ID3D12QueryHeap> stamps;
    ComPtr<ID3D12Resource> times;
    UINT64 id=0,hz=0;
    unsigned samples=0;
    double gpu=0;
    bool create(Slot& s,ComPtr<ID3D12CommandQueue>& consumer) {
        auto dev=s.gpu.Get();
        D3D12_COMMAND_QUEUE_DESC desc{};
        if(!consumer && FAILED(dev->CreateCommandQueue(&desc,IID_PPV_ARGS(&consumer))))return false;
        q=consumer;
        const auto d=s.image->GetDesc();
        if (d.Width!=width || d.Height!=height || d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM ||
            d.MipLevels!=1 || d.SampleDesc.Count!=1 || d.DepthOrArraySize!=1 || dev->GetNodeCount()!=1)return false;
        if (FAILED(dev->CreateCommandAllocator(desc.Type,IID_PPV_ARGS(&alloc))) ||
            FAILED(dev->CreateCommandList(0,desc.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd))) ||
            FAILED(cmd->Close()) || FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&retired))))return false;
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        auto e=d; e.Flags=D3D12_RESOURCE_FLAG_NONE;e.Width=eyeWidth;
        for(auto& tex:eye)if(FAILED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&e,ps,nullptr,IID_PPV_ARGS(&tex))))return false;
        D3D12_QUERY_HEAP_DESC stamp{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};
        D3D12_RESOURCE_DESC buf{};
        buf.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; buf.Width=16;
        buf.Height=buf.DepthOrArraySize=buf.MipLevels=buf.SampleDesc.Count=1;
        buf.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        heap.Type=D3D12_HEAP_TYPE_READBACK;
        return SUCCEEDED(dev->CreateQueryHeap(&stamp,IID_PPV_ARGS(&stamps))) &&
            SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buf,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&times))) &&
            SUCCEEDED(q->GetTimestampFrequency(&hz)) && hz;
    }
    bool free() const { return done(retired.Get(),id); }
    bool finish() const { return drain(retired.Get(),id); }
    bool extract(Slot& s,ComPtr<ID3D12CommandQueue>& consumer) {
        if(!free() || !s.value || !done(s.fence.Get(),s.value))return false;
        if(!q && !create(s,consumer))return false;
        if(id && id%8==0) {
            void* p=nullptr; D3D12_RANGE read{0,16},none{0,0};
            if(FAILED(times->Map(0,&read,&p)))return false;
            UINT64 t[2];memcpy(t,p,sizeof(t)); times->Unmap(0,&none);
            if(t[1]<t[0])return false;
            ++samples; gpu+=(t[1]-t[0])*1000./hz;
        }
        if(FAILED(alloc->Reset()) || FAILED(cmd->Reset(alloc.Get(),nullptr)))return false;
        if(FAILED(q->Wait(s.fence.Get(),s.value)))return false;
        if((id+1)%8==0)cmd->EndQuery(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
        barrier(cmd.Get(),s.image.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        for(unsigned i=0;i<2;i++){
            barrier(cmd.Get(),eye[i].Get(),ps,D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION src{},dst{};
            src.pResource=s.image.Get();dst.pResource=eye[i].Get();
            D3D12_BOX region{i*eyeWidth,0,0,(i+1)*eyeWidth,height,1};
            cmd->CopyTextureRegion(&dst,0,0,0,&src,&region);
            barrier(cmd.Get(),eye[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,ps);
        }
        barrier(cmd.Get(),s.image.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        if((id+1)%8==0){
            cmd->EndQuery(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
            cmd->ResolveQueryData(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,times.Get(),0);
        }
        if(FAILED(cmd->Close()))return false;
        ID3D12CommandList* batch[]={cmd.Get()};
        q->ExecuteCommandLists(1,batch);
        ++id;
        return true;
    }
    bool mark() {return SUCCEEDED(q->Signal(retired.Get(),id));}
};
}
