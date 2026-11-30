#pragma once
/* Original Windows DPI helpers for the development viewer (window only;
 * headless runs never call them).
 *
 * Without DPI awareness Windows stretches the whole window as a bitmap at
 * 125%/150% scaling: a 1280x720 picture becomes 1920x1080 blurred screen
 * pixels and may not fit the screen. A per-monitor (v2) DPI aware window
 * works in real screen pixels instead; Windows scales its caption and menu
 * bar itself, and sends WM_DPICHANGED when it moves to a monitor with a
 * different scaling.
 *
 * The newer functions are looked up at run time, so the viewer still starts
 * on Windows versions without them (falling back to older, coarser modes). */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

namespace viewer_dpi {

template<class Function> inline Function find(const wchar_t* module,const char* name){
    HMODULE handle=GetModuleHandleW(module);
    if(!handle)handle=LoadLibraryW(module);
    if(!handle)return nullptr;
    return reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(handle,name)));
}

// Makes the process DPI aware once, before its first window: per-monitor v2
// (Windows 10 1703+), else per-monitor (8.1), else system-wide (Vista).
// Returns the mode now in effect, for the log.
inline const char* make_aware(){
    static const char* mode=nullptr;
    if(mode)return mode;
    using Context=BOOL(WINAPI*)(HANDLE);
    if(auto set=find<Context>(L"user32.dll","SetProcessDpiAwarenessContext")){
        if(set(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4))))return mode="per-monitor-v2"; // ..._PER_MONITOR_AWARE_V2
        if(GetLastError()==ERROR_ACCESS_DENIED)return mode="already-set";
    }
    using Awareness=HRESULT(WINAPI*)(int);
    if(auto set=find<Awareness>(L"shcore.dll","SetProcessDpiAwareness")){
        const HRESULT result=set(2); // PROCESS_PER_MONITOR_DPI_AWARE
        if(SUCCEEDED(result))return mode="per-monitor";
        if(result==E_ACCESSDENIED)return mode="already-set";
    }
    using System=BOOL(WINAPI*)();
    if(auto set=find<System>(L"user32.dll","SetProcessDPIAware"))if(set())return mode="system";
    return mode="unaware";
}

inline int system_dpi(){
    HDC screen=GetDC(nullptr);
    const int dpi=screen?GetDeviceCaps(screen,LOGPIXELSY):96;
    if(screen)ReleaseDC(nullptr,screen);
    return dpi>0?dpi:96;
}
// DPI of a window (its monitor's, for a per-monitor aware window).
inline int for_window(HWND window){
    using Get=UINT(WINAPI*)(HWND);
    static const Get get=find<Get>(L"user32.dll","GetDpiForWindow");
    if(get && window){const UINT dpi=get(window);if(dpi)return static_cast<int>(dpi);}
    return system_dpi();
}
// DPI of a monitor (MDT_EFFECTIVE_DPI).
inline int for_monitor(HMONITOR monitor){
    using Get=HRESULT(WINAPI*)(HMONITOR,int,UINT*,UINT*);
    static const Get get=find<Get>(L"shcore.dll","GetDpiForMonitor");
    UINT x=0,y=0;
    if(get && monitor && SUCCEEDED(get(monitor,0,&x,&y)) && y)return static_cast<int>(y);
    return system_dpi();
}
// Frame + caption (+ one menu bar row) around a client area, at `dpi`.
inline RECT frame_for(RECT client,DWORD style,bool menu,int dpi){
    using Adjust=BOOL(WINAPI*)(RECT*,DWORD,BOOL,DWORD,UINT);
    static const Adjust adjust=find<Adjust>(L"user32.dll","AdjustWindowRectExForDpi");
    if(!(adjust && adjust(&client,style,menu?TRUE:FALSE,0,static_cast<UINT>(dpi))))
        AdjustWindowRect(&client,style,menu?TRUE:FALSE);
    return client;
}

} // namespace viewer_dpi
