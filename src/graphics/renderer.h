#pragma once
#include "scene.h"
#include <cstring>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

inline bool checked(HRESULT result, const char* operation) {
    if (SUCCEEDED(result)) return true;
    std::printf("%s failed HRESULT=0x%08lx\n", operation, static_cast<unsigned long>(result));
    return false;
}

struct Renderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> textures[2];
    ComPtr<ID3D11RenderTargetView> targets[2];
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> camera;

    bool compile(const char* entry, const char* profile, ID3DBlob** code) {
        ComPtr<ID3DBlob> errors;
        const auto hr = D3DCompile(shader, sizeof(shader)-1, "stereo", nullptr, nullptr, entry, profile,
                                   D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, &errors);
        if (errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
        return checked(hr, entry);
    }

    bool create(IDXGIAdapter* adapter, UINT width, UINT height) {
        const auto driver = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP;
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (!checked(D3D11CreateDevice(adapter,driver,nullptr,0,&level,1,D3D11_SDK_VERSION,
                                       &device,nullptr,&context),"D3D11CreateDevice")) return false;
        ComPtr<ID3DBlob> vs, ps;
        if (!compile("vs","vs_5_0",&vs) || !compile("ps","ps_5_0",&ps) ||
            !checked(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex),"VS") ||
            !checked(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixel),"PS"))
            return false;
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Rays);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cb.Usage = D3D11_USAGE_DYNAMIC;
        cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (!checked(device->CreateBuffer(&cb,nullptr,&camera),"camera buffer")) return false;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = desc.ArraySize = desc.MipLevels = 1;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        for (int i=0; i<2; ++i) {
            if (!checked(device->CreateTexture2D(&desc,nullptr,&textures[i]),"eye texture") ||
                !checked(device->CreateRenderTargetView(textures[i].Get(),nullptr,&targets[i]),"eye RTV"))
                return false;
        }
        const D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
        context->RSSetViewports(1,&viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(),nullptr,0);
        context->PSSetShader(pixel.Get(),nullptr,0);
        context->VSSetConstantBuffers(0,1,camera.GetAddressOf());
        context->PSSetConstantBuffers(0,1,camera.GetAddressOf());
        return true;
    }

    bool createOnAdapter(UINT index, UINT width, UINT height) {
        ComPtr<IDXGIFactory1> factory;
        ComPtr<IDXGIAdapter1> adapter;
        // The legacy preview expects DXGI 1.1 or later before D3D11 device creation.
        return checked(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1") &&
               checked(factory->EnumAdapters1(index, &adapter), "EnumAdapters1") &&
               create(adapter.Get(), width, height);
    }

    bool render(const Anchor& anchor, const vr::Transform& head, const Eye (&eyes)[2]) {
        for (int i=0; i<2; ++i) {
            const Rays rays = view(anchor,head,eyes[i],i);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (!checked(context->Map(camera.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped),"camera update"))
                return false;
            std::memcpy(mapped.pData,&rays,sizeof(rays));
            context->Unmap(camera.Get(),0);
            context->OMSetRenderTargets(1,targets[i].GetAddressOf(),nullptr);
            context->Draw(3,0);
        }
        context->OMSetRenderTargets(0,nullptr,nullptr);
        return true;
    }
};
