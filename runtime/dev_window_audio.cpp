#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <cstring>

namespace viewer_audio {
HRESULT WasapiOutput::open(const WAVEFORMATEX& format, UINT32& capacity){
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    owns_com=SUCCEEDED(hr);
    if(FAILED(hr) && hr!=RPC_E_CHANGED_MODE)return hr;

    IMMDeviceEnumerator* enumerator=nullptr;
    hr=CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                        IID_PPV_ARGS(&enumerator));
    if(FAILED(hr))return hr;
    IMMDevice* endpoint=nullptr;
    hr=enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint);
    enumerator->Release();
    if(FAILED(hr))return hr;
    hr=endpoint->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
                          reinterpret_cast<void**>(&client));
    endpoint->Release();
    if(FAILED(hr))return hr;

    constexpr DWORD flags=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                          AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                          AUDCLNT_STREAMFLAGS_NOPERSIST;
    // 200 ms of endpoint capacity. Playback keeps only ~62 ms queued; the
    // headroom lets a late viewer update refill without failing the write.
    hr=client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,2000000,0,&format,nullptr);
    if(FAILED(hr))return hr;
    hr=client->GetBufferSize(&capacity);
    if(FAILED(hr))return hr;
    return client->GetService(IID_PPV_ARGS(&render));
}
HRESULT WasapiOutput::padding(UINT32& frames){return client->GetCurrentPadding(&frames);}
HRESULT WasapiOutput::write(const int16_t* stereo, UINT32 frames){
    BYTE* dest=nullptr;
    HRESULT hr=render->GetBuffer(frames,&dest);
    if(FAILED(hr))return hr;
    std::memcpy(dest,stereo,frames*2*sizeof(int16_t));
    return render->ReleaseBuffer(frames,0);
}
HRESULT WasapiOutput::start(){return client->Start();}
HRESULT WasapiOutput::clear(){
    HRESULT hr=client->Stop();
    return FAILED(hr)?hr:client->Reset();
}
void WasapiOutput::close(){
    if(client)client->Stop();
    if(render){render->Release();render=nullptr;}
    if(client){client->Release();client=nullptr;}
    if(owns_com){owns_com=false;CoUninitialize();}
}
} // namespace viewer_audio
