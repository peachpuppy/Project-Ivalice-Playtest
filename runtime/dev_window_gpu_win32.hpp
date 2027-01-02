#pragma once
/* Optional Direct3D 11 presentation for the Windows viewer (v0.4.3, "2x display fix").
 *
 * The GDI path enlarges every picture on the CPU (EnlargedPixels: exact copies, blending only
 * where a window pixel straddles two game pixels) and sends a full-window bitmap to Windows.
 * This presenter records the same drawing steps as small rectangles, uploads only the unscaled
 * source pictures, and lets the graphics card do the enlargement with the same integer rules:
 *   mode 0 "crisp"   = EnlargedPixels / blend_rgb, bit for bit (horizontal pass, rounded, then vertical)
 *   mode 1 "keyed"   = 1:1 copy of pixels that carry the 0x01000000 marker (queue sprites); a top byte of
 *                      2..254 is an opacity: such a pixel is blended over the canvas (fading figures)
 *   mode 2 "fill"    = solid colour (FillRect)
 *   mode 3 "resample"= linear copy of the previous canvas (only while a held picture is resized)
 *   mode 4 "nearest" = GDI COLORONCOLOR enlargement (pixel centre sampling, measured against GDI)
 * Text and the rare shrinking case are still drawn by GDI into small bitmaps (see the caller).
 *
 * Windows-only and header-only: Direct3D, DXGI and the shader compiler are loaded at run time
 * (LoadLibrary), so the build needs no new libraries and a PC without them keeps the GDI path.
 * Nothing here is visible to the portable runtime or the SDL/Linux viewer. */
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace viewer_gpu {

template<class T> inline void release(T*& p){if(p){p->Release();p=nullptr;}}

enum Mode : uint32_t {crisp=0,keyed=1,fill_mode=2,resample=3,nearest=4};

// Marker for drawn pixels of a keyed (transparent-background) image.
constexpr uint32_t key_marker=0x01000000u;

inline const char* shader_source(){
    return R"HLSL(
Texture2D<uint> atlas : register(t0);
Texture2D<float4> previous : register(t1);
SamplerState linear_sampler : register(s0);
struct VIn { float2 pos:POSITION; int4 dst:DST; int4 src:SRC; uint4 mode:MODE; };
struct VOut { float4 pos:SV_Position; nointerpolation int4 dst:DST; nointerpolation int4 src:SRC; nointerpolation uint4 mode:MODE; };
VOut vs_main(VIn v){VOut o;o.pos=float4(v.pos,0,1);o.dst=v.dst;o.src=v.src;o.mode=v.mode;return o;}
// blend_rgb in dev_window_win32.cpp: the empty byte between red and blue holds the carries.
uint blend(uint a,uint b,uint w){
    uint o=256u-w;
    uint rb=(((a&0xff00ffu)*o+(b&0xff00ffu)*w+0x800080u)>>8)&0xff00ffu;
    uint g=(((a&0xff00u)*o+(b&0xff00u)*w+0x8000u)>>8)&0xff00u;
    return rb|g;
}
// pixel_coverage in dev_window_win32.cpp.
uint first_of(uint i,uint s,uint t){return (i*s)/t;}
uint weight_of(uint i,uint s,uint t){
    uint begin=i*s;uint first=begin/t;uint end=begin+s;uint edge=(first+1u)*t;
    uint overlap=end>edge?end-edge:0u;
    return (overlap*256u+s/2u)/s;
}
static uint through; // 0 solid ... 255 not there (crisp and fill only)
float4 seen(float4 c){c.a=float(255u-through)/255.0;return c;}
float4 rgb(uint c){return float4(float((c>>16)&255u),float((c>>8)&255u),float(c&255u),255.0)/255.0;}
uint texel(int4 src,uint x,uint y){return atlas.Load(int3(src.x+int(x),src.y+int(y),0));}
float4 ps_main(VOut v):SV_Target{
    uint mode=v.mode.x;
    through=v.mode.z;
    if(mode==2u)return seen(rgb(v.mode.y));
    uint ix=uint(int(v.pos.x)-v.dst.x),iy=uint(int(v.pos.y)-v.dst.y);
    uint sw=uint(v.src.z),sh=uint(v.src.w),dw=uint(v.dst.z),dh=uint(v.dst.w);
    if(mode==3u){
        float2 uv=(float2(v.src.xy)+(float2(ix,iy)+0.5)*float2(sw,sh)/float2(dw,dh))/float2(v.mode.zw);
        return float4(previous.SampleLevel(linear_sampler,uv,0).rgb,1.0);
    }
    if(mode==1u){uint t=texel(v.src,ix,iy);uint a=t>>24;if(a==0u)discard;float4 c=rgb(t);if(a>1u)c.a=float(a)/255.0;return c;}
    if(mode==4u)return rgb(texel(v.src,((2u*ix+1u)*sw)/(2u*dw),((2u*iy+1u)*sh)/(2u*dh)));
    uint fx=first_of(ix,sw,dw),wx=weight_of(ix,sw,dw);
    uint fy=first_of(iy,sh,dh),wy=weight_of(iy,sh,dh);
    uint a=texel(v.src,fx,fy);
    uint top=wx!=0u?blend(a,texel(v.src,fx+1u,fy),wx):a;
    if(wy==0u)return seen(rgb(top));
    uint b=texel(v.src,fx,fy+1u);
    uint bottom=wx!=0u?blend(b,texel(v.src,fx+1u,fy+1u),wx):b;
    return seen(rgb(blend(top,bottom,wy)));
}
)HLSL";
}

