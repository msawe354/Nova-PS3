#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <iostream>
#include <array>
using Microsoft::WRL::ComPtr;
#define TRY(call) if(FAILED(call)) { std::cerr << #call << " failed\n"; return 1; }

int main() {
    ComPtr<ID3DBlob> shader, errors;
    HRESULT hr=D3DCompileFromFile(L"unswizzle.hlsl",nullptr,nullptr,"main","cs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS,0,&shader,&errors);
    if(errors) std::cerr<<static_cast<char*>(errors->GetBufferPointer());
    TRY(hr);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device,nullptr,&ctx));
    ComPtr<ID3D11ComputeShader> kernel;
    TRY(device->CreateComputeShader(shader->GetBufferPointer(),shader->GetBufferSize(),nullptr,&kernel));
    std::array<UINT,8> texels{};
    for(UINT i=0;i<8;i++) texels[i]=0x332200ff+(i<<8);
    UINT shape[]={4,2,0,0};
    ComPtr<ID3D11Buffer> src,dst,params,readback;
    D3D11_BUFFER_DESC desc{32,D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0,0};
    D3D11_SUBRESOURCE_DATA input{texels.data(),0,0};
    TRY(device->CreateBuffer(&desc,&input,&src));
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    TRY(device->CreateBuffer(&desc,nullptr,&dst));
    desc.BindFlags=0;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(device->CreateBuffer(&desc,nullptr,&readback));
    desc={16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    input.pSysMem=shape;
    TRY(device->CreateBuffer(&desc,&input,&params));
    D3D11_SHADER_RESOURCE_VIEW_DESC r{};
    r.Format=DXGI_FORMAT_R32_UINT;
    r.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
    r.Buffer.NumElements=8;
    ComPtr<ID3D11ShaderResourceView> srv;
    TRY(device->CreateShaderResourceView(src.Get(),&r,&srv));
    D3D11_UNORDERED_ACCESS_VIEW_DESC w{};
    w.Format=DXGI_FORMAT_R32_UINT;
    w.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    w.Buffer.NumElements=8;
    ComPtr<ID3D11UnorderedAccessView> uav;
    TRY(device->CreateUnorderedAccessView(dst.Get(),&w,&uav));
    ctx->CSSetShader(kernel.Get(),nullptr,0);
    ctx->CSSetConstantBuffers(0,1,params.GetAddressOf());
    ctx->CSSetShaderResources(0,1,srv.GetAddressOf());
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch(1,1,1);
    ctx->CopyResource(readback.Get(),dst.Get());
    D3D11_MAPPED_SUBRESOURCE data{};
    TRY(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
    const UINT expected[]={0,1,4,5,2,3,6,7};
    bool ok=true;
    for(int i=0;i<8;i++)
        ok &= static_cast<UINT*>(data.pData)[i]==0xff332200+expected[i];
    ctx->Unmap(readback.Get(),0);
    return ok?0:2;
}
