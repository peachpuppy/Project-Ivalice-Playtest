/* Original optional Windows development display/input adapter. The portable
 * runtime supplies completed pixels and consumes button bits, not Win32 APIs. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "dev_window.h"
#include "dev_window_touch.hpp"
#include "dev_title_crest.hpp"
#include "dev_window_audio.hpp"
#include "dev_window_gamepad_win32.hpp"
#include "dev_window_speed.hpp"
#include "dev_window_pacing.hpp"
#include "dev_window_wait_win32.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_shop.hpp"
#include "dev_window_fitting.hpp"
#include "dev_window_law.hpp"
#include "dev_window_controls.hpp"
#include "dev_window_controls_win32.hpp"
#include "dev_window_dpi_win32.hpp"
#include "dev_window_placement.hpp"
#include "dev_input.h"
#include "dev_perf.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// Real-time pacing that drops (never catches up) debt after slow stretches;
// only held Tab runs faster than real time.
using ViewerPacing=viewer_pacing::Pacer<>;

struct DevWindow {
    HWND handle=nullptr;
    TitleCrest title_crest;
    int crest_logged=0;
    HDC backing_dc=nullptr;
    HBITMAP backing_bitmap=nullptr;
    HGDIOBJ original_bitmap=nullptr;
    int backing_width=0,backing_height=0;
    bool closing=false;
    uint32_t held=0,pad_buttons=0; // held = keyboard | gamepads
    bool down[256]{};
    uint64_t frames=0,latch_until[12]{};
    ViewerTouch touch;
    std::vector<uint32_t> pixels=std::vector<uint32_t>(256u*384u,0);
    ViewerPacing pacing;
    // Present order (viewer_pacing::present_on_time): wait for the frame's slot first,
    // then paint (default); IVALICE_DEV_PRESENT_ON_TIME=0 paints first, then waits.
    bool present_on_time=true;
    viewer_wait::HighResolutionWait wait; // precise pacing wake, released with the window
    viewer_audio::WasapiOutput sound_device;
    viewer_audio::Playback<viewer_audio::WasapiOutput> audio{sound_device};
    viewer_pad::Win32Gamepads pads;
    viewer_speed::Meter<> speed;
    std::chrono::steady_clock::time_point next_pump{};
    // Presentation only (IVALICE_DEV_LAYOUT). Stacked keeps the original window.
    viewer_layout::Options layout{};
    bool fullscreen=false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    std::chrono::steady_clock::time_point hint_until{}; // startup "I / R3 - Info" hint
    viewer_hud::Tracker hud; // battle HUD page detection (single-hud only)
    bool law_open=false;     // objective/law panel (J / L3 / helm click)
    // Widescreen battle prototype (IVALICE_DEV_WIDE): the lower screen widened
    // by the 2D engine's adaptive compositor; wide_w==256 when not wide.
    std::vector<uint32_t> wide=std::vector<uint32_t>(448u*192u,0);
    unsigned wide_w=256;
    bool wide_mode=false; // IVALICE_DEV_WIDE with the HUD layout (whether or not this frame is wide)
    // Pass 4: the battle HUD pieces the runtime moved to the widened edges
    // (dev_geometry_set_ui_shift); used to map clicks back.
    viewer_hud::UiLayout ui;
    // v0.4: a click beyond the game's screen in a 16:9 battle reaches it at the edge
    // (viewer_hud::ui_touch_x); another such click within 500 ms is ignored.
    std::chrono::steady_clock::time_point edge_until{};
    // Small 32-bit DIB used to put the queue sprites (with transparent pixels)
    // over the battlefield: copy the area in, write sprite pixels, copy back.
    HDC queue_dc=nullptr;HBITMAP queue_bitmap=nullptr;HGDIOBJ queue_original=nullptr;
    uint32_t* queue_bits=nullptr;int queue_w=0,queue_h=0;
    // The helm plate is drawn once per size into this bitmap, then copied.
    HDC helm_dc=nullptr;HBITMAP helm_bitmap=nullptr;HGDIOBJ helm_original=nullptr;int helm_w=0,helm_h=0;
    // Pass 5 (opt-in IVALICE_DEV_SHOP_PANEL=1): Shop Buy detail panel, drawn
    // from read-only game values (dev_window_shop.hpp).
    bool shop_panel=false,shop_logged=false;const uint8_t* guest_ram=nullptr;
    viewer_shop::Tracker shop;std::vector<uint32_t> shop_px;
    std::vector<uint32_t> tab_px; // v0.4: the play screen with the A tab (Unit Info list)
    viewer_shop::IconMemory icon_memory; // each item's icon palette, learned from the game's own list (v0.4)
    // Widescreen Judge panel (dev_window_law.hpp): the law names come from the private asset file.
    viewer_law::Assets law_assets;viewer_law::State law;std::vector<uint32_t> law_px;uint32_t law_charset=0;bool law_logged=false;
    unsigned law_slide=0;std::vector<uint32_t> law_card_px,law_span_px; // v0.4 Judge card: slide step (0 = away), pixels
    viewer_fitting_room::BattlePageSlide bpage;std::vector<uint32_t> bpage_px;viewer_layout::Rect bpage_rect{};int bpage_w=0,bpage_h=0; // v0.4 battle Unit Info panel
    // Fitting room (ws6): the same merchant layout, with the unit / try-on panel
    // in place of the upper screen beside the play view (dev_window_fitting.hpp).
    viewer_fitting_room::Tracker fitting;int fitting_logged=-1;
    // Player controls (IVALICE_DEV_CONTROLS file, else the built-in map) and
    // "hold Esc to quit" (dev_window_controls.hpp).
    std::array<uint32_t,256> keys=viewer_controls::Map{}.win32_table();
    // Save states (F5 / F8 by default, State menu): the request waits here until the
    // runtime takes it between two game turns (dev_window_take_state_request); the
    // runtime's answer is shown for a moment over the play view (dev_window_notice).
    std::array<uint8_t,256> actions=viewer_controls::Map{}.win32_actions();
    unsigned state_request=0;
    std::wstring notice;std::chrono::steady_clock::time_point notice_until{};
    viewer_controls::QuitHold<> quit_hold;
    viewer_controls::Map controls;             // what `keys` and the pad map were built from
    viewer_controls::PathString controls_path; // IVALICE_DEV_CONTROLS (empty: none)
    HMENU menu=nullptr;                        // File / Settings / View / Help (hidden in full screen)
    // DPI and remembered placement (dev_window_placement.hpp). Physical pixels.
    int dpi=96;                                // the window's monitor (96 = 100% scaling)
    bool placing=false;                        // the viewer itself is moving/resizing the window
    bool maximized=false;                      // last windowed state (kept through full screen)
    bool have_normal=false;RECT normal_outer{};int normal_w=0,normal_h=0,normal_dpi=96; // last normal window
    viewer_controls::PathString place_path;    // window.ini (empty: not remembered)
};
static bool single_screen(const DevWindow* window){return window->layout.mode==viewer_layout::Mode::single;}
static bool hud_mode(const DevWindow* window){return single_screen(window) && window->layout.hud;}
// Shop Buy/Sell and the fitting room: list or scene at the left, a drawn panel at the right.
static bool merchant_layout(const DevWindow* window){
    return window->shop_panel && (window->shop.reserve_layout() || window->fitting.active);
}
static viewer_hud::Plan hud_plan(const DevWindow* window,RECT area){
    viewer_hud::Plan p=viewer_hud::plan(area.right,area.bottom,window->hud,window->layout.info,window->law_open,static_cast<int>(window->wide_w),&window->ui);
    if(merchant_layout(window)){
        const viewer_shop::Layout L=viewer_shop::layout(area.right,area.bottom);
        // The merchant layout wins over a 16:9 town/shop scene (ws6): list at the
        // left, detail panel at the right, exactly as verified from its first frame.
        // v0.4 (owner): inside a battle (battle Unit Info) the 16:9 battlefield stays put and the
        // drawn page lies over its right side; only outside battles does the list move left.
        if(L.ok() && p.wide.w>0 && viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w))){
            // Battle Unit Info (owner): one wide panel over the field's bottom-left, at the roster page's
            // scale; the game's description box and UNIT MENU stay visible, its nameplate behind it.
            p.side={};
            p.cover=window->fitting.active?viewer_fitting_room::battle_page_rect(p.wide,L.pw,L.panel.h,L.ph):L.panel;
        }
        else if(L.ok()){p.base.main=L.main;p.side={};p.wide={};p.anchor=p.base.main;
            p.base.info=window->layout.info?viewer_layout::plan(area.right,area.bottom,viewer_layout::Arrange::overlay,true).info:viewer_layout::Rect{};
            p.base.info_on_top=p.base.info.w>0;}
    }
    return p;
}
static viewer_layout::Plan single_plan(const DevWindow* window,RECT area){
    if(hud_mode(window))return hud_plan(window,area).base;
    return viewer_layout::plan(area.right,area.bottom,window->layout.arrange,window->layout.info);
}
// Pointer -> stacked lower-screen coordinates for the current single-screen plan.
static viewer_layout::Point single_touch(const DevWindow* window,RECT area,int x,int y){
    if(window->wide_mode && !window->layout.info && window->title_crest.shown && window->title_crest.wide.valid()){
        // Widescreen title (v3): the game's menu sits at its own place in the 16:9 picture.
        const TitleWide& t=window->title_crest.wide;
        const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
        if(r.w<=0 || !r.contains(x,y))return {};
        int dx=0,dy=0;
        if(!t.to_ds(static_cast<int>(static_cast<int64_t>(x-r.x)*t.w/r.w),static_cast<int>(static_cast<int64_t>(y-r.y)*t.h/r.h),dx,dy))return {};
        return {dx,viewer_layout::screen_h+dy};
    }
    if(hud_mode(window))return viewer_hud::to_stacked(hud_plan(window,area),x,y,&window->ui);
    return viewer_layout::to_stacked(single_plan(window,area),x,y);
}
static void release_helm(DevWindow* window){
    if(window->helm_dc){
        if(window->helm_original)SelectObject(window->helm_dc,window->helm_original);
        if(window->helm_bitmap)DeleteObject(window->helm_bitmap);
        DeleteDC(window->helm_dc);
    }
    window->helm_dc=nullptr;window->helm_bitmap=nullptr;window->helm_original=nullptr;window->helm_w=window->helm_h=0;
}
static void release_queue(DevWindow* window){
    if(window->queue_dc){
        if(window->queue_original)SelectObject(window->queue_dc,window->queue_original);
        if(window->queue_bitmap)DeleteObject(window->queue_bitmap);
        DeleteDC(window->queue_dc);
    }
    window->queue_dc=nullptr;window->queue_bitmap=nullptr;window->queue_original=nullptr;
    window->queue_bits=nullptr;window->queue_w=window->queue_h=0;
}
static void release_backing(DevWindow* window){
    release_queue(window);release_helm(window);
    if(window->backing_dc){
        if(window->original_bitmap)SelectObject(window->backing_dc,window->original_bitmap);
        if(window->backing_bitmap)DeleteObject(window->backing_bitmap);
        DeleteDC(window->backing_dc);
    }
    window->backing_dc=nullptr;window->backing_bitmap=nullptr;window->original_bitmap=nullptr;
    window->backing_width=window->backing_height=0;
}
static bool size_backing(DevWindow* window,HDC visible,int width,int height){
    if(width<=0 || height<=0)return false;
    if(window->backing_bitmap && window->backing_width==width && window->backing_height==height)return true;
    if(!window->backing_dc)window->backing_dc=CreateCompatibleDC(visible);
    if(!window->backing_dc)return false;
    HBITMAP bitmap=CreateCompatibleBitmap(visible,width,height);if(!bitmap)return false;
    HGDIOBJ previous=SelectObject(window->backing_dc,bitmap);
    if(!previous || previous==HGDI_ERROR){DeleteObject(bitmap);return false;}
    if(window->backing_bitmap)DeleteObject(window->backing_bitmap);
    else window->original_bitmap=previous;
    window->backing_bitmap=bitmap;window->backing_width=width;window->backing_height=height;
    return true;
}
// Stacked window: the two screens under a help band (44 pixels at 100%
// scaling, larger at higher scaling so its text stays readable).
static RECT display_rect(RECT area,int band){
    int available=std::max(0,static_cast<int>(area.bottom)-band);
    int width=std::min(static_cast<int>(area.right),available*256/384);
    int height=width*384/256;
    LONG left=(area.right-width)/2,top=band+(available-height)/2;
    return {left,top,left+width,top+height};
}
static POINT display_point(RECT area,int band,LONG x,LONG y){
    const RECT display=display_rect(area,band);
    if(!PtInRect(&display,{x,y}))return {-1,-1};
    return {(x-display.left)*256/(display.right-display.left),
            (y-display.top)*384/(display.bottom-display.top)};
}
// Draw one DS screen (256x192, top-down) scaled into `to`, nearest neighbour.
static void draw_screen(HDC dc,const uint32_t* pixels,const viewer_layout::Rect& to){
    if(to.w<=0 || to.h<=0)return;
    BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=256;bitmap.bmiHeader.biHeight=-192;
    bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
    StretchDIBits(dc,to.x,to.y,to.w,to.h,0,0,256,192,pixels,&bitmap,DIB_RGB_COLORS,SRCCOPY);
}
// Draw part of a DS screen. The bitmap starts at the first source row, so the
// whole (sub)bitmap is copied and top-down source-origin rules do not matter.
static void draw_part(HDC dc,const uint32_t* pixels,const viewer_layout::Rect& from,const viewer_layout::Rect& to){
    if(to.w<=0 || to.h<=0 || from.w<=0 || from.h<=0)return;
    BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=256;bitmap.bmiHeader.biHeight=-from.h;
    bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
    StretchDIBits(dc,to.x,to.y,to.w,to.h,from.x,0,from.w,from.h,pixels+static_cast<size_t>(from.y)*256u,
                  &bitmap,DIB_RGB_COLORS,SRCCOPY);
}
static void fill(HDC dc,const viewer_layout::Rect& r,COLORREF color){
    if(r.w<=0 || r.h<=0)return;
    const RECT box{r.x,r.y,r.x+r.w,r.y+r.h};
    SetDCBrushColor(dc,color);FillRect(dc,&box,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
// Queue sprites (transparent pixels) over what is already drawn in `dc`.
static void draw_queue(DevWindow* window,HDC dc,const viewer_hud::Plan& hud){
    const viewer_layout::Rect& a=hud.queue_area;
    if(a.w<=0 || a.h<=0)return;
    if(!window->queue_bits || window->queue_w<a.w || window->queue_h<a.h){
        release_queue(window);
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=a.w;info.bmiHeader.biHeight=-a.h;info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        void* bits=nullptr;
        window->queue_dc=CreateCompatibleDC(dc);if(!window->queue_dc)return;
        window->queue_bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!window->queue_bitmap || !bits){release_queue(window);return;}
        window->queue_original=SelectObject(window->queue_dc,window->queue_bitmap);
        window->queue_bits=static_cast<uint32_t*>(bits);window->queue_w=a.w;window->queue_h=a.h;
    }
    BitBlt(window->queue_dc,0,0,a.w,a.h,dc,a.x,a.y,SRCCOPY);
    GdiFlush();
    const int m=hud.mini;
    for(int i=0;i<window->hud.queue.count;++i){
        const viewer_hud::Sprite& s=window->hud.queue.slot[static_cast<size_t>(i)];
        const int ox=hud.place[static_cast<size_t>(i)].x-a.x,oy=hud.place[static_cast<size_t>(i)].y-a.y;
        for(int y=0;y<s.h*m;++y){
            const int ty=oy+y;if(ty<0 || ty>=a.h)continue;
            uint32_t* row=window->queue_bits+static_cast<size_t>(ty)*window->queue_w;
            for(int x=0;x<s.w*m;++x){
                const int tx=ox+x;if(tx<0 || tx>=a.w)continue;
                const uint32_t v=s.get(x/m,y/m);
                if(v)row[tx]=v&0xffffffu;
            }
        }
    }
    BitBlt(dc,a.x,a.y,a.w,a.h,window->queue_dc,0,0,SRCCOPY);
}
// Single-screen composition: the DS lower screen is the main play view, the
// upper screen is the info panel (pop-up, side panel or above a reserved area).
// "Keep holding Esc to quit" with a filling bar, over the play view while
// Esc is held (same box style as the startup hint).
static void draw_quit_hold(const DevWindow* window,HDC dc,int x,int y,int w,int h){
    if(!window->quit_hold.held || w<=0 || h<=0)return;
    const double progress=window->quit_hold.progress(std::chrono::steady_clock::now());
    const int size=std::max(14,h/22);
    HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
    const wchar_t* text=L"Keep holding Esc to quit";
    RECT measure{0,0,0,0};DrawTextW(dc,text,-1,&measure,DT_SINGLELINE|DT_CALCRECT);
    const int bar=std::max(4,size/3);
    const int bw=std::min(w-8,static_cast<int>(measure.right-measure.left)+size*2);
    const int bh=static_cast<int>(measure.bottom-measure.top)+size+bar+size/2;
    const int bx=x+(w-bw)/2,by=y+(h-bh)/2;
    fill(dc,{bx-2,by-2,bw+4,bh+4},RGB(200,170,90));
    fill(dc,{bx,by,bw,bh},RGB(20,24,36));
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,230,200));
    RECT box{bx,by+size/2,bx+bw,by+size/2+(measure.bottom-measure.top)};
    DrawTextW(dc,text,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    const int track_x=bx+size,track_w=bw-2*size,track_y=by+bh-bar-size/2;
    fill(dc,{track_x,track_y,track_w,bar},RGB(60,64,80));
    fill(dc,{track_x,track_y,static_cast<int>(track_w*progress),bar},RGB(200,170,90));
    if(previous)SelectObject(dc,previous);
    if(font)DeleteObject(font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
}
// Save-state answer ("State saved", "State loaded", or why not) at the top of the
// play view for about 2.5 s; same box style as the Esc hint.
static void draw_notice(const DevWindow* window,HDC dc,int x,int y,int w,int h){
    if(window->notice.empty() || std::chrono::steady_clock::now()>=window->notice_until || w<=0 || h<=0)return;
    const int size=std::max(14,h/24);
    HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
    RECT measure{0,0,std::max(1,w-4*size),0};
    DrawTextW(dc,window->notice.c_str(),-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_CENTER);
    const int bw=std::min(w-8,static_cast<int>(measure.right-measure.left)+size*2);
    const int bh=static_cast<int>(measure.bottom-measure.top)+size;
    const int bx=x+(w-bw)/2,by=y+size;
    fill(dc,{bx-2,by-2,bw+4,bh+4},RGB(200,170,90));
    fill(dc,{bx,by,bw,bh},RGB(20,24,36));
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,230,200));
    RECT box{bx+size,by+size/2,bx+bw-size,by+bh-size/2};
    DrawTextW(dc,window->notice.c_str(),-1,&box,DT_CENTER|DT_WORDBREAK);
    if(previous)SelectObject(dc,previous);
    if(font)DeleteObject(font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
}
static void compose_single(DevWindow* window,HDC dc,RECT area){
    const viewer_hud::Plan hud=hud_mode(window)?hud_plan(window,area):viewer_hud::Plan{};
    const viewer_layout::Plan plan=hud_mode(window)?hud.base:single_plan(window,area);
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=window->pixels.data()+256u*192u;
    SetStretchBltMode(dc,COLORONCOLOR);
    if(window->wide_mode && !window->layout.info && window->title_crest.shown){
        auto& crest=window->title_crest;
        if(crest.wide.valid()){
            // v3: background + crest art, the game's shimmer and lettering, composed once per game frame.
            const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
            BITMAPINFO image{};
            image.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            image.bmiHeader.biWidth=crest.wide.w;image.bmiHeader.biHeight=-crest.wide.h;
            image.bmiHeader.biPlanes=1;image.bmiHeader.biBitCount=32;image.bmiHeader.biCompression=BI_RGB;
            StretchDIBits(dc,r.x,r.y,r.w,r.h,0,0,crest.wide.w,crest.wide.h,crest.wide.frame.data(),&image,DIB_RGB_COLORS,SRCCOPY);
            return;
        }
        crest.update(lower);
        const int width=plan.main.w*4/3;
        BITMAPINFO image{};
        image.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        image.bmiHeader.biWidth=crest.width;image.bmiHeader.biHeight=-crest.height;
        image.bmiHeader.biPlanes=1;image.bmiHeader.biBitCount=32;image.bmiHeader.biCompression=BI_RGB;
        StretchDIBits(dc,plan.main.x+(plan.main.w-width)/2,plan.main.y,width,plan.main.h,
                      0,0,crest.width,crest.height,crest.frame.data(),&image,DIB_RGB_COLORS,SRCCOPY);
        return;
    }
    if(hud.wide.w>0){
        // Widescreen battle: the adaptive composite at the native pixel scale.
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth=static_cast<LONG>(window->wide_w);bitmap.bmiHeader.biHeight=-192;
        bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
        StretchDIBits(dc,hud.wide.x,hud.wide.y,hud.wide.w,hud.wide.h,0,0,static_cast<int>(window->wide_w),192,
                      window->wide.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
    }else{
        // v0.4: on the Unit Info list the "(A) Select" tab joins the game's own tabs (a copy of
        // the play screen; the game's pixels, which the panel logic reads, stay as they are).
        const char* a_label=merchant_layout(window) && hud_mode(window)?viewer_fitting_room::a_tab_label(window->fitting):"";
        if(a_label[0]){
            window->tab_px.assign(lower,lower+256u*192u);
            draw_screen(dc,viewer_fitting_room::draw_a_tab(window->tab_px.data(),a_label)?window->tab_px.data():lower,plan.main);
        }else draw_screen(dc,lower,plan.main);
    }
    // Battle HUD: lip, gold marker and helm plate (new art on the DS grid),
    // then the queue sprites standing on the lip, then the law panel.
    // The helm plate (many small cells) comes from a bitmap drawn once per size.
    const viewer_layout::Rect& helm=hud.helm;
    if(helm.w>0 && (!window->helm_dc || window->helm_w!=helm.w || window->helm_h!=helm.h)){
        release_helm(window);
        window->helm_dc=CreateCompatibleDC(dc);
        window->helm_bitmap=window->helm_dc?CreateCompatibleBitmap(dc,helm.w,helm.h):nullptr;
        if(window->helm_bitmap){
            window->helm_original=SelectObject(window->helm_dc,window->helm_bitmap);
            window->helm_w=helm.w;window->helm_h=helm.h;
            viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){
                if(helm.contains(r.x,r.y))fill(window->helm_dc,{r.x-helm.x,r.y-helm.y,r.w,r.h},RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255));});
        }else release_helm(window);
    }
    viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){
        if(!(window->helm_dc && helm.contains(r.x,r.y)))fill(dc,r,RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255));});
    if(helm.w>0 && window->helm_dc)BitBlt(dc,helm.x,helm.y,helm.w,helm.h,window->helm_dc,0,0,SRCCOPY);
    if(hud.queue)draw_queue(window,dc,hud);
    // v0.4 (owner: "very ugly"): a refused click (outside the game's touch screen in a 16:9 battle)
    // draws nothing; it is ignored, and the pointer there is the system's no-entry cursor (WM_SETCURSOR).
    for(size_t i=0;i<hud.chip_dst.size();++i){
        // Weakness fields (the game's own label and icons) beside the damage preview.
        const viewer_layout::Rect& d=hud.chip_dst[i];
        if(d.w<=0)continue;
        const int b=std::max(1,static_cast<int>(area.bottom)/600);
        fill(dc,{d.x-b,d.y-b,d.w+2*b,d.h+2*b},RGB(0x0c,0x1c,0x2c));
        draw_part(dc,upper,hud.chip_src[i],d);
    }
    const bool law_card=window->law.ok && window->law_assets.font.ok() && hud.law_home.w>0;
    if(law_card && window->law_slide>0){
        // v0.4 (owner: option 2, "slide from top as a card"): the Judge card at the battlefield's own
        // scale, sliding down from the battlefield's top edge into place under the Judge button (and
        // back up when closed), eased like the game's menus; the rounded corners show the field.
        const int cw=viewer_hud::law_card_w,ch=viewer_hud::law_card_h;
        window->law_card_px.assign(static_cast<size_t>(cw)*ch,0);
        viewer_law::render_card(window->law,window->law_assets,window->law_card_px.data(),cw,ch);
        const viewer_layout::Rect& home=hud.law_home;
        const int top_edge=hud.anchor.y;
        const int y0=viewer_hud::law_slide_y(home.y,home.h,top_edge,window->law_slide);
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
        for(int r=0;r<ch;){
            // Rows with the same drawn span go in one copy (the middle rows are one block).
            auto span=[&](int row,int& a,int& b){a=0;b=cw;const uint32_t* q=window->law_card_px.data()+static_cast<size_t>(row)*cw;
                while(a<cw && q[a]==viewer_law::card_clear)++a;while(b>a && q[b-1]==viewer_law::card_clear)--b;};
            int a0,b0;span(r,a0,b0);int r1=r+1;
            for(int a1,b1;r1<ch;++r1){span(r1,a1,b1);if(a1!=a0 || b1!=b0)break;}
            const int dy0=y0+r*home.h/ch,dy1=y0+r1*home.h/ch;
            if(b0>a0 && dy1>top_edge){
                const int skip=dy0<top_edge?(top_edge-dy0)*ch/home.h:0; // rows above the battlefield stay hidden
                const int rs=r+std::min(skip,r1-r-1),n=r1-rs,w=b0-a0;
                window->law_span_px.resize(static_cast<size_t>(w)*n);
                for(int j=0;j<n;++j)std::memcpy(window->law_span_px.data()+static_cast<size_t>(j)*w,
                                                window->law_card_px.data()+static_cast<size_t>(rs+j)*cw+a0,static_cast<size_t>(w)*4);
                bitmap.bmiHeader.biWidth=w;bitmap.bmiHeader.biHeight=-n;
                const int sy=std::max(top_edge,y0+rs*home.h/ch);
                StretchDIBits(dc,home.x+a0*home.w/cw,sy,(b0-a0)*home.w/cw,dy1-sy,0,0,w,n,window->law_span_px.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
            }
            r=r1;
        }
        // The Judge button stays on top: the card slides out from behind it.
        if(helm.w>0 && window->helm_dc)BitBlt(dc,helm.x,helm.y,helm.w,helm.h,window->helm_dc,0,0,SRCCOPY);
    }else if(hud.law.w>0 && !law_card){
        const int b=std::max(2,static_cast<int>(area.bottom)/400);
        if(window->law.ok){
            // v0.4 (owner backlog 2f): the newly drawn Judge panel, objective and law read from the game.
            static_assert(viewer_law::panel_w==viewer_hud::law_panel_w && viewer_law::panel_h==viewer_hud::law_panel_h,"law panel size");
            window->law_px.assign(static_cast<size_t>(viewer_law::panel_w)*viewer_law::panel_h,0);
            viewer_law::render(window->law,window->law_px.data(),viewer_law::panel_w,viewer_law::panel_h,"J / L3: close   I / R3: top screen");
            BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bitmap.bmiHeader.biWidth=viewer_law::panel_w;bitmap.bmiHeader.biHeight=-viewer_law::panel_h;
            bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
            StretchDIBits(dc,hud.law.x,hud.law.y,hud.law.w,hud.law.h,0,0,viewer_law::panel_w,viewer_law::panel_h,window->law_px.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
        }else{
        const viewer_layout::Rect crop{hud.law.x,hud.law.y,hud.law.w,hud.law.w*viewer_hud::src_header.h/viewer_hud::screen_w};
        fill(dc,{crop.x-b,crop.y-b,crop.w+2*b,crop.h+2*b},RGB(200,170,90));
        draw_part(dc,upper,viewer_hud::src_header,crop);
        if(hud.wide.w>0 || window->wide_mode){
            // Widescreen: the control help lives here (contextual), not over the battlefield.
            const int size=std::max(12,static_cast<int>(area.bottom)/48);
            HFONT font=CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
            HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
            const int th=size*3/2;
            fill(dc,{crop.x-b,crop.y+crop.h+b,crop.w+2*b,th+b},RGB(200,170,90));
            fill(dc,{crop.x,crop.y+crop.h+b,crop.w,th},RGB(20,24,36));
            RECT box{crop.x,crop.y+crop.h+b,crop.x+crop.w,crop.y+crop.h+b+th};
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,230,200));
            DrawTextW(dc,L"J / L3 / helm: close    I / R3: top screen",-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            if(previous)SelectObject(dc,previous);
            if(font)DeleteObject(font);
        }
        }
    }
    if(merchant_layout(window) && hud_mode(window)){
        // Shop Buy/Sell: the newly drawn detail panel beside the shifted list. Drawn
        // (empty) from the moment the layout is reserved, filled once the item is read,
        // so the panel area never pops in after the list (ws6, owner: shop flicker).
        viewer_shop::Layout L=viewer_shop::layout(area.right,area.bottom);
        const bool battle_page=L.ok() && hud.cover.w>0 && window->fitting.active;
        if(battle_page && window->bpage.redraw){
            // Battle Unit Info: the wide panel (the page's own blocks), remembered so it can slide out.
            const int ww=viewer_fitting_room::wide_page_w(L.pw),wh=viewer_fitting_room::wide_page_h;
            window->bpage_px.assign(static_cast<size_t>(ww)*static_cast<size_t>(wh),0);
            const viewer_shop::ItemIcons* icons=window->law_assets.icons.ok()?&window->law_assets.icons:nullptr;
            viewer_fitting_room::render_wide(window->fitting,window->bpage_px.data(),L.pw,L.ph,icons,&window->icon_memory,
                                             window->law_assets.page_art.ok()?&window->law_assets.page_art:nullptr);
            window->bpage_w=ww;window->bpage_h=wh;
        }
        if(battle_page)window->bpage_rect=hud.cover;
        else if(L.ok() && hud.cover.w>0)L.panel=hud.cover; // battle: another panel over the field
        if(L.ok() && !battle_page){
            window->shop_px.assign(static_cast<size_t>(L.pw)*static_cast<size_t>(L.ph),0);
            const viewer_shop::ItemIcons* icons=window->law_assets.icons.ok()?&window->law_assets.icons:nullptr;
            if(window->fitting.active)viewer_fitting_room::render(window->fitting,window->shop_px.data(),L.pw,L.ph,icons,&window->icon_memory,
                                                               window->law_assets.page_art.ok()?&window->law_assets.page_art:nullptr);
            else viewer_shop::render(viewer_shop::build(window->shop.item,icons!=nullptr,window->icon_memory.get(window->shop.item.id)),
                                     window->shop_px.data(),L.pw,L.ph,window->shop.visit.mode,icons,window->shop.unit_list);
            BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bitmap.bmiHeader.biWidth=L.pw;bitmap.bmiHeader.biHeight=-L.ph;
            bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
            if((!window->fitting.active && window->shop.unit_list && window->shop.jobs_page) || viewer_fitting_room::shows_game_page(window->fitting)){
                // (also the fitting room's / Change Equipment's slot step: the game's item page with AP progress)
                // v0.4: the Item List's L page (jobs that can equip the item) is the game's own upper
                // screen: shown in the panel's place at one even scale, never stretched.
                const viewer_layout::Rect r=viewer_layout::fit(L.panel.x,L.panel.y,L.panel.w,L.panel.h);
                const RECT band{L.panel.x,L.panel.y,L.panel.x+L.panel.w,L.panel.y+L.panel.h};
                FillRect(dc,&band,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                bitmap.bmiHeader.biWidth=256;bitmap.bmiHeader.biHeight=-192;
                StretchDIBits(dc,r.x,r.y,r.w,r.h,0,0,256,192,window->pixels.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
            }else
            StretchDIBits(dc,L.panel.x,L.panel.y,L.panel.w,L.panel.h,0,0,L.pw,L.ph,window->shop_px.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
        }
    }
    if(window->bpage.slide>0 && !window->bpage_px.empty() && hud_mode(window) && hud.wide.w>0){
        // v0.4 battle Unit Info panel, sliding in from the field's left edge (and out after it closes).
        const viewer_layout::Rect& r=window->bpage_rect;
        const int x0=viewer_hud::law_slide_y(r.x,r.w,hud.wide.x,window->bpage.slide); // the same eased slide as the Judge card
        // Rows with the same drawn span go in one copy; the rounded corners (wide_clear) show the
        // field, and the part still left of the field's edge stays hidden.
        const int pw=window->bpage_w,ph=window->bpage_h;
        const int clip=static_cast<int>(static_cast<int64_t>(std::max(0,hud.wide.x-x0))*pw/std::max(1,r.w));
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
        auto span=[&](int row,int& a,int& b){a=0;b=pw;const uint32_t* q=window->bpage_px.data()+static_cast<size_t>(row)*pw;
            while(a<pw && q[a]==viewer_fitting_room::wide_clear)++a;while(b>a && q[b-1]==viewer_fitting_room::wide_clear)--b;a=std::max(a,clip);};
        for(int row=0;row<ph;){
            int a0,b0;span(row,a0,b0);int row1=row+1;
            for(int a1,b1;row1<ph;++row1){span(row1,a1,b1);if(a1!=a0 || b1!=b0)break;}
            if(b0>a0){
                const int n=row1-row,w=b0-a0;
                window->law_span_px.resize(static_cast<size_t>(w)*n);
                for(int j=0;j<n;++j)std::memcpy(window->law_span_px.data()+static_cast<size_t>(j)*w,
                                                window->bpage_px.data()+static_cast<size_t>(row+j)*pw+a0,static_cast<size_t>(w)*4);
                bitmap.bmiHeader.biWidth=w;bitmap.bmiHeader.biHeight=-n;
                const int dx0=x0+a0*r.w/pw,dx1=x0+b0*r.w/pw,dy0=r.y+row*r.h/ph,dy1=r.y+row1*r.h/ph;
                StretchDIBits(dc,dx0,dy0,dx1-dx0,dy1-dy0,0,0,w,n,window->law_span_px.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
            }
            row=row1;
        }
    }
    if(hud.side.w>0 && hud.clan_dst[0].w>0){
        // v0.4: the Clan Menu's clan page as a full-height column of its two blocks (the game's art).
        const int b=std::max(2,static_cast<int>(area.bottom)/400);
        for(size_t i=0;i<hud.clan_dst.size();++i){const viewer_layout::Rect& d=hud.clan_dst[i];
            fill(dc,{d.x-b,d.y-b,d.w+2*b,d.h+2*b},RGB(200,170,90));}
        for(size_t i=0;i<hud.clan_dst.size();++i)draw_part(dc,upper,hud.clan_src[i],hud.clan_dst[i]);
    }else if(hud.side.w>0 && hud.auction_n>0){
        // v0.4.0: the Auction House page as a column of the game's own pixels on its own ground.
        const int b=std::max(2,static_cast<int>(area.bottom)/400);
        const uint32_t g=viewer_auction::ground(upper);
        fill(dc,{hud.side.x-b,hud.side.y-b,hud.side.w+2*b,hud.side.h+2*b},RGB(200,170,90));
        fill(dc,hud.side,RGB((g>>16)&255,(g>>8)&255,g&255));
        for(int i=0;i<hud.auction_n;++i)draw_part(dc,upper,hud.auction_src[static_cast<size_t>(i)],hud.auction_dst[static_cast<size_t>(i)]);
    }else if(hud.side.w>0){
        // Inspect / item details: the game's info page slides in from the right.
        const int b=std::max(2,static_cast<int>(area.bottom)/400);
        fill(dc,{hud.side.x-b,hud.side.y-b,hud.side.w+2*b,hud.side.h+2*b},RGB(200,170,90));
        draw_screen(dc,upper,hud.side);
    }
    if(plan.info.w>0){
        // A thin gold frame separates the pop-up from the play view under it.
        if(plan.info_on_top){
            const int b=std::max(2,static_cast<int>(area.bottom)/400);
            fill(dc,{plan.info.x-b,plan.info.y-b,plan.info.w+2*b,plan.info.h+2*b},RGB(200,170,90));
        }
        draw_screen(dc,upper,plan.info);
    }
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
    if(plan.reserved.w>0 && plan.reserved.h>0){
        RECT box{plan.reserved.x+8,plan.reserved.y+8,plan.reserved.x+plan.reserved.w-8,plan.reserved.y+plan.reserved.h-8};
        SetDCBrushColor(dc,RGB(60,80,110));FrameRect(dc,&box,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetTextColor(dc,RGB(110,130,160));
        DrawTextW(dc,L"Reserved for future native panels",-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    // Brief startup hint over the play view (owner request): how to see the
    // info screen. Shown for a few seconds after the window opens.
    if(std::chrono::steady_clock::now()<window->hint_until && plan.main.w>0){
        const int size=std::max(14,static_cast<int>(area.bottom)/24);
        HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
        HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
        const wchar_t* hint=L"I / R3 \u2014 Info";
        RECT measure{0,0,0,0};DrawTextW(dc,hint,-1,&measure,DT_SINGLELINE|DT_CALCRECT);
        const int bw=(measure.right-measure.left)+size*2,bh=(measure.bottom-measure.top)+size;
        const int bx=plan.main.x+(plan.main.w-bw)/2,by=plan.main.y+plan.main.h/10;
        fill(dc,{bx-2,by-2,bw+4,bh+4},RGB(200,170,90));
        fill(dc,{bx,by,bw,bh},RGB(20,24,36));
        RECT box{bx,by,bx+bw,by+bh};SetTextColor(dc,RGB(240,230,200));
        DrawTextW(dc,hint,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if(previous)SelectObject(dc,previous);
        if(font)DeleteObject(font);
        SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
    }
    // One readable, contextual hint in the left margin (never over the game);
    // it replaces the old tiny keyboard legend. Band label: DEPLOY / TURN ORDER.
    const int text_size=std::max(13,static_cast<int>(area.bottom)/40);
    HFONT text_font=CreateFontW(-text_size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous_font=text_font?SelectObject(dc,text_font):nullptr;
    // Widescreen battle: the side strips are battlefield, not margin.
    const int margin=hud.wide.w>0?hud.wide.x:plan.main.x;
    // Widescreen battles: no legend in the black margins (pass 5; the law panel
    // carries the key hints, the queue is on the battlefield).
    const bool wide_battle=window->wide_mode && hud_mode(window) && window->hud.page==viewer_hud::Page::battle;
    if(margin>=text_size*6 && !wide_battle){
        const wchar_t* text=hud_mode(window)?viewer_hud::context_hint(window->hud)
                                            :L"I / R3:\nshow the top screen\n\nF2: layout\nF11: full screen";
        RECT help{text_size/2,plan.main.y,margin-text_size/2,area.bottom-text_size/2};
        RECT measure=help;DrawTextW(dc,text,-1,&measure,DT_WORDBREAK|DT_CALCRECT);
        help.top=std::max(help.top,help.bottom-(measure.bottom-measure.top));
        SetTextColor(dc,RGB(185,185,185));
        DrawTextW(dc,text,-1,&help,DT_WORDBREAK);
    }
    if(previous_font)SelectObject(dc,previous_font);
    if(text_font)DeleteObject(text_font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
    draw_notice(window,dc,plan.main.x,plan.main.y,plan.main.w,plan.main.h);
    draw_quit_hold(window,dc,plan.main.x,plan.main.y,plan.main.w,plan.main.h);
}
static bool compose_frame(DevWindow* window,HDC visible,RECT area){
    if(!size_backing(window,visible,area.right,area.bottom))return false;
    uint64_t measured=dev_perf_clock();
    HDC dc=window->backing_dc;
    if(single_screen(window)){
        FillRect(dc,&area,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        compose_single(window,dc,area);
        BitBlt(visible,0,0,area.right,area.bottom,dc,0,0,SRCCOPY);
        dev_perf_add(DEV_PERF_PAINT,measured);dev_perf_painted(window->frames);
        return true;
    }
    FillRect(dc,&area,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    const int band=viewer_place::stacked_band(window->dpi);
    RECT help=area;help.bottom=band-2;SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(210,210,210));
    // 100% scaling keeps the original font; higher scaling gets a matching larger one.
    HFONT help_font=window->dpi>96?CreateFontW(-MulDiv(12,window->dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI"):nullptr;
    SelectObject(dc,help_font?static_cast<HGDIOBJ>(help_font):GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc,L"Arrows: Move   Z/A: Confirm   X/B: Back   Enter: Start   Shift: Select\nQ/W: L/R   Hold Esc: Quit   Pad: Cross Confirm, Circle Back, Options Start",-1,&help,DT_CENTER|DT_WORDBREAK);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));if(help_font)DeleteObject(help_font);
    const RECT display=display_rect(area,band);
    BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=256;bitmap.bmiHeader.biHeight=-384;
    bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
    SetStretchBltMode(dc,COLORONCOLOR);
    StretchDIBits(dc,display.left,display.top,display.right-display.left,display.bottom-display.top,
                  0,0,256,384,window->pixels.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
    draw_notice(window,dc,display.left,display.top,display.right-display.left,display.bottom-display.top);
    draw_quit_hold(window,dc,display.left,display.top,display.right-display.left,display.bottom-display.top);
    BitBlt(visible,0,0,area.right,area.bottom,dc,0,0,SRCCOPY);
    dev_perf_add(DEV_PERF_PAINT,measured);dev_perf_painted(window->frames);
    return true;
}
static uint32_t key_button(const DevWindow* window,WPARAM key){return key<256?window->keys[key]:0u;}
// Keyboard and gamepads merge into one held mask. A newly pressed button is
// latched for three frames so a short tap is never missed by the guest.
static void toggle_law(DevWindow* window){
    window->law_open=!window->law_open;window->hud.law_auto=0;
    InvalidateRect(window->handle,nullptr,FALSE);
}
static void toggle_info(DevWindow* window){
    window->layout.info=!window->layout.info;
    InvalidateRect(window->handle,nullptr,FALSE);
}
// Borderless full screen on the window's monitor, and back (single mode, F11).
static void record_normal(DevWindow* window,bool force=false);
static void toggle_fullscreen(DevWindow* window){
    HWND handle=window->handle;const LONG style=GetWindowLongW(handle,GWL_STYLE);
    // Entering and leaving full screen is not the player resizing the window.
    struct Placing{DevWindow* w;explicit Placing(DevWindow* x):w(x){w->placing=true;}~Placing(){w->placing=false;}} placing(window);
    if(!window->fullscreen){
        MONITORINFO monitor{sizeof(MONITORINFO)};
        window->placement.length=sizeof(WINDOWPLACEMENT);
        if(!GetWindowPlacement(handle,&window->placement) ||
           !GetMonitorInfoW(MonitorFromWindow(handle,MONITOR_DEFAULTTOPRIMARY),&monitor))return;
        SetWindowLongW(handle,GWL_STYLE,style&~WS_OVERLAPPEDWINDOW);
        if(window->menu)SetMenu(handle,nullptr); // no menu bar in full screen
        const RECT& r=monitor.rcMonitor;
        SetWindowPos(handle,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOOWNERZORDER|SWP_FRAMECHANGED);
        window->fullscreen=true;
    }else{
        SetWindowLongW(handle,GWL_STYLE,style|WS_OVERLAPPEDWINDOW);
        if(window->menu)SetMenu(handle,window->menu);
        if(!IsWindowVisible(handle))window->placement.showCmd=SW_HIDE; // never show a hidden window
        SetWindowPlacement(handle,&window->placement);
        SetWindowPos(handle,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_FRAMECHANGED);
        window->fullscreen=false;
        window->placing=false;record_normal(window);
    }
}
static void update_buttons(DevWindow* window){
    uint32_t held=window->pad_buttons;for(unsigned code=0;code<256;++code)if(window->down[code])held|=key_button(window,code);
    uint32_t pressed=held&~window->held;window->held=held;
    // Host-only pad button (R3). It never reaches the game: see dev_window_poll.
    if((pressed&viewer_pad::VIEWER_HOST_INFO) && single_screen(window))toggle_info(window);
    if((pressed&viewer_pad::VIEWER_HOST_LAW) && hud_mode(window))toggle_law(window);
    for(unsigned bit=0;bit<12;++bit)if(pressed&(1u<<bit))window->latch_until[bit]=window->frames+3;
}
static void record_key(DevWindow* window,WPARAM key,bool down){
    if(key>=256)return;window->down[key]=down;update_buttons(window);
}
static bool viewer_focused(const DevWindow* window){
    return GetFocus()==window->handle && !IsIconic(window->handle);
}
static void poll_gamepads(DevWindow* window){
    const uint32_t pad=window->pads.poll(viewer_focused(window));
    if(pad!=window->pad_buttons){window->pad_buttons=pad;update_buttons(window);}
}
// Title bar speed readout, refreshed about twice a second from the viewer's
// regular input poll (so it also falls during a long stalled frame).
static void show_speed(DevWindow* window,std::chrono::steady_clock::time_point now){
    viewer_speed::Reading reading;
    if(!window->speed.sample(window->frames,now,reading))return;
    wchar_t title[96];
    if(viewer_speed::format_title(title,96,reading,window->pacing.mode==ViewerPacing::Mode::fast_forward)>0)
        SetWindowTextW(window->handle,title);
}
static bool audio_audible(const DevWindow* window){
    return viewer_focused(window) && window->pacing.mode!=ViewerPacing::Mode::fast_forward;
}
// Lets go of every held key, button, latch, stylus and the Esc hold: on focus
// loss, around the menu bar's own key loop and around the Controls window, so
// a key released while the menu had the keyboard never stays "held".
static void clear_input(DevWindow* window){
    window->touch.cancel();
    if(GetCapture()==window->handle)ReleaseCapture();
    window->pacing.release();
    window->quit_hold.release();
    window->held=0;window->pad_buttons=0;for(auto& down:window->down)down=false;
    for(auto& until:window->latch_until)until=0;
}
// ---- Menu bar (Windows only for v0.2.0; the SDL window has no native menu).
#ifndef IVALICE_VERSION_TEXT
#define IVALICE_VERSION_TEXT "0.2.0" // the release may set its own with a compile definition
#endif
#define IVALICE_WIDEN2(x) L##x
#define IVALICE_WIDEN(x) IVALICE_WIDEN2(x)
#define IVALICE_VERSION_WIDE IVALICE_WIDEN(IVALICE_VERSION_TEXT)
enum : UINT {MENU_QUIT=101,MENU_CONTROLS=201,MENU_FULLSCREEN=301,MENU_INFO=302,MENU_LAW=303,MENU_LAYOUT=304,
             MENU_HELP_CONTROLS=401,MENU_ABOUT=402,MENU_SAVE_STATE=501,MENU_LOAD_STATE=502};
static HMENU build_menu(){
    HMENU bar=CreateMenu(),file=CreatePopupMenu(),state=CreatePopupMenu(),settings=CreatePopupMenu(),view=CreatePopupMenu(),help=CreatePopupMenu();
    if(!bar || !file || !state || !settings || !view || !help){
        for(HMENU m:{bar,file,state,settings,view,help})if(m)DestroyMenu(m);
        return nullptr;
    }
    AppendMenuW(file,MF_STRING,MENU_QUIT,L"&Quit\tHold Esc");
    AppendMenuW(state,MF_STRING,MENU_SAVE_STATE,L"&Save state\tF5"); // key text follows the controls (update_menu)
    AppendMenuW(state,MF_STRING,MENU_LOAD_STATE,L"&Load state\tF8");
    AppendMenuW(settings,MF_STRING,MENU_CONTROLS,L"&Controls...");
    AppendMenuW(view,MF_STRING,MENU_FULLSCREEN,L"&Full screen\tF11");
    AppendMenuW(view,MF_STRING,MENU_INFO,L"Show &top screen\tI");
    AppendMenuW(view,MF_STRING,MENU_LAW,L"&Objective panel\tJ");
    AppendMenuW(view,MF_STRING,MENU_LAYOUT,L"Next &layout\tF2");
    AppendMenuW(help,MF_STRING,MENU_HELP_CONTROLS,L"&Controls");
    AppendMenuW(help,MF_STRING,MENU_ABOUT,L"&About Project Ivalice");
    AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(file),L"&File");
    AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(state),L"S&tate");
    AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(settings),L"&Settings");
    AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"&View");
    AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(help),L"&Help");
    return bar;
}
// Grey out what the current layout cannot do; tick what is on (same rules as the keys).
static void update_menu(DevWindow* window){
    HMENU m=window->menu;if(!m)return;
    auto enable=[&](UINT id,bool on){EnableMenuItem(m,id,MF_BYCOMMAND|(on?MF_ENABLED:MF_GRAYED));};
    auto check=[&](UINT id,bool on){CheckMenuItem(m,id,MF_BYCOMMAND|(on?MF_CHECKED:MF_UNCHECKED));};
    enable(MENU_FULLSCREEN,single_screen(window));check(MENU_FULLSCREEN,window->fullscreen);
    enable(MENU_INFO,single_screen(window));check(MENU_INFO,single_screen(window) && window->layout.info);
    enable(MENU_LAW,hud_mode(window));check(MENU_LAW,hud_mode(window) && window->law_open);
    enable(MENU_LAYOUT,single_screen(window) && !window->layout.hud);
    // Save-state items show their current keys (Settings > Controls can change them).
    for(unsigned row:{viewer_controls::ROW_SAVE_STATE,viewer_controls::ROW_LOAD_STATE}){
        const std::string keys=window->controls.describe_keys(row);
        const std::wstring text=std::wstring(row==viewer_controls::ROW_SAVE_STATE?L"&Save state":L"&Load state")+
                                (keys=="none"?std::wstring():L"\t"+viewer_controls::widen(keys));
        const UINT id=row==viewer_controls::ROW_SAVE_STATE?MENU_SAVE_STATE:MENU_LOAD_STATE;
        ModifyMenuW(m,id,MF_BYCOMMAND|MF_STRING,id,text.c_str());
    }
}
static void next_layout(DevWindow* window){
    window->layout.arrange=viewer_layout::next(window->layout.arrange);
    if(window->layout.arrange!=viewer_layout::Arrange::overlay)window->layout.info=true;
    std::fprintf(stderr,"DEV_WINDOW_LAYOUT arrange=%s\n",viewer_layout::name(window->layout.arrange));
    InvalidateRect(window->handle,nullptr,FALSE);
}
static void apply_controls(void* context){
    auto* window=static_cast<DevWindow*>(context);
    window->keys=window->controls.win32_table();window->pads.set_map(window->controls.pad);
    window->actions=window->controls.win32_actions();
    std::fprintf(stderr,"DEV_WINDOW_CONTROLS changed\n");
}
// Settings > Controls...: modal; the game waits while it is open.
static void open_controls(DevWindow* window){
    window->audio.suspend();clear_input(window);
    viewer_controls::Win32ControlsDialog::Host host;
    host.map=&window->controls;host.pads=&window->pads;host.path=window->controls_path;
    host.apply=apply_controls;host.context=window;
    HWND dialog=viewer_controls::Win32ControlsDialog::create(window->handle,host);
    viewer_controls::Win32ControlsDialog::run_modal(window->handle,dialog);
    clear_input(window);
}
static std::wstring controls_text(const DevWindow* window){
    std::wstring text=L"DS button:  keyboard  |  gamepad\n\n";
    for(int row=0;row<12;++row){
        const unsigned bit=viewer_controls::Win32ControlsDialog::display_bit(row);
        text+=viewer_controls::widen(viewer_controls::ds_name(bit))+L":  "+viewer_controls::widen(window->controls.describe_keys(bit))+
              L"  |  "+viewer_controls::widen(window->controls.describe_pad(bit))+L"\n";
    }
    text+=L"\nSave state: "+viewer_controls::widen(window->controls.describe_keys(viewer_controls::ROW_SAVE_STATE))+
          L"    Load state: "+viewer_controls::widen(window->controls.describe_keys(viewer_controls::ROW_LOAD_STATE))+
          L"  (also in the State menu)\n";
    text+=L"\nHold Esc: quit    Hold Tab: fast-forward    F11: full screen\n"
          L"I / R3: top screen    J / L3: objective panel    Mouse: touch screen\n\n"
          L"Change these in Settings > Controls...";
    return text;
}
static void menu_command(DevWindow* window,UINT id){
    HWND handle=window->handle;
    switch(id){
    case MENU_QUIT: // the same clean exit as closing the window
        std::fprintf(stderr,"DEV_WINDOW_QUIT menu frame=%llu\n",static_cast<unsigned long long>(window->frames));
        window->audio.suspend();window->closing=true;ShowWindow(handle,SW_HIDE);break;
    case MENU_CONTROLS:open_controls(window);break;
    case MENU_SAVE_STATE:window->state_request=1;break;
    case MENU_LOAD_STATE:window->state_request=2;break;
    case MENU_FULLSCREEN:if(single_screen(window))toggle_fullscreen(window);break;
    case MENU_INFO:if(single_screen(window))toggle_info(window);break;
    case MENU_LAW:if(hud_mode(window))toggle_law(window);break;
    case MENU_LAYOUT:if(single_screen(window) && !window->layout.hud)next_layout(window);break;
    case MENU_HELP_CONTROLS:
        window->audio.suspend();
        MessageBoxW(handle,controls_text(window).c_str(),L"Controls",MB_OK|MB_ICONINFORMATION);
        clear_input(window);break;
    case MENU_ABOUT:
        window->audio.suspend();
        MessageBoxW(handle,L"Project Ivalice " IVALICE_VERSION_WIDE L" (playtest)\n\n"
                           L"A native PC build made from your own copy of the game.\n"
                           L"Project Ivalice's original code is licensed GPL-3.0-or-later.\n"
                           L"Not affiliated with or endorsed by the game's publishers.",
                    L"About Project Ivalice",MB_OK|MB_ICONINFORMATION);
        clear_input(window);break;
    default:break;
    }
}
// ---------------------------------------------------------------- placement
// The picture's shape in this presentation at `dpi` (dev_window_placement.hpp).
static viewer_place::Shape client_shape(const DevWindow* window,int dpi){
    if(!single_screen(window))return viewer_place::stacked_shape(viewer_place::stacked_band(dpi));
    return window->wide_mode?viewer_place::wide_shape():viewer_place::single_shape();
}
// window.ini section: each presentation remembers its own size.
static const char* place_section(const DevWindow* window){
    if(!single_screen(window))return "standard";
    return window->wide_mode?"widescreen":"single";
}
// Remembers the window's last normal (not minimized, maximized or full
// screen) place and picture size, for window.ini. `force` also records a
// window that is not shown yet (just created).
static void record_normal(DevWindow* window,bool force){
    HWND handle=window->handle;
    if(!handle || window->placing || window->fullscreen || IsIconic(handle) || IsZoomed(handle) ||
       (!force && !IsWindowVisible(handle)))return;
    RECT outer{},client{};
    if(!GetWindowRect(handle,&outer) || !GetClientRect(handle,&client) || client.right<=0 || client.bottom<=0)return;
    window->normal_outer=outer;window->normal_w=client.right;window->normal_h=client.bottom;
    window->normal_dpi=window->dpi;window->have_normal=true;
}
static void fit_client(HWND handle,int width,int height);
static LRESULT CALLBACK window_proc(HWND handle,UINT message,WPARAM key,LPARAM value){
    auto* window=reinterpret_cast<DevWindow*>(GetWindowLongPtrW(handle,GWLP_USERDATA));
    if(message==WM_NCCREATE){
        window=static_cast<DevWindow*>(reinterpret_cast<CREATESTRUCTW*>(value)->lpCreateParams);
        SetWindowLongPtrW(handle,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(window));
    }
    if(window){
        switch(message){
        case WM_CLOSE:window->audio.suspend();window->closing=true;ShowWindow(handle,SW_HIDE);return 0;
        case WM_DESTROY:
            window->audio.close();window->closing=true;release_backing(window);
            if(window->menu && GetMenu(handle)!=window->menu)DestroyMenu(window->menu); // detached in full screen
            window->menu=nullptr;return 0;
        // The complete client is composed offscreen. Never erase the visible
        // surface between the completed source frame and its replacement.
        case WM_ERASEBKGND:return 1;
        case WM_ENTERMENULOOP:
            // Menu bar opened (mouse, Alt or F10): the game waits inside the
            // menu's own loop. Let go of everything so nothing stays held.
            window->audio.suspend();clear_input(window);break;
        case WM_EXITMENULOOP:clear_input(window);break;
        case WM_ENTERSIZEMOVE:
            window->audio.suspend();break;
        case WM_INITMENUPOPUP:update_menu(window);break;
        case WM_COMMAND:
            if(HIWORD(key)==0 && value==0){menu_command(window,LOWORD(key));return 0;}
            break;
        case WM_KILLFOCUS:
            window->audio.suspend();
            clear_input(window);return 0;
        case WM_LBUTTONDOWN:case WM_MOUSEMOVE:case WM_LBUTTONUP:{
            RECT area{};GetClientRect(handle,&area);
            const int mouse_x=static_cast<short>(LOWORD(value)),mouse_y=static_cast<short>(HIWORD(value));
            POINT point=display_point(area,viewer_place::stacked_band(window->dpi),mouse_x,mouse_y);
            if(message==WM_LBUTTONDOWN && hud_mode(window) && hud_plan(window,area).helm.contains(mouse_x,mouse_y)){
                toggle_law(window);return 0; // the helm plate is a HUD button, not a stylus tap
            }
            if(single_screen(window)){
                const viewer_layout::Point mapped=single_touch(window,area,mouse_x,mouse_y);
                point={mapped.x,mapped.y};
            }
            if(message==WM_LBUTTONDOWN && single_screen(window)){
                const bool refused=hud_mode(window) && viewer_hud::refused_point(hud_plan(window,area),mouse_x,mouse_y,&window->ui);
                // v0.4: an edge tap moves the game's cursor (and camera) there; a second one right after
                // could confirm that edge tile instead of the tile under the pointer, so it is ignored.
                const bool edge=!refused && hud_mode(window) && viewer_hud::edge_point(hud_plan(window,area),mouse_x,mouse_y,&window->ui);
                const auto now=std::chrono::steady_clock::now();
                const bool ignored=edge && now<window->edge_until;
                if(ignored)point={-1,-1};else if(edge)window->edge_until=now+std::chrono::milliseconds(500);
                std::fprintf(stderr,"DEV_WINDOW_CLICK frame=%llu client=%d,%d size=%ldx%ld wide=%u touch=%ld,%ld%s\n",
                             static_cast<unsigned long long>(window->frames),mouse_x,mouse_y,area.right,area.bottom,
                             window->wide_w,point.x,point.y>=192?point.y-192:-1L,refused?" refused":ignored?" edge-ignored":edge?" edge":"");
            }
            if(message==WM_LBUTTONDOWN){
                window->touch.press(point.x,point.y,window->frames);
                if(window->touch.held)SetCapture(handle);
            }else{
                window->touch.move(point.x,point.y);
                if(message==WM_LBUTTONUP)window->touch.release();
            }
            if(!window->touch.held && GetCapture()==handle)ReleaseCapture();
            return 0;
        }
        case WM_SETCURSOR:
            if(LOWORD(value)==HTCLIENT && hud_mode(window)){
                POINT at{};RECT area{};GetCursorPos(&at);ScreenToClient(handle,&at);GetClientRect(handle,&area);
                if(viewer_hud::refused_point(hud_plan(window,area),at.x,at.y,&window->ui)){
                    SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32648)));return TRUE; // IDC_NO: not a touch area
                }
            }
            break;
        case WM_DEVICECHANGE:
            window->pads.device_change();
            break;
        case WM_CANCELMODE:
            window->touch.cancel();
            break; // Let DefWindowProc release capture and cancel modal input.
        case WM_CAPTURECHANGED:
            if(window->touch.held)window->touch.cancel();
            return 0;
        case WM_KEYDOWN:{
            if(key==VK_TAB){
                // Ignore repeats, including ones arriving after focus returns.
                if(GetFocus()==handle && (value & (1L<<30))==0){
                    window->audio.suspend();window->pacing.press();
                }
                return 0;
            }
            // Esc must be held (QuitHold, about 1.5 s); a short press does nothing.
            if(key==VK_ESCAPE){
                if((value & (1L<<30))==0){window->quit_hold.press(std::chrono::steady_clock::now());InvalidateRect(handle,nullptr,FALSE);}
                return 0;
            }
            // Single-screen presentation keys (none of them is a game key).
            if(single_screen(window) && (value & (1L<<30))==0){
                if(key=='I'){toggle_info(window);return 0;}
                if(key=='J' && window->layout.hud){toggle_law(window);return 0;}
                if(key==VK_F2 && !window->layout.hud){next_layout(window);return 0;}
                if(key==VK_F11){toggle_fullscreen(window);return 0;}
            }
            // Save / load state (F5 / F8 unless changed in the controls); one request per press.
            if(key<256 && window->actions[key]){
                if((value & (1L<<30))==0)window->state_request=window->actions[key];
                return 0;
            }
            uint32_t button=key_button(window,key);
            if(button){record_key(window,key,true);return 0;}
            break;
        }
        case WM_KEYUP:{
            if(key==VK_TAB){window->pacing.release();return 0;}
            if(key==VK_ESCAPE){window->quit_hold.release();InvalidateRect(handle,nullptr,FALSE);return 0;}
            uint32_t button=key_button(window,key);if(button){record_key(window,key,false);return 0;}break;
        }
        case WM_SYSKEYUP:
            if(key==VK_TAB)window->pacing.release();
            // Alt can change an already-held key's release message. Release
            // its game button, then preserve Windows' normal Alt/F4 handling.
            if(key==VK_ESCAPE)window->quit_hold.release();
            if(key_button(window,key))record_key(window,key,false);
            break;
        case WM_DPICHANGED:{
            // Moved to a monitor with another scaling (or the scaling changed):
            // the picture keeps the same size relative to the screen, and an
            // exact 16:9 (or stacked) picture stays exact.
            const int old_dpi=window->dpi,new_dpi=static_cast<int>(HIWORD(key));
            if(new_dpi>0)window->dpi=new_dpi;
            if(window->fullscreen){InvalidateRect(handle,nullptr,FALSE);return 0;} // keeps covering its monitor
            const RECT* suggested=reinterpret_cast<const RECT*>(value);
            RECT client{};GetClientRect(handle,&client);
            int w=client.right,h=client.bottom;
            viewer_place::scale_client(client.right,client.bottom,old_dpi,window->dpi,client_shape(window,old_dpi),
                                       client_shape(window,window->dpi),w,h);
            window->placing=true;
            if(suggested)SetWindowPos(handle,nullptr,suggested->left,suggested->top,suggested->right-suggested->left,
                                      suggested->bottom-suggested->top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
            if(!IsZoomed(handle) && !IsIconic(handle))fit_client(handle,w,h);
            window->placing=false;record_normal(window,false);
            GetClientRect(handle,&client);
            std::fprintf(stderr,"DEV_WINDOW_LAYOUT dpi_changed=%d from=%d client=%ldx%ld\n",window->dpi,old_dpi,client.right,client.bottom);
            InvalidateRect(handle,nullptr,FALSE);return 0;
        }
        case WM_WINDOWPOSCHANGED:
            record_normal(window,false);
            break; // DefWindowProc still sends WM_SIZE / WM_MOVE
        case WM_SIZE:
            if(!window->fullscreen && !window->placing){
                if(key==SIZE_MAXIMIZED)window->maximized=true;
                else if(key==SIZE_RESTORED)window->maximized=false;
            }
            if(key==SIZE_MINIMIZED){
                window->touch.cancel();
                if(GetCapture()==handle)ReleaseCapture();
                window->audio.suspend();
            }
            InvalidateRect(handle,nullptr,FALSE);return 0;
        case WM_PAINT:{
            PAINTSTRUCT paint{};HDC visible=BeginPaint(handle,&paint);RECT area{};GetClientRect(handle,&area);
            compose_frame(window,visible,area);
            EndPaint(handle,&paint);return 0;
        }
        }
    }
    return DefWindowProcW(handle,message,key,value);
}
// Held Esc: once due, end the session exactly as closing the window does.
static void check_quit_hold(DevWindow* window){
    if(window->closing || !window->quit_hold.held)return;
    if(!window->quit_hold.due(std::chrono::steady_clock::now())){
        InvalidateRect(window->handle,nullptr,FALSE); // keep the bar moving during a slow frame
        return;
    }
    std::fprintf(stderr,"DEV_WINDOW_QUIT esc_held frame=%llu\n",static_cast<unsigned long long>(window->frames));
    window->quit_hold.release();
    window->audio.suspend();window->closing=true;ShowWindow(window->handle,SW_HIDE);
}
static void pump(DevWindow* window){
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
        if(message.message==WM_QUIT)window->closing=true;
        TranslateMessage(&message);DispatchMessageW(&message);
    }
}
int dev_window_requested(){
    size_t size=0;if(getenv_s(&size,nullptr,0,"IVALICE_DEV_WINDOW") || size!=2)return 0;
    char value[2]={0,0};return !getenv_s(&size,value,sizeof(value),"IVALICE_DEV_WINDOW") && value[0]=='1';
}
// Makes the client exactly width x height (a menu bar that wraps to two rows,
// or a DPI rounding, would otherwise take height from the picture).
static void fit_client(HWND handle,int width,int height){
    RECT client{},outer{};
    // A resize can make the menu bar wrap onto another line (or unwrap), which changes the
    // client height again, so correct until it settles (two passes are enough in practice).
    for(int pass=0;pass<4;++pass){
        if(!GetClientRect(handle,&client) || !GetWindowRect(handle,&outer))return;
        const int dw=width-client.right,dh=height-client.bottom;
        if(!dw && !dh)break;
        SetWindowPos(handle,nullptr,0,0,(outer.right-outer.left)+dw,(outer.bottom-outer.top)+dh,
                     SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    }
    GetClientRect(handle,&client);
    std::fprintf(stderr,"DEV_WINDOW_MENU client=%ldx%ld wanted=%dx%d\n",client.right,client.bottom,width,height);
}
// window.ini: IVALICE_DEV_WINDOW_STATE if set ("off" = do not remember),
// else beside the controls file (the launcher's user folder), else none.
static viewer_controls::PathString placement_path(const viewer_controls::PathString& controls){
    wchar_t* value=nullptr;size_t length=0;
    if(_wdupenv_s(&value,&length,L"IVALICE_DEV_WINDOW_STATE")==0 && value && value[0]){
        const std::wstring chosen=value;std::free(value);
        if(_wcsicmp(chosen.c_str(),L"off")==0 || _wcsicmp(chosen.c_str(),L"none")==0 || chosen==L"0")return {};
        return chosen;
    }
    std::free(value);
    if(controls.empty())return {};
    return (std::filesystem::path(controls).parent_path()/L"window.ini").native();
}
struct Placement {
    viewer_place::Box outer;      // whole window, desktop coordinates
    int w=0,h=0,dpi=96;           // picture (client) size at that monitor's DPI
    bool maximized=false;
    const char* source="default";
};
struct MonitorArea {viewer_place::Box work;int dpi=96;};
static viewer_place::Box box_of(const RECT& r){return {r.left,r.top,r.right-r.left,r.bottom-r.top};}
static BOOL CALLBACK add_monitor(HMONITOR monitor,HDC,LPRECT,LPARAM list){
    MONITORINFO info{};info.cbSize=sizeof(MONITORINFO);
    if(GetMonitorInfoW(monitor,&info))
        reinterpret_cast<std::vector<MonitorArea>*>(list)->push_back({box_of(info.rcWork),viewer_dpi::for_monitor(monitor)});
    return TRUE;
}
// Frame, caption and menu bar around a w x h picture at `dpi`.
static viewer_place::Box frame_box(int w,int h,int dpi){
    const RECT f=viewer_dpi::frame_for(RECT{0,0,w,h},WS_OVERLAPPEDWINDOW,true,dpi);
    return {f.left,f.top,f.right-f.left,f.bottom-f.top};
}
// The remembered place if it is still on a connected monitor, else the
// largest picture of the layout's shape whose window fits about 85% of the
// work area of the monitor under the mouse, centred there.
static Placement choose_placement(const DevWindow* window){
    Placement p;
    std::string text;
    if(!window->place_path.empty() && viewer_controls::read_file(window->place_path,text)){
        const viewer_place::Saved saved=viewer_place::read(text,place_section(window));
        if(saved.ok){
            std::vector<MonitorArea> monitors;
            EnumDisplayMonitors(nullptr,nullptr,add_monitor,reinterpret_cast<LPARAM>(&monitors));
            std::vector<viewer_place::Box> works;for(const MonitorArea& m:monitors)works.push_back(m.work);
            const viewer_place::Box was=frame_box(saved.w,saved.h,saved.dpi);
            const int index=viewer_place::pick_work({saved.x,saved.y,was.w,was.h},works);
            if(index>=0){
                const MonitorArea& m=monitors[static_cast<size_t>(index)];
                int w=saved.w,h=saved.h;
                viewer_place::scale_client(saved.w,saved.h,saved.dpi,m.dpi,client_shape(window,saved.dpi),client_shape(window,m.dpi),w,h);
                viewer_place::Box outer=frame_box(w,h,m.dpi);
                if(outer.w>m.work.w || outer.h>m.work.h){ // scaling changed and it no longer fits
                    const viewer_place::Box nc=frame_box(0,0,m.dpi);
                    viewer_place::largest_client(m.work.w,m.work.h,nc.w,nc.h,client_shape(window,m.dpi),100,w,h);
                    outer=frame_box(w,h,m.dpi);
                }
                p.outer=viewer_place::keep_inside({saved.x,saved.y,outer.w,outer.h},m.work);
                p.w=w;p.h=h;p.dpi=m.dpi;p.maximized=saved.maximized;p.source="saved";
                return p;
            }
            p.source="default-saved-offscreen";
        }
    }
    POINT cursor{};GetCursorPos(&cursor);
    HMONITOR monitor=MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};info.cbSize=sizeof(MONITORINFO);
    viewer_place::Box work{0,0,1280,720};
    if(GetMonitorInfoW(monitor,&info))work=box_of(info.rcWork);
    else{RECT area{};if(SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0))work=box_of(area);}
    p.dpi=viewer_dpi::for_monitor(monitor);
    const viewer_place::Box nc=frame_box(0,0,p.dpi);
    viewer_place::largest_client(work.w,work.h,nc.w,nc.h,client_shape(window,p.dpi),85,p.w,p.h);
    p.outer=viewer_place::centred(work,p.w+nc.w,p.h+nc.h);
    return p;
}
// Writes the last normal place to window.ini (temporary file + rename).
static void save_placement(const DevWindow* window){
    if(window->place_path.empty() || !window->have_normal)return;
    viewer_place::Saved saved;saved.ok=true;
    saved.x=window->normal_outer.left;saved.y=window->normal_outer.top;
    saved.w=window->normal_w;saved.h=window->normal_h;saved.dpi=window->normal_dpi;saved.maximized=window->maximized;
    std::string text;viewer_controls::read_file(window->place_path,text);
    text=viewer_place::write(text,place_section(window),saved);
    std::error_code code;
    const std::filesystem::path target(window->place_path);
    std::filesystem::path temp(window->place_path);temp+=".tmp";
    bool ok=false;
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        ok=out.good() && out.write(text.data(),static_cast<std::streamsize>(text.size())).good() && out.flush().good();
    }
    if(ok){std::filesystem::rename(temp,target,code);ok=!code;}
    if(!ok){std::error_code ignore;std::filesystem::remove(temp,ignore);}
    std::fprintf(stderr,"DEV_WINDOW_PLACE %s section=%s at=%d,%d client=%dx%d dpi=%d maximized=%d\n",ok?"saved":"not-saved",
                 place_section(window),saved.x,saved.y,saved.w,saved.h,saved.dpi,saved.maximized?1:0);
}
DevWindow* dev_window_create(DevWindowReadAudio read_audio){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.lpfnWndProc=window_proc;type.hInstance=instance;
    type.lpszClassName=L"IvaliceNativeDevelopmentWindow";type.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&type) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
    auto* window=new DevWindow;
    window->title_crest.load();
    {
        window->controls=viewer_controls::load_from_environment(&window->controls_path);
        window->keys=window->controls.win32_table();window->pads.set_map(window->controls.pad);
        window->actions=window->controls.win32_actions();
    }
    {
        char layout[32]{};size_t length=0;
        if(!getenv_s(&length,layout,sizeof(layout),"IVALICE_DEV_LAYOUT") && length>0)
            window->layout=viewer_layout::parse(layout);
    }
    {size_t length=0;char value[2]{};
     window->shop_panel=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_SHOP_PANEL") && length==2 && value[0]=='1';}
    {size_t length=0;char value[8]{};
     const bool set=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_PRESENT_ON_TIME") && length>0;
     window->present_on_time=viewer_pacing::present_on_time(set?value:nullptr);
     std::fprintf(stderr,"DEV_WINDOW_PRESENT_ON_TIME %s\n",window->present_on_time?"on":"off");}
    // Real screen pixels from here on: no bitmap stretching at 125%/150%
    // Windows scaling (dev_window_dpi_win32.hpp). Must precede the window.
    const char* awareness=viewer_dpi::make_aware();
    if(single_screen(window)){
        size_t wide_size=0;const bool wide=!getenv_s(&wide_size,nullptr,0,"IVALICE_DEV_WIDE") && wide_size>1;
        window->wide_mode=wide && window->layout.hud;
        window->hud.clan_side=window->wide_mode; // widescreen menus: the Clan Menu's clan page beside the play view
        if(window->wide_mode){ // Judge panel names: IVALICE_DEV_WIDE_ASSETS, else wide-assets.ivwa beside the game's folder
            char path[1024]{};size_t length=0;
            if(!getenv_s(&length,path,sizeof(path),"IVALICE_DEV_WIDE_ASSETS") && length>1)window->law_assets.load(path);
            if(!window->law_assets.ok()){
                wchar_t exe[1024]{};const DWORD n=GetModuleFileNameW(nullptr,exe,1024);
                std::wstring dir(exe,n<1024?n:0);dir=dir.substr(0,dir.find_last_of(L"/\\")+1);
                for(const wchar_t* rel:{L"wide-assets.ivwa",L"../wide-assets.ivwa"}){
                    const std::wstring w=dir+rel;char narrow[1024]{};
                    if(WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,narrow,sizeof(narrow),nullptr,nullptr)>0 && window->law_assets.load(narrow))break;
                }
            }
            std::fprintf(stderr,"DEV_WINDOW_LAW assets=%d icons=%d\n",window->law_assets.ok()?1:0,window->law_assets.icons.ok()?1:0);
            window->fitting.effect_texts=window->law_assets.effects.empty()?nullptr:&window->law_assets.effects;
            window->fitting.page_art=window->law_assets.page_art.ok()?&window->law_assets.page_art:nullptr; // the page's value digits
        }
        window->hint_until=std::chrono::steady_clock::now()+std::chrono::seconds(8);
    }
    window->place_path=placement_path(window->controls_path);
    const Placement place=choose_placement(window);
    window->dpi=place.dpi;
    // The menu bar adds to the window, never takes from the picture: the client
    // (game) area keeps exactly the size chosen (16:9 stays exact).
    window->menu=build_menu();
    window->handle=CreateWindowExW(0,type.lpszClassName,L"Project Ivalice - Native development",
        WS_OVERLAPPEDWINDOW,place.outer.x,place.outer.y,place.outer.w,place.outer.h,
        nullptr,window->menu,instance,window);
    if(!window->handle){if(window->menu)DestroyMenu(window->menu);delete window;return nullptr;}
    int width=place.w,height=place.h;
    const int landed=viewer_dpi::for_window(window->handle);
    if(landed!=window->dpi){ // a monitor other than planned (unusual): keep the proportions
        viewer_place::scale_client(width,height,window->dpi,landed,client_shape(window,window->dpi),client_shape(window,landed),width,height);
        window->dpi=landed;
    }
    fit_client(window->handle,width,height);
    record_normal(window,true);
    {
        RECT client{};GetClientRect(window->handle,&client);
        std::fprintf(stderr,"DEV_WINDOW_DPI awareness=%s dpi=%d place=%s at=%d,%d maximized=%d file=%s\n",awareness,window->dpi,place.source,
                     place.outer.x,place.outer.y,place.maximized?1:0,window->place_path.empty()?"none":"window.ini");
        if(single_screen(window))
            std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=single arrange=%s info=%d client=%ldx%ld dpi=%d\n",
                         viewer_layout::name(window->layout.arrange),window->layout.info?1:0,client.right,client.bottom,window->dpi);
        else std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=stacked client=%ldx%ld dpi=%d\n",client.right,client.bottom,window->dpi);
    }
    char sound[2]{};size_t length=0;
    if(!getenv_s(&length,nullptr,0,"IVALICE_DEV_WINDOW_AUDIO") && length==2 &&
       !getenv_s(&length,sound,sizeof(sound),"IVALICE_DEV_WINDOW_AUDIO") && sound[0]=='1')window->audio.enable(read_audio);
    window->pads.open();
    ShowWindow(window->handle,place.maximized?SW_MAXIMIZE:SW_SHOW);UpdateWindow(window->handle);SetForegroundWindow(window->handle);
    return window;
}
DevTouch dev_window_touch(const DevWindow* window){return window?window->touch.sample(window->frames):DevTouch{};}
int dev_window_poll(DevWindow* window,uint32_t* buttons){
    if(!window || !buttons)return 0;
    uint64_t measured=dev_perf_clock();
    auto now=std::chrono::steady_clock::now();
    if(now>=window->next_pump){
        pump(window);window->next_pump=now+std::chrono::milliseconds(4);
        check_quit_hold(window);
        if(!window->closing){
            poll_gamepads(window);
            // Keep the sound device fed between frames, so a slow frame does
            // not drain it. This only moves already-mixed host PCM.
            if(window->audio.enabled())window->audio.present(audio_audible(window));
            show_speed(window,now);
        }
    }
    if(window->closing){dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    // Only the 12 DS buttons reach the game; host-only bits (R3 info) never do.
    *buttons=window->held&viewer_pad::DS_BUTTON_MASK;
    for(unsigned bit=0;bit<12;++bit)if(window->frames<window->latch_until[bit])*buttons|=1u<<bit;
    dev_perf_add(DEV_PERF_WINDOW,measured);return 1;
}
unsigned dev_window_take_state_request(DevWindow* window){
    if(!window)return 0;
    const unsigned request=window->state_request;window->state_request=0;
    if(request)std::fprintf(stderr,"DEV_WINDOW_STATE_REQUEST action=%s frame=%llu\n",request==1?"save":"load",static_cast<unsigned long long>(window->frames));
    return request;
}
void dev_window_notice(DevWindow* window,const char* text){
    if(!window || !text)return;
    window->notice=viewer_controls::widen(text);
    // Long answers (why a state cannot load and how to continue) stay up long enough to read.
    window->notice_until=std::chrono::steady_clock::now()+std::chrono::milliseconds(std::max<long long>(2500,45LL*static_cast<long long>(window->notice.size())));
    if(window->handle)InvalidateRect(window->handle,nullptr,FALSE);
}
int dev_window_present(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame){
    return dev_window_present_wide(window,upper,lower,lower,256,nullptr,0,frame);
}
int dev_window_wide_hud(const DevWindow* window){
    return window && hud_mode(window) &&
           viewer_hud::moves_edge_cards(window->hud,window->layout.info,static_cast<int>(window->wide_w),merchant_layout(window));
}
void dev_window_guest_ram(DevWindow* window,const uint8_t* main_ram){if(window)window->guest_ram=main_ram;}
int dev_window_present_wide(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame){
    if(!window || !upper || !lower)return 0;uint64_t measured=dev_perf_clock();pump(window);check_quit_hold(window);if(window->closing){dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    std::memcpy(window->pixels.data(),upper,256u*192u*sizeof(uint32_t));
    std::memcpy(window->pixels.data()+256u*192u,lower,256u*192u*sizeof(uint32_t));
    if(window->wide_mode && window->title_crest.loaded()){ // title crest on/off, one line per change (diagnostic)
        const int shown=window->title_crest.present(upper,lower)?window->title_crest.fade:0;
        if((shown>0)!=(window->crest_logged>0))std::fprintf(stderr,"DEV_TITLE_CREST shown=%d fade=%d frame=%llu\n",shown>0?1:0,shown,static_cast<unsigned long long>(frame));
        window->crest_logged=shown;
    }
    // Widescreen prototype: only the battle HUD layout presents the wide frame.
    const bool wide=hud_mode(window) && lower_wide && lower_width>256u && lower_width<=448u;
    window->wide_w=wide?lower_width:256u;
    if(wide)std::memcpy(window->wide.data(),lower_wide,static_cast<size_t>(lower_width)*192u*sizeof(uint32_t));
    // Moved HUD pieces (runtime): click mapping, and the formation badge is
    // looked for at its moved place (the wide frame's left edge).
    viewer_hud::set_groups(window->ui,ui_groups,ui_count,wide?static_cast<int>(lower_width):256);
    if(window->shop_panel && hud_mode(window)){
        window->shop.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram);
        if(window->shop.active && window->shop.item.ok && !window->icon_memory.known(window->shop.item.id) &&
           window->icon_memory.learn(window->pixels.data()+256u*192u,window->law_assets.icons,window->shop.item.id))
            std::fprintf(stderr,"DEV_WINDOW_ICON item=%d palette=%d frame=%llu\n",window->shop.item.id,
                         window->icon_memory.get(window->shop.item.id),static_cast<unsigned long long>(frame));
        if(window->shop.active!=window->shop_logged){ // one line per Buy visit (diagnostic)
            window->shop_logged=window->shop.active;
            std::fprintf(stderr,"DEV_WINDOW_SHOP active=%d ram=%d item=%d id=%d names=%d frame=%llu\n",window->shop.active?1:0,window->guest_ram?1:0,
                         window->shop.item.ok?1:0,window->shop.item.id,window->shop.item_names?1:0,static_cast<unsigned long long>(frame));
        }
        window->fitting.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram);
        if(window->fitting.active && window->fitting.unit.ok && window->law_assets.icons.ok() &&
           window->icon_memory.learn_menu(window->pixels.data(),window->law_assets.icons,window->fitting.unit.equipment.data(),viewer_fitting_room::equipment_slots)>0)
            std::fprintf(stderr,"DEV_WINDOW_ICON unit_info frame=%llu\n",static_cast<unsigned long long>(frame));
        const int fit=window->fitting.active?static_cast<int>(window->fitting.step):-1;
        if(fit!=window->fitting_logged){ // one line per fitting-room step change (diagnostic)
            window->fitting_logged=fit;
            std::fprintf(stderr,"DEV_WINDOW_FITTING active=%d step=%d unit=%d names=%d frame=%llu\n",fit>=0?1:0,fit,
                         window->fitting.unit.ok?window->fitting.unit.name_id:0,window->fitting.unit_names?1:0,static_cast<unsigned long long>(frame));
        }
    }
    if(hud_mode(window))window->hud.update(window->pixels.data(),window->pixels.data()+256u*192u,
                                           window->ui.n?window->wide.data():nullptr,static_cast<int>(window->wide_w)); // host pixels only
    {   // v0.4 Judge card: one slide step per game frame toward open or away (never moves the battlefield).
        const bool open=hud_mode(window) && (window->law_open || window->hud.law_auto>0) && !window->layout.info &&
                        window->hud.page==viewer_hud::Page::battle;
        if(open && window->law_slide<viewer_hud::law_slide_frames)++window->law_slide;
        else if(!open && window->law_slide>0)--window->law_slide;
        // v0.4 battle Unit Info panel: slides in from the left (and back out); the field stays put.
        const bool page=hud_mode(window) && window->shop_panel && window->fitting.active && window->wide_w>viewer_hud::screen_w &&
                        viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w));
        window->bpage.step(page,window->fitting.fade,viewer_hud::law_slide_frames);
    }
    if(window->wide_mode && window->law_assets.ok() && window->guest_ram && window->hud.page==viewer_hud::Page::battle){
        const viewer_shop::Ram r{window->guest_ram};
        if(!viewer_shop::charset_ok(r,window->law_charset))window->law_charset=viewer_shop::find_charset(r);
        window->law=viewer_law::read(r,window->law_charset,window->law_assets);
        if(window->law.ok!=window->law_logged){ // one line when the panel's content becomes readable (diagnostic)
            window->law_logged=window->law.ok;
            std::fprintf(stderr,"DEV_WINDOW_LAW ok=%d forbidden=%d privilege=%d frame=%llu\n",window->law.ok?1:0,
                         window->law.forbidden,window->law.privilege,static_cast<unsigned long long>(frame));
        }
    }else window->law.ok=false;
    // A loaded save state (F8) moves the frame number back. Short-tap latches set at
    // later frames would keep those DS buttons pressed until the count caught up again
    // (tens of seconds of A/B/X/directions held). Drop them.
    if(frame<window->frames){for(auto& until:window->latch_until)until=0;window->touch.rewind();}
    window->frames=frame;
    // Limit only the viewer to approximately real-time; guest/device clocks
    // and headless runs retain their existing behavior.
    auto pace=[window](){
        auto before=std::chrono::steady_clock::now();
        auto due=window->pacing.deadline(window->frames,before);
        if(before<due){window->wait.until(due);auto after=std::chrono::steady_clock::now();
            dev_perf_pacing(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count()),
                            static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(due-before).count()));}
    };
    if(window->present_on_time){
        // Same schedule (Pacer::deadline of this frame); only the order changes: the frame
        // is shown at its slot instead of as soon as emulation finished. The wait is not
        // counted as window time.
        dev_perf_add(DEV_PERF_WINDOW,measured);
        pace();
        measured=dev_perf_clock();
        InvalidateRect(window->handle,nullptr,FALSE);UpdateWindow(window->handle);
        dev_perf_add(DEV_PERF_WINDOW,measured);
        if(window->audio.enabled())window->audio.present(audio_audible(window));
        return 1;
    }
    InvalidateRect(window->handle,nullptr,FALSE);UpdateWindow(window->handle);
    dev_perf_add(DEV_PERF_WINDOW,measured);
    if(window->audio.enabled())window->audio.present(audio_audible(window));
    pace();
    return 1;
}
void dev_window_destroy(DevWindow* window){
    if(!window)return;
    std::fprintf(stderr,"DEV_WINDOW_PACING close frames=%llu dropped_debt=%llu wait=%s\n",
                 static_cast<unsigned long long>(window->frames),static_cast<unsigned long long>(window->pacing.rebases),window->wait.name());
    save_placement(window);
    if(IsWindow(window->handle))DestroyWindow(window->handle);release_backing(window);delete window;
}