struct Vertex {float x,y;int32_t dst[4];int32_t src[4];uint32_t mode[4];};

class Presenter {
public:
    std::string why; // last failure, for the log
    bool ready()const{return device!=nullptr;}
    int width()const{return canvas_w;}
    int height()const{return canvas_h;}
    const char* swap_name()const{return swap_effect;}
    // Tuning (measured on the spare, see DEV_LOG_V043_GPU_PRESENT): how many frames the CPU may be
    // ahead of the graphics card (1-3), and whether a borderless full-screen picture may flip at once
    // ("allow tearing", only where Windows offers it). Set before create().
    unsigned latency=1;
    bool tearing=false;
    bool tearing_on()const{return tearing_ok;}

    // window==nullptr: offscreen only (tests). Never uses a software (WARP) device unless asked.
    bool create(HWND window,bool allow_software=false){
        d3d11=LoadLibraryW(L"d3d11.dll");
        if(!d3d11)return fail("d3d11.dll not available");
        compiler=LoadLibraryW(L"d3dcompiler_47.dll");
        if(!compiler)return fail("d3dcompiler_47.dll not available");
        auto create_device=reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d11,"D3D11CreateDevice")));
        auto compile=reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(compiler,"D3DCompile")));
        if(!create_device || !compile)return fail("Direct3D entry points missing");
        const D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};
        const UINT flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT|D3D11_CREATE_DEVICE_SINGLETHREADED;
        D3D_FEATURE_LEVEL got{};
        HRESULT hr=create_device(nullptr,allow_software?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,
                                 levels,4,D3D11_SDK_VERSION,&device,&got,&context);
        if(hr==E_INVALIDARG)hr=create_device(nullptr,allow_software?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,
                                             levels+1,3,D3D11_SDK_VERSION,&device,&got,&context);
        if(FAILED(hr) || !device)return fail("no Direct3D 11 device (feature level 10.0+)",hr);
        level=got;
        if(!build_pipeline(compile))return false;
        if(window && !make_swap_chain(window))return false;
        return true;
    }
    void destroy(){
        release(previous_srv);release(previous_tex);release(staging);
        release(canvas_rtv);release(canvas_srv);release(canvas);
        release(atlas_srv);release(atlas);release(vertex_buffer);
        release(sampler);release(layout);release(vs);release(ps);release(rasterizer);release(blend);
        release(swap);
        if(context){context->ClearState();context->Flush();}
        release(context);release(device);
        if(compiler){FreeLibrary(compiler);compiler=nullptr;}
        if(d3d11){FreeLibrary(d3d11);d3d11=nullptr;}
        canvas_w=canvas_h=0;atlas_w=atlas_h=0;
    }
    ~Presenter(){destroy();}

    // Start recording a frame of w x h client pixels. preserve: keep the previous canvas
    // picture of box `from`, linearly resized into box `to` (only used while a picture is held).
    bool begin(int w,int h,const RECT* from=nullptr,const RECT* to=nullptr){
        if(!device || w<=0 || h<=0)return false;
        vertices.clear();shelf_x=shelf_y=shelf_h=0;used_w=used_h=0;
        origin_x=origin_y=0;clip_rect={0,0,w,h};
        if(w==canvas_w && h==canvas_h)return true;
        ID3D11Texture2D* old=canvas;ID3D11ShaderResourceView* old_srv=canvas_srv;
        canvas=nullptr;canvas_srv=nullptr;release(canvas_rtv);
        const int old_w=canvas_w,old_h=canvas_h;
        if(!make_canvas(w,h)){release(old);release(old_srv);return false;}
        if(swap && !resize_swap(w,h)){release(old);release(old_srv);return false;}
        if(old && from && to){
            release(previous_srv);previous_srv=old_srv;old_srv=nullptr;
            push(to->left,to->top,to->right-to->left,to->bottom-to->top,from->left,from->top,
                 from->right-from->left,from->bottom-from->top,resample,0,static_cast<uint32_t>(old_w),static_cast<uint32_t>(old_h));
        }
        release(old_srv);release(old);
        return true;
    }
    // Drawing origin and clip (client pixels), as SetViewportOrgEx + IntersectClipRect.
    void origin(int x,int y){origin_x=x;origin_y=y;}
    void clip(int x0,int y0,int x1,int y1){clip_rect={x0,y0,x1,y1};}
    void unclip(){clip_rect={0,0,canvas_w,canvas_h};}
    RECT clipped_to() const { return clip_rect; }
    // Counted from origin(), and never beyond the area that is set.
    void clip_further(int x0, int y0, int x1, int y1) {
        const RECT place{origin_x + x0, origin_y + y0, origin_x + x1, origin_y + y1};
        clip_rect = {std::max(clip_rect.left, place.left), std::max(clip_rect.top, place.top),
                     std::min(clip_rect.right, place.right), std::min(clip_rect.bottom, place.bottom)};
    }

    void fill(int x,int y,int w,int h,uint32_t rgb,int opacity=255){
        if(w<=0 || h<=0)return;
        push(x+origin_x,y+origin_y,w,h,0,0,1,1,fill_mode,rgb&0xffffffu,static_cast<uint32_t>(255-opacity));
    }
    // Source pixels are 0x00RRGGBB, top-down, `stride` pixels per row. crisp needs dw>=sw and dh>=sh;
    // keyed needs dw==sw and dh==sh; nearest needs an enlargement.
    bool image(int dx,int dy,int dw,int dh,const uint32_t* src,int stride,int sx,int sy,int sw,int sh,Mode mode=crisp,int opacity=255){ // opacity: crisp only
        if(dw<=0 || dh<=0 || sw<=0 || sh<=0 || !src)return true;
        int ax=0,ay=0;
        if(!place(sw,sh,ax,ay))return false;
        const D3D11_BOX box{static_cast<UINT>(ax),static_cast<UINT>(ay),0,static_cast<UINT>(ax+sw),static_cast<UINT>(ay+sh),1};
        context->UpdateSubresource(atlas,0,&box,src+static_cast<size_t>(sy)*stride+sx,static_cast<UINT>(stride)*4u,0);
        push(dx+origin_x,dy+origin_y,dw,dh,ax,ay,sw,sh,mode,0,static_cast<uint32_t>(255-opacity));
        return true;
    }
    // Draw everything recorded so far into the canvas (also needed before reusing atlas space).
    bool flush(){
        if(vertices.empty()){ // pictures that are clipped away take room in the atlas and leave nothing to draw
            shelf_x=shelf_y=shelf_h=0;
            return true;
        }
        if(!ensure_vertex_capacity(vertices.size()))return false;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(vertex_buffer,0,D3D11_MAP_WRITE_DISCARD,0,&mapped)))return fail("vertex map failed");
        std::memcpy(mapped.pData,vertices.data(),vertices.size()*sizeof(Vertex));
        context->Unmap(vertex_buffer,0);
        const UINT stride=sizeof(Vertex),offset=0;
        context->IASetVertexBuffers(0,1,&vertex_buffer,&stride,&offset);
        context->IASetInputLayout(layout);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs,nullptr,0);
        context->PSSetShader(ps,nullptr,0);
        ID3D11ShaderResourceView* views[2]={atlas_srv,previous_srv};
        context->PSSetShaderResources(0,2,views);
        context->PSSetSamplers(0,1,&sampler);
        context->RSSetState(rasterizer);
        context->OMSetBlendState(blend,nullptr,0xffffffffu); // every other mode returns opacity 1: a plain copy
        const D3D11_VIEWPORT viewport{0.f,0.f,static_cast<float>(canvas_w),static_cast<float>(canvas_h),0.f,1.f};
        context->RSSetViewports(1,&viewport);
        context->OMSetRenderTargets(1,&canvas_rtv,nullptr);
        context->Draw(static_cast<UINT>(vertices.size()),0);
        ID3D11RenderTargetView* none=nullptr;context->OMSetRenderTargets(1,&none,nullptr);
        ID3D11ShaderResourceView* empty[2]={nullptr,nullptr};context->PSSetShaderResources(0,2,empty);
        vertices.clear();shelf_x=shelf_y=shelf_h=0;
        release(previous_srv);
        return true;
    }
    // The finished canvas as 0x00RRGGBB rows (window captures and tests).
    bool read(std::vector<uint32_t>& out){
        if(!flush() || !canvas)return false;
        if(!staging || staging_w!=canvas_w || staging_h!=canvas_h){
            release(staging);
            D3D11_TEXTURE2D_DESC d{};d.Width=canvas_w;d.Height=canvas_h;d.MipLevels=1;d.ArraySize=1;
            d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_STAGING;
            d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            if(FAILED(device->CreateTexture2D(&d,nullptr,&staging)))return fail("staging texture failed");
            staging_w=canvas_w;staging_h=canvas_h;
        }
        context->CopyResource(staging,canvas);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(staging,0,D3D11_MAP_READ,0,&mapped)))return fail("staging map failed");
        out.resize(static_cast<size_t>(canvas_w)*canvas_h);
        for(int y=0;y<canvas_h;++y){
            const uint32_t* row=reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData)+static_cast<size_t>(y)*mapped.RowPitch);
            for(int x=0;x<canvas_w;++x)out[static_cast<size_t>(y)*canvas_w+x]=row[x]&0xffffffu;
        }
        context->Unmap(staging,0);
        return true;
    }
    // Show the canvas. False: the device is gone (switch to GDI).
    bool present(){
        if(!flush() || !swap)return false;
        ID3D11Texture2D* back=nullptr;
        if(FAILED(swap->GetBuffer(0,__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&back))) || !back)return fail("back buffer unavailable");
        context->CopyResource(back,canvas);
        back->Release();
        const HRESULT hr=swap->Present(0,tearing_ok?DXGI_PRESENT_ALLOW_TEARING:0);
        if(hr==DXGI_ERROR_DEVICE_REMOVED || hr==DXGI_ERROR_DEVICE_RESET || hr==DXGI_ERROR_DEVICE_HUNG ||
           hr==DXGI_ERROR_DRIVER_INTERNAL_ERROR)
            return fail("Present: device lost",device->GetDeviceRemovedReason());
        if(FAILED(hr))return fail("Present failed",hr);
        return true;
    }
    D3D_FEATURE_LEVEL feature_level()const{return level;}
