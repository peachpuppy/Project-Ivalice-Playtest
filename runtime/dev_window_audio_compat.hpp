#pragma once
/* Original, portable stand-ins for the few Windows names that the shared
 * playback logic in dev_window_audio.hpp uses (status codes, the PCM format
 * record and getenv_s). Included only on non-Windows hosts, so the SDL viewer
 * on Linux/SteamOS runs the same Playback code as the Windows viewer. The
 * values match the Windows SDK, so the same tests pass on both. */
#ifdef _WIN32
#error "dev_window_audio_compat.hpp is for non-Windows hosts"
#endif
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using HRESULT=int32_t;
using UINT32=uint32_t;
using WORD=uint16_t;
using DWORD=uint32_t;

#define SUCCEEDED(hr) (static_cast<HRESULT>(hr)>=0)
#define FAILED(hr) (static_cast<HRESULT>(hr)<0)
#define HRESULT_FROM_WIN32(x) static_cast<HRESULT>(0x80070000u|(static_cast<uint32_t>(x)&0xFFFFu))

constexpr HRESULT S_OK=0;
constexpr HRESULT E_PENDING=static_cast<HRESULT>(0x8000000Au);
constexpr HRESULT E_FAIL=static_cast<HRESULT>(0x80004005u);
constexpr HRESULT E_UNEXPECTED=static_cast<HRESULT>(0x8000FFFFu);
constexpr HRESULT AUDCLNT_E_DEVICE_INVALIDATED=static_cast<HRESULT>(0x88890004u);
constexpr HRESULT AUDCLNT_E_DEVICE_IN_USE=static_cast<HRESULT>(0x8889000Au);
constexpr HRESULT AUDCLNT_E_SERVICE_NOT_RUNNING=static_cast<HRESULT>(0x88890010u);
constexpr DWORD ERROR_NOT_FOUND=1168;
constexpr WORD WAVE_FORMAT_PCM=1;

struct WAVEFORMATEX {
    WORD wFormatTag;
    WORD nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD nBlockAlign;
    WORD wBitsPerSample;
    WORD cbSize;
};

// The C11 Annex K call as the Windows CRT provides it: with a null buffer it
// reports the needed size (including the terminator, 0 when unset).
inline int getenv_s(size_t* required,char* buffer,size_t size,const char* name){
    const char* value=std::getenv(name);
    const size_t needed=value?std::strlen(value)+1:0;
    if(required)*required=needed;
    if(!buffer)return 0;
    if(!value){if(size)buffer[0]=0;return 0;}
    if(size<needed){if(size)buffer[0]=0;return 34; /* ERANGE */}
    std::memcpy(buffer,value,needed);
    return 0;
}