private:
    HMODULE d3d11=nullptr,compiler=nullptr;
    ID3D11Device* device=nullptr;ID3D11DeviceContext* context=nullptr;
    IDXGISwapChain1* swap=nullptr;const char* swap_effect="none";
    ID3D11VertexShader* vs=nullptr;ID3D11PixelShader* ps=nullptr;ID3D11InputLayout* layout=nullptr;
    ID3D11SamplerState* sampler=nullptr;ID3D11RasterizerState* rasterizer=nullptr;ID3D11BlendState* blend=nullptr;
    ID3D11Texture2D* canvas=nullptr;ID3D11RenderTargetView* canvas_rtv=nullptr;ID3D11ShaderResourceView* canvas_srv=nullptr;
    ID3D11Texture2D* atlas=nullptr;ID3D11ShaderResourceView* atlas_srv=nullptr;
    ID3D11Texture2D* staging=nullptr;int staging_w=0,staging_h=0;
    ID3D11Texture2D* previous_tex=nullptr;ID3D11ShaderResourceView* previous_srv=nullptr;
    ID3D11Buffer* vertex_buffer=nullptr;size_t vertex_capacity=0;
    D3D_FEATURE_LEVEL level{};
    int canvas_w=0,canvas_h=0,atlas_w=0,atlas_h=0;
    int origin_x=0,origin_y=0;RECT clip_rect{};
    int shelf_x=0,shelf_y=0,shelf_h=0,used_w=0,used_h=0;
    std::vector<Vertex> vertices;

    bool fail(const char* what,HRESULT hr=S_OK){
        char text[160];
        if(hr!=S_OK)std::snprintf(text,sizeof(text),"%s (0x%08lx)",what,static_cast<unsigned long>(hr));
        else std::snprintf(text,sizeof(text),"%s",what);
        why=text;return false;
    }
    bool build_pipeline(pD3DCompile compile){
        const char* source=shader_source();
        ID3DBlob* vs_code=nullptr;ID3DBlob* ps_code=nullptr;ID3DBlob* errors=nullptr;
        const UINT options=D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT hr=compile(source,std::strlen(source),"ivalice_present",nullptr,nullptr,"vs_main","vs_4_0",options,0,&vs_code,&errors);
        if(FAILED(hr)){release(errors);return fail("vertex shader compile failed",hr);}
        release(errors);
        hr=compile(source,std::strlen(source),"ivalice_present",nullptr,nullptr,"ps_main","ps_4_0",options,0,&ps_code,&errors);
        if(FAILED(hr)){
            if(errors)why=std::string("pixel shader compile failed: ")+static_cast<const char*>(errors->GetBufferPointer());
            release(errors);release(vs_code);return false;
        }
        release(errors);
        bool ok=SUCCEEDED(device->CreateVertexShader(vs_code->GetBufferPointer(),vs_code->GetBufferSize(),nullptr,&vs)) &&
                SUCCEEDED(device->CreatePixelShader(ps_code->GetBufferPointer(),ps_code->GetBufferSize(),nullptr,&ps));
        const D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"DST",0,DXGI_FORMAT_R32G32B32A32_SINT,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"SRC",0,DXGI_FORMAT_R32G32B32A32_SINT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"MODE",0,DXGI_FORMAT_R32G32B32A32_UINT,0,40,D3D11_INPUT_PER_VERTEX_DATA,0}};
        static_assert(sizeof(Vertex)==56,"vertex layout");
        ok=ok && SUCCEEDED(device->CreateInputLayout(elements,4,vs_code->GetBufferPointer(),vs_code->GetBufferSize(),&layout));
        release(vs_code);release(ps_code);
        if(!ok)return fail("shader objects failed");
        D3D11_SAMPLER_DESC s{};s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;s.MaxLOD=D3D11_FLOAT32_MAX;
        D3D11_RASTERIZER_DESC r{};r.FillMode=D3D11_FILL_SOLID;r.CullMode=D3D11_CULL_NONE;r.DepthClipEnable=TRUE;
        D3D11_BLEND_DESC b{};auto& t=b.RenderTarget[0];t.BlendEnable=TRUE;t.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        t.SrcBlend=D3D11_BLEND_SRC_ALPHA;t.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;t.BlendOp=D3D11_BLEND_OP_ADD;
        t.SrcBlendAlpha=D3D11_BLEND_ONE;t.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;t.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        if(FAILED(device->CreateSamplerState(&s,&sampler)) || FAILED(device->CreateRasterizerState(&r,&rasterizer)) || FAILED(device->CreateBlendState(&b,&blend)))
            return fail("pipeline state failed");
        return true;
    }
    bool make_swap_chain(HWND window){
        IDXGIDevice* dxgi_device=nullptr;IDXGIAdapter* adapter=nullptr;IDXGIFactory2* factory=nullptr;
        bool ok=SUCCEEDED(device->QueryInterface(__uuidof(IDXGIDevice),reinterpret_cast<void**>(&dxgi_device))) &&
                SUCCEEDED(dxgi_device->GetAdapter(&adapter)) &&
                SUCCEEDED(adapter->GetParent(__uuidof(IDXGIFactory2),reinterpret_cast<void**>(&factory)));
        if(ok){
            IDXGIDevice1* device1=nullptr;
            if(SUCCEEDED(dxgi_device->QueryInterface(__uuidof(IDXGIDevice1),reinterpret_cast<void**>(&device1)))){
                device1->SetMaximumFrameLatency(std::clamp(latency,1u,3u));device1->Release();
            }
        }
        RECT client{};GetClientRect(window,&client);
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width=static_cast<UINT>(std::max<LONG>(1,client.right));d.Height=static_cast<UINT>(std::max<LONG>(1,client.bottom));
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        // Present still waits for the refresh when `latency` pictures are on their way (dev_window_slow_screen.hpp).
        d.BufferCount=3;d.Scaling=DXGI_SCALING_NONE;d.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
        HRESULT hr=E_FAIL;
        if(ok && tearing){
            IDXGIFactory5* factory5=nullptr;BOOL allowed=FALSE;
            if(SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory5),reinterpret_cast<void**>(&factory5))) &&
               SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&allowed,sizeof(allowed))) && allowed)
                tearing_ok=true;
            release(factory5);
        }
        if(ok){
            d.Flags=tearing_ok?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0;
            d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;swap_effect="flip-discard";
            hr=factory->CreateSwapChainForHwnd(device,window,&d,nullptr,nullptr,&swap);
            if(FAILED(hr)){ // Windows 8.x: no FLIP_DISCARD
                d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;swap_effect="flip-sequential";
                hr=factory->CreateSwapChainForHwnd(device,window,&d,nullptr,nullptr,&swap);
            }
            if(FAILED(hr)){ // Some systems (e.g. Wine without DXVK) only offer the copy model.
                d.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;d.Scaling=DXGI_SCALING_STRETCH;d.BufferCount=1;swap_effect="discard";
                d.Flags=0;tearing_ok=false;
                hr=factory->CreateSwapChainForHwnd(device,window,&d,nullptr,nullptr,&swap);
            }
            if(SUCCEEDED(hr))factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER|DXGI_MWA_NO_WINDOW_CHANGES);
        }
        release(factory);release(adapter);release(dxgi_device);
        if(!ok || FAILED(hr) || !swap){swap_effect="none";return fail("no swap chain for the window",hr);}
        swap_w=static_cast<int>(d.Width);swap_h=static_cast<int>(d.Height);
        return true;
    }
    int swap_w=0,swap_h=0;bool tearing_ok=false;
    bool resize_swap(int w,int h){
        if(w==swap_w && h==swap_h)return true;
        context->OMSetRenderTargets(0,nullptr,nullptr);context->Flush();
        const HRESULT hr=swap->ResizeBuffers(0,static_cast<UINT>(w),static_cast<UINT>(h),DXGI_FORMAT_UNKNOWN,
                                             tearing_ok?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0);
        if(FAILED(hr))return fail("swap chain resize failed",hr);
        swap_w=w;swap_h=h;return true;
    }
    bool make_canvas(int w,int h){
        D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=1;d.ArraySize=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        if(FAILED(device->CreateTexture2D(&d,nullptr,&canvas)) ||
           FAILED(device->CreateRenderTargetView(canvas,nullptr,&canvas_rtv)) ||
           FAILED(device->CreateShaderResourceView(canvas,nullptr,&canvas_srv)))return fail("canvas texture failed");
        // A new canvas starts black, like a new GDI backing bitmap is cleared before drawing.
        const float black[4]={0.f,0.f,0.f,1.f};context->ClearRenderTargetView(canvas_rtv,black);
        canvas_w=w;canvas_h=h;clip_rect={0,0,w,h};
        return true;
    }
    bool ensure_atlas(int need_w,int need_h){
        if(atlas && need_w<=atlas_w && need_h<=atlas_h)return true;
        const int limit=level>=D3D_FEATURE_LEVEL_11_0?16384:8192;
        const int w=std::max(atlas_w,4096),h=std::max({atlas_h,2048,(need_h+511)/512*512});
        if(need_w>w || h>limit)return fail("picture larger than the texture limit");
        release(atlas_srv);release(atlas);
        D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=1;d.ArraySize=1;
        d.Format=DXGI_FORMAT_R32_UINT;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        if(FAILED(device->CreateTexture2D(&d,nullptr,&atlas)) || FAILED(device->CreateShaderResourceView(atlas,nullptr,&atlas_srv)))
            return fail("atlas texture failed");
        atlas_w=w;atlas_h=h;return true;
    }
    // Shelf packing in the atlas for this frame; when it is full, draw what is pending and start over.
    bool place(int w,int h,int& x,int& y){
        if(!ensure_atlas(w,h))return false;
        if(shelf_x+w>atlas_w){shelf_y+=shelf_h;shelf_x=0;shelf_h=0;}
        if(shelf_y+h>atlas_h){
            if(!flush())return false;
            if(!ensure_atlas(w,h))return false;
        }
        x=shelf_x;y=shelf_y;shelf_x+=w;shelf_h=std::max(shelf_h,h);
        used_w=std::max(used_w,shelf_x);used_h=std::max(used_h,shelf_y+shelf_h);
        return true;
    }
    // One rectangle (two triangles), clipped to the clip rect and the canvas.
    void push(int dx,int dy,int dw,int dh,int ax,int ay,int sw,int sh,Mode mode,uint32_t color,uint32_t aux0=0,uint32_t aux1=0){
        const int x0=std::max({dx,static_cast<int>(clip_rect.left),0}),y0=std::max({dy,static_cast<int>(clip_rect.top),0});
        const int x1=std::min({dx+dw,static_cast<int>(clip_rect.right),canvas_w}),y1=std::min({dy+dh,static_cast<int>(clip_rect.bottom),canvas_h});
        if(x1<=x0 || y1<=y0)return;
        const float l=2.f*x0/canvas_w-1.f,r=2.f*x1/canvas_w-1.f,t=1.f-2.f*y0/canvas_h,b=1.f-2.f*y1/canvas_h;
        Vertex v{};v.dst[0]=dx;v.dst[1]=dy;v.dst[2]=dw;v.dst[3]=dh;
        v.src[0]=ax;v.src[1]=ay;v.src[2]=sw;v.src[3]=sh;
        v.mode[0]=mode;v.mode[1]=color;v.mode[2]=aux0;v.mode[3]=aux1;
        const float corners[6][2]={{l,t},{r,t},{l,b},{l,b},{r,t},{r,b}};
        for(const auto& c:corners){v.x=c[0];v.y=c[1];vertices.push_back(v);}
    }
    bool ensure_vertex_capacity(size_t n){
        if(vertex_buffer && n<=vertex_capacity)return true;
        release(vertex_buffer);
        size_t capacity=std::max<size_t>(n,4096);
        D3D11_BUFFER_DESC d{};d.ByteWidth=static_cast<UINT>(capacity*sizeof(Vertex));d.Usage=D3D11_USAGE_DYNAMIC;
        d.BindFlags=D3D11_BIND_VERTEX_BUFFER;d.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(FAILED(device->CreateBuffer(&d,nullptr,&vertex_buffer)))return fail("vertex buffer failed");
        vertex_capacity=capacity;return true;
    }
};

} // namespace viewer_gpu
