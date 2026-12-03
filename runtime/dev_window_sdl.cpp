/* Original optional SDL2 development display/input adapter. Guest state is
 * accessed only from the runner thread, including audio reads.
 *
 * Host-side behavior follows the Windows viewer (dev_window_win32.cpp) through
 * the same portable pieces:
 *   pacing    viewer_pacing::Pacer (real time; debt after a slow stretch is
 *             dropped, never caught up; only held Tab runs faster)
 *   sound     viewer_audio::Playback (WSOLA stretch + tempo governor), here
 *             with an SDL queue as its output device instead of WASAPI
 *   gamepad   face buttons by position, as viewer_pad maps XInput/DualSense:
 *             bottom A, right B, left Y, top X; left stick also moves
 *   title     viewer_speed readout (fps and % of DS speed)
 * None of this reads or writes guest state; headless runs never create it. */
#include "dev_window.h"
#include "dev_window_touch.hpp"
#include "dev_window_audio.hpp"
#include "dev_window_gamepad.hpp"
#include "dev_window_pacing.hpp"
#include "dev_window_speed.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_controls.hpp"
#include "dev_input.h"
#include "dev_perf.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace viewer_sdl {
bool enabled(const char* name) {
    const char* value=std::getenv(name);
    return value && value[0]=='1' && !value[1];
}

using Clock=std::chrono::steady_clock;
using Pacing=viewer_pacing::Pacer<Clock>;

// Output device for the shared Playback, with the WasapiOutput interface.
// SDL consumes copies from its own queue; it never calls into guest state.
class SdlOutput {
public:
    SDL_AudioDeviceID device=0;
    bool initialized=false;
    SdlOutput()=default;
    SdlOutput(const SdlOutput&)=delete;
    SdlOutput& operator=(const SdlOutput&)=delete;
    ~SdlOutput() {shutdown();}
    HRESULT open(const WAVEFORMATEX& format,UINT32& capacity) {
        close();
        if(!initialized) {
            if(SDL_InitSubSystem(SDL_INIT_AUDIO)!=0) {waiting();return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);}
            initialized=true;
        }
        SDL_AudioSpec wanted{};
        wanted.freq=static_cast<int>(format.nSamplesPerSec);wanted.format=AUDIO_S16SYS;
        wanted.channels=static_cast<Uint8>(format.nChannels);wanted.samples=512;
        // No callback and no allowed changes: SDL converts to the hardware format.
        device=SDL_OpenAudioDevice(nullptr,0,&wanted,nullptr,0);
        // Not found: Playback retries the default output once a second.
        if(!device) {waiting();return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);}
        reported=false;
        capacity=format.nSamplesPerSec/5; // 200 ms, like the WASAPI endpoint
        return S_OK;
    }
    HRESULT padding(UINT32& frames) {
        // A removed output (headphones unplugged) reports STOPPED; Playback
        // then closes it and reopens the current default output.
        if(!device || SDL_GetAudioDeviceStatus(device)==SDL_AUDIO_STOPPED)return AUDCLNT_E_DEVICE_INVALIDATED;
        frames=SDL_GetQueuedAudioSize(device)/4;
        return S_OK;
    }
    HRESULT write(const int16_t* stereo,UINT32 frames) {
        return device && SDL_QueueAudio(device,stereo,frames*4)==0?S_OK:E_FAIL;
    }
    HRESULT start() {if(!device)return E_FAIL;SDL_PauseAudioDevice(device,0);return S_OK;}
    HRESULT clear() {
        if(device) {SDL_PauseAudioDevice(device,1);SDL_ClearQueuedAudio(device);}
        return S_OK;
    }
    void close() {if(device)SDL_CloseAudioDevice(device);device=0;}
    void shutdown() {
        close();
        if(initialized)SDL_QuitSubSystem(SDL_INIT_AUDIO);
        initialized=false;
    }
private:
    bool reported=false;
    void waiting() {
        if(!reported)std::fprintf(stderr,"DEV_WINDOW_AUDIO waiting for output: %s\n",SDL_GetError());
        reported=true;
    }
};

// SDL names face buttons by Xbox position (A bottom, B right, X left, Y top),
// also for DualSense and the Steam virtual pad. They become position bits
// (viewer_pad::PAD_*); the PadMap then gives DS buttons, by default with X on
// top and Y on the left exactly as viewer_pad::xinput_to_ds does.
uint32_t controller_button(Uint8 button) {
    switch(button) {
    case SDL_CONTROLLER_BUTTON_A:return viewer_pad::PAD_CROSS;
    case SDL_CONTROLLER_BUTTON_B:return viewer_pad::PAD_CIRCLE;
    case SDL_CONTROLLER_BUTTON_X:return viewer_pad::PAD_SQUARE;
    case SDL_CONTROLLER_BUTTON_Y:return viewer_pad::PAD_TRIANGLE;
    case SDL_CONTROLLER_BUTTON_BACK:return viewer_pad::PAD_CREATE;
    case SDL_CONTROLLER_BUTTON_START:return viewer_pad::PAD_OPTIONS;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:return viewer_pad::PAD_RIGHT;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:return viewer_pad::PAD_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:return viewer_pad::PAD_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:return viewer_pad::PAD_DOWN;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:return viewer_pad::PAD_L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:return viewer_pad::PAD_R1;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK:return viewer_pad::PAD_R3; // host only (info)
    case SDL_CONTROLLER_BUTTON_LEFTSTICK:return viewer_pad::PAD_L3;  // host only (objective panel)
    default:return 0;
    }
}
struct Controller {
    SDL_GameController* handle=nullptr;
    SDL_JoystickID id=-1;
    uint32_t buttons=0; // viewer_pad::PAD_* position bits (triggers as L2/R2)
    uint32_t stick=0;   // left stick as D-pad bits (with hysteresis)
    int x=0,y=0;        // left stick, -128..127, +y down
};
} // namespace

using namespace viewer_sdl;

struct DevWindow {
    SDL_Window* handle=nullptr;
    SDL_Renderer* renderer=nullptr;
    SDL_Texture* texture=nullptr;
    bool initialized=false,closing=false,focused=false,minimized=false;
    uint32_t held=0;
    std::array<bool,SDL_NUM_SCANCODES> down{};
    uint64_t frames=0;
    ViewerTouch touch;
    std::array<uint64_t,12> latch_until{};
    std::vector<Controller> controllers;
    std::array<uint32_t,256*384> pixels{};
    Pacing pacing;
    bool present_on_time=true; // viewer_pacing::present_on_time (IVALICE_DEV_PRESENT_ON_TIME=0: off)
    SdlOutput sound_device; // declared before audio: destroyed after it
    viewer_audio::Playback<SdlOutput> audio{sound_device};
    viewer_speed::Meter<> speed;
    Clock::time_point next_pump{};
    // Presentation only (IVALICE_DEV_LAYOUT). Stacked keeps the original window.
    viewer_layout::Options layout{};
    bool fullscreen=false;
    viewer_hud::Tracker hud; // battle HUD page detection (single-hud only)
    bool law_open=false;     // objective/law panel (J / L3 / helm click)
    SDL_Texture* queue_texture=nullptr; // queue sprites side by side (alpha), rebuilt on change
    uint64_t queue_version=~0ull;
    std::array<SDL_Rect,4> queue_src{};
    // Player controls (IVALICE_DEV_CONTROLS file, else the built-in map) and
    // "hold Esc to quit" (dev_window_controls.hpp).
    std::array<uint32_t,512> keys=viewer_controls::Map{}.sdl_table();
    // Save states (F5 / F8 unless changed): taken by the runtime between turns; its answer
    // is shown in the window title for a moment (SDL draws no text here).
    std::array<uint8_t,512> actions=viewer_controls::Map{}.sdl_actions();
    unsigned state_request=0;
    Clock::time_point notice_until{};
    viewer_pad::PadMap pad_map{};
    viewer_controls::QuitHold<Clock> quit_hold;
    std::string title; // window title while Esc is not held
};

namespace {
constexpr Uint32 subsystems=SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER;
bool single_screen(const DevWindow* window) {return window->layout.mode==viewer_layout::Mode::single;}
bool hud_mode(const DevWindow* window) {return single_screen(window) && window->layout.hud;}
// Layout in renderer output pixels (they differ from window units on HiDPI).
viewer_hud::Plan hud_plan(DevWindow* window,int& out_w,int& out_h) {
    out_w=out_h=0;
    if(SDL_GetRendererOutputSize(window->renderer,&out_w,&out_h)!=0)out_w=out_h=0;
    if(hud_mode(window))return viewer_hud::plan(out_w,out_h,window->hud,window->layout.info,window->law_open);
    viewer_hud::Plan plan;
    plan.base=viewer_layout::plan(out_w,out_h,window->layout.arrange,window->layout.info);
    return plan;
}
// Window-unit mouse position -> 256x384 stacked pair (lower screen y 192..383).
void single_point(DevWindow* window,int x,int y,int& sx,int& sy) {
    int out_w=0,out_h=0,win_w=0,win_h=0;
    const viewer_hud::Plan plan=hud_plan(window,out_w,out_h);
    SDL_GetWindowSize(window->handle,&win_w,&win_h);
    if(win_w>0 && win_h>0) {
        x=static_cast<int>(static_cast<int64_t>(x)*out_w/win_w);
        y=static_cast<int>(static_cast<int64_t>(y)*out_h/win_h);
    }
    const viewer_layout::Point point=viewer_hud::to_stacked(plan,x,y);
    sx=point.x;sy=point.y;
}
bool recreate_texture(DevWindow* window) {
    SDL_Texture* replacement=SDL_CreateTexture(window->renderer,SDL_PIXELFORMAT_RGB888,
        SDL_TEXTUREACCESS_STREAMING,256,384);
    if(!replacement)return false;
    SDL_SetTextureBlendMode(replacement,SDL_BLENDMODE_NONE);
    if(SDL_UpdateTexture(replacement,nullptr,window->pixels.data(),256*4)!=0) {
        SDL_DestroyTexture(replacement);return false;
    }
    if(window->texture)SDL_DestroyTexture(window->texture);
    window->texture=replacement;
    if(window->queue_texture){SDL_DestroyTexture(window->queue_texture);window->queue_texture=nullptr;}
    window->queue_version=~0ull; // renderer reset: rebuild the queue texture too
    return true;
}
// Queue sprites side by side in one small RGBA texture (transparent = alpha 0).
bool update_queue_texture(DevWindow* window) {
    const viewer_hud::Queue& q=window->hud.queue;
    if(window->queue_version==window->hud.version && window->queue_texture)return true;
    window->queue_version=window->hud.version;
    if(window->queue_texture){SDL_DestroyTexture(window->queue_texture);window->queue_texture=nullptr;}
    int w=0,h=1;
    for(int i=0;i<q.count;++i){w+=q.slot[static_cast<size_t>(i)].w;h=std::max(h,q.slot[static_cast<size_t>(i)].h);}
    if(w<=0)return true;
    std::vector<uint32_t> rgba(static_cast<size_t>(w)*h,0);
    int x0=0;
    for(int i=0;i<q.count;++i){
        const viewer_hud::Sprite& sp=q.slot[static_cast<size_t>(i)];
        for(int y=0;y<sp.h;++y)for(int x=0;x<sp.w;++x){
            const uint32_t v=sp.get(x,y);
            if(v)rgba[static_cast<size_t>(y)*w+x0+x]=v; // 0xAARRGGBB, alpha 255
        }
        window->queue_src[static_cast<size_t>(i)]={x0,0,sp.w,sp.h};
        x0+=sp.w;
    }
    window->queue_texture=SDL_CreateTexture(window->renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STATIC,w,h);
    if(!window->queue_texture)return false;
    SDL_SetTextureBlendMode(window->queue_texture,SDL_BLENDMODE_BLEND);
    return SDL_UpdateTexture(window->queue_texture,nullptr,rgba.data(),w*4)==0;
}
// Window-unit mouse position -> renderer output pixels.
void output_point(DevWindow* window,int& x,int& y) {
    int out_w=0,out_h=0,win_w=0,win_h=0;
    if(SDL_GetRendererOutputSize(window->renderer,&out_w,&out_h)!=0)return;
    SDL_GetWindowSize(window->handle,&win_w,&win_h);
    if(win_w>0 && win_h>0) {
        x=static_cast<int>(static_cast<int64_t>(x)*out_w/win_w);
        y=static_cast<int>(static_cast<int64_t>(y)*out_h/win_h);
    }
}
bool viewer_active(const DevWindow* window) {return window->focused && !window->minimized;}
bool audio_audible(const DevWindow* window) {
    return viewer_active(window) && window->pacing.mode!=Pacing::Mode::fast_forward;
}
// Keyboard and gamepads merge into one held mask. A newly pressed button is
// latched for three frames so a short tap is never missed by the guest.
void update_buttons(DevWindow* window) {
    uint32_t held=0;
    if(viewer_active(window)) {
        for(unsigned i=0;i<window->down.size();++i)
            if(window->down[i] && i<window->keys.size())held|=window->keys[i];
        for(const auto& controller:window->controllers)held|=window->pad_map.apply(controller.buttons)|controller.stick;
    }
    const uint32_t pressed=held&~window->held;
    window->held=held;
    // Host-only pad button (right stick click); removed before the game sees buttons.
    if((pressed&viewer_pad::VIEWER_HOST_INFO) && single_screen(window))window->layout.info=!window->layout.info;
    for(unsigned bit=0;bit<12;++bit)
        if(pressed&(1u<<bit))window->latch_until[bit]=window->frames+3;
}
void clear_input(DevWindow* window) {
    window->held=0;window->down.fill(false);window->latch_until.fill(0);
    if(window->quit_hold.held){window->quit_hold.release();SDL_SetWindowTitle(window->handle,window->title.c_str());}
    window->touch.cancel();
    for(auto& controller:window->controllers)controller.buttons=controller.stick=0;
    window->pacing.release();window->audio.suspend();
}
void add_controller(DevWindow* window,int index) {
    if(!SDL_IsGameController(index))return;
    const SDL_JoystickID id=SDL_JoystickGetDeviceInstanceID(index);
    for(const auto& controller:window->controllers)if(controller.id==id)return;
    if(SDL_GameController* handle=SDL_GameControllerOpen(index))
        window->controllers.push_back({handle,id,0});
}
void close_window(DevWindow* window) {window->closing=true;window->audio.suspend();}
void handle_event(DevWindow* window,const SDL_Event& event) {
    const Uint32 id=SDL_GetWindowID(window->handle);
    switch(event.type) {
    case SDL_QUIT:close_window(window);break;
    case SDL_RENDER_DEVICE_RESET:
        if(!recreate_texture(window)) {
            std::fprintf(stderr,"DEV_WINDOW renderer reset failed: %s\n",SDL_GetError());
            close_window(window);
        }
        break;
    case SDL_WINDOWEVENT:
        if(event.window.windowID!=id)break;
        switch(event.window.event) {
        case SDL_WINDOWEVENT_CLOSE:close_window(window);break;
        case SDL_WINDOWEVENT_FOCUS_GAINED:window->focused=true;break;
        case SDL_WINDOWEVENT_FOCUS_LOST:window->focused=false;clear_input(window);break;
        case SDL_WINDOWEVENT_LEAVE:
            if(window->touch.held)window->touch.cancel();
            break;
        case SDL_WINDOWEVENT_MINIMIZED:window->minimized=true;clear_input(window);break;
        case SDL_WINDOWEVENT_RESTORED:window->minimized=false;break;
        default:break;
        }
        break;
    case SDL_MOUSEBUTTONDOWN:case SDL_MOUSEBUTTONUP:
        if(event.button.windowID!=id || event.button.button!=SDL_BUTTON_LEFT)break;
    {
        // Stacked: SDL_RenderSetLogicalSize transforms mouse events to our 256x384 pair.
        // Single: map through the layout (no logical size is set).
        int x=event.button.x,y=event.button.y;
        if(event.type==SDL_MOUSEBUTTONDOWN && hud_mode(window) && window->focused) {
            int hx=x,hy=y,ow=0,oh=0;output_point(window,hx,hy);
            if(hud_plan(window,ow,oh).helm.contains(hx,hy)) { // helm plate: HUD button, not a tap
                window->law_open=!window->law_open;window->hud.law_auto=0;break;
            }
        }
        if(single_screen(window))single_point(window,event.button.x,event.button.y,x,y);
        if(event.type==SDL_MOUSEBUTTONDOWN){
            if(viewer_active(window))
                window->touch.press(x,y,window->frames);
        }else{
            window->touch.move(x,y);
            window->touch.release();
        }
        break;
    }
    case SDL_MOUSEMOTION:
        if(event.motion.windowID==id) {
            int x=event.motion.x,y=event.motion.y;
            if(single_screen(window))single_point(window,event.motion.x,event.motion.y,x,y);
            window->touch.move(x,y);
        }
        break;
    case SDL_KEYDOWN:case SDL_KEYUP: {
        if(event.key.windowID!=id)break;
        const bool down=event.type==SDL_KEYDOWN;
        const SDL_Scancode code=event.key.keysym.scancode;
        if(down && (!viewer_active(window) || event.key.repeat))break;
        if(code==SDL_SCANCODE_TAB) {
            if(down) {window->audio.suspend();window->pacing.press();}
            else window->pacing.release();
        } else if(code==SDL_SCANCODE_ESCAPE) {
            // Esc must be held (QuitHold, about 1.5 s); a short press does nothing.
            if(down) {
                window->quit_hold.press(Clock::now());
                SDL_SetWindowTitle(window->handle,(std::string("Project Ivalice - ")+viewer_controls::quit_hold_text()).c_str());
            } else if(window->quit_hold.held) {
                window->quit_hold.release();SDL_SetWindowTitle(window->handle,window->title.c_str());
            }
        } else if(hud_mode(window) && down && code==SDL_SCANCODE_J) {
            window->law_open=!window->law_open;window->hud.law_auto=0;
        } else if(single_screen(window) && down && code==SDL_SCANCODE_I) {
            window->layout.info=!window->layout.info;
        } else if(single_screen(window) && !window->layout.hud && down && code==SDL_SCANCODE_F2) {
            window->layout.arrange=viewer_layout::next(window->layout.arrange);
            if(window->layout.arrange!=viewer_layout::Arrange::overlay)window->layout.info=true;
            std::fprintf(stderr,"DEV_WINDOW_LAYOUT arrange=%s\n",viewer_layout::name(window->layout.arrange));
        } else if(single_screen(window) && down && code==SDL_SCANCODE_F11) {
            window->fullscreen=!window->fullscreen;
            SDL_SetWindowFullscreen(window->handle,window->fullscreen?SDL_WINDOW_FULLSCREEN_DESKTOP:0);
        } else if(code>=0 && static_cast<unsigned>(code)<window->actions.size() && window->actions[static_cast<unsigned>(code)]) {
            if(down)window->state_request=window->actions[static_cast<unsigned>(code)];
        } else if(code>=0 && code<SDL_NUM_SCANCODES) {
            window->down[static_cast<unsigned>(code)]=down;update_buttons(window);
        }
        break;
    }
    case SDL_CONTROLLERDEVICEADDED:add_controller(window,event.cdevice.which);break;
    case SDL_CONTROLLERDEVICEREMOVED:
        for(auto item=window->controllers.begin();item!=window->controllers.end();++item) {
            if(item->id==event.cdevice.which) {
                if(item->handle)SDL_GameControllerClose(item->handle);
                window->controllers.erase(item);
                update_buttons(window);break;
            }
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:case SDL_CONTROLLERBUTTONUP:
        for(auto& controller:window->controllers)if(controller.id==event.cbutton.which) {
            const uint32_t bit=controller_button(event.cbutton.button);
            if(event.type==SDL_CONTROLLERBUTTONUP)controller.buttons&=~bit;
            else if(viewer_active(window))controller.buttons|=bit;
            update_buttons(window);break;
        }
        break;
    case SDL_CONTROLLERAXISMOTION:
        for(auto& controller:window->controllers)if(controller.id==event.caxis.which) {
            const int value=event.caxis.value/256; // -128..127; SDL +y is down
            if(event.caxis.axis==SDL_CONTROLLER_AXIS_TRIGGERLEFT || event.caxis.axis==SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                // Triggers (0..32767) count as L2/R2 past XInput's threshold (30 of 255).
                const uint32_t bit=event.caxis.axis==SDL_CONTROLLER_AXIS_TRIGGERLEFT?viewer_pad::PAD_L2:viewer_pad::PAD_R2;
                if(event.caxis.value>30*128 && viewer_active(window))controller.buttons|=bit;
                else controller.buttons&=~bit;
                update_buttons(window);break;
            }
            if(event.caxis.axis==SDL_CONTROLLER_AXIS_LEFTX)controller.x=value;
            else if(event.caxis.axis==SDL_CONTROLLER_AXIS_LEFTY)controller.y=value;
            else break;
            controller.stick=viewer_active(window)?viewer_pad::stick_dpad(controller.x,controller.y,controller.stick):0;
            update_buttons(window);break;
        }
        break;
    default:break;
    }
}
void pump(DevWindow* window) {
    SDL_Event event{};
    while(SDL_PollEvent(&event))handle_event(window,event);
}
// Held Esc: once due, end the session exactly as closing the window does.
void check_quit_hold(DevWindow* window) {
    if(window->closing || !window->quit_hold.due(Clock::now()))return;
    std::fprintf(stderr,"DEV_WINDOW_QUIT esc_held frame=%llu\n",static_cast<unsigned long long>(window->frames));
    window->quit_hold.release();
    close_window(window);
}
// Title bar speed readout, refreshed about twice a second from the regular
// input poll (so it also falls during a long stalled frame).
void show_speed(DevWindow* window,Clock::time_point now) {
    viewer_speed::Reading reading;
    if(!window->speed.sample(window->frames,now,reading))return;
    if(window->quit_hold.held)return; // the title says "Keep holding Esc to quit"
    if(now<window->notice_until)return; // the title shows the save-state answer
    char title[128];
    if(viewer_speed::format_title(title,sizeof(title),reading,window->pacing.mode==Pacing::Mode::fast_forward)>0)
        SDL_SetWindowTitle(window->handle,title);
}
// While Esc is held: a gold-framed bar over the play view fills up (SDL has no
// text here; the window title says "Keep holding Esc to quit").
void draw_quit_hold(DevWindow* window,int x,int y,int w,int h) {
    if(!window->quit_hold.held || w<=0 || h<=0)return;
    const double progress=window->quit_hold.progress(Clock::now());
    const int bw=w*3/5,bh=std::max(4,h/24),b=std::max(1,h/200);
    const SDL_Rect frame{x+(w-bw)/2-b,y+h*3/4-b,bw+2*b,bh+2*b},track{x+(w-bw)/2,y+h*3/4,bw,bh};
    const SDL_Rect done{track.x,track.y,static_cast<int>(bw*progress),bh};
    SDL_SetRenderDrawColor(window->renderer,200,170,90,255);SDL_RenderFillRect(window->renderer,&frame);
    SDL_SetRenderDrawColor(window->renderer,20,24,36,255);SDL_RenderFillRect(window->renderer,&track);
    SDL_SetRenderDrawColor(window->renderer,200,170,90,255);if(done.w>0)SDL_RenderFillRect(window->renderer,&done);
}
bool render_frame(DevWindow* window) {
    if(SDL_UpdateTexture(window->texture,nullptr,window->pixels.data(),256*4)!=0)return false;
    // One backbuffer composition, then one presentation; no visible erase.
    SDL_SetRenderDrawColor(window->renderer,0,0,0,255);
    if(SDL_RenderClear(window->renderer)!=0)return false;
    if(!single_screen(window)) { // stacked: logical 256x384 units
        if(SDL_RenderCopy(window->renderer,window->texture,nullptr,nullptr)!=0)return false;
        draw_quit_hold(window,0,192,256,192);
        return true;
    }
    // Single screen: lower (play view) as main, upper as info; same texture.
    int out_w=0,out_h=0;
    const viewer_hud::Plan hud=hud_plan(window,out_w,out_h);
    const viewer_layout::Plan& plan=hud.base;
    const SDL_Rect upper{0,0,256,192},lower{0,192,256,192};
    const SDL_Rect main_view{plan.main.x,plan.main.y,plan.main.w,plan.main.h};
    if(plan.main.w>0 && SDL_RenderCopy(window->renderer,window->texture,&lower,&main_view)!=0)return false;
    auto part=[&](const viewer_layout::Rect& from,const viewer_layout::Rect& to) {
        if(to.w<=0 || to.h<=0)return true;
        const SDL_Rect src{from.x,from.y,from.w,from.h},dst{to.x,to.y,to.w,to.h}; // upper screen = texture rows 0..191
        return SDL_RenderCopy(window->renderer,window->texture,&src,&dst)==0;
    };
    // Battle HUD: lip, gold marker, helm plate (new art on the DS grid), then
    // the queue sprites on the lip, then the objective/law panel.
    viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb) {
        const SDL_Rect box{r.x,r.y,r.w,r.h};
        SDL_SetRenderDrawColor(window->renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);
        SDL_RenderFillRect(window->renderer,&box);
    });
    if(hud.queue && update_queue_texture(window) && window->queue_texture) {
        for(int i=0;i<window->hud.queue.count;++i) {
            const SDL_Rect& src=window->queue_src[static_cast<size_t>(i)];
            const SDL_Rect dst{hud.place[static_cast<size_t>(i)].x,hud.place[static_cast<size_t>(i)].y,src.w*hud.mini,src.h*hud.mini};
            if(SDL_RenderCopy(window->renderer,window->queue_texture,&src,&dst)!=0)return false;
        }
    }
    for(size_t i=0;i<hud.chip_dst.size();++i) {
        // Weakness fields (the game's own label and icons) beside the damage preview.
        const viewer_layout::Rect& d=hud.chip_dst[i];
        if(d.w<=0)continue;
        const int b=std::max(1,out_h/600);
        const SDL_Rect frame{d.x-b,d.y-b,d.w+2*b,d.h+2*b};
        SDL_SetRenderDrawColor(window->renderer,0x0c,0x1c,0x2c,255);SDL_RenderFillRect(window->renderer,&frame);
        if(!part(hud.chip_src[i],d))return false;
    }
    if(hud.law.w>0) {
        const int b=std::max(2,out_h/400);
        // SDL keeps the game's law header (the drawn Judge panel is Windows-only for now), at its own 4:1 shape.
        const viewer_layout::Rect crop{hud.law.x,hud.law.y,hud.law.w,hud.law.w*viewer_hud::src_header.h/viewer_hud::screen_w};
        const SDL_Rect frame{crop.x-b,crop.y-b,crop.w+2*b,crop.h+2*b};
        SDL_SetRenderDrawColor(window->renderer,200,170,90,255);SDL_RenderFillRect(window->renderer,&frame);
        if(!part(viewer_hud::src_header,crop))return false;
    }
    if(hud.side.w>0) {
        // Inspect / item details beside the play view.
        const int b=std::max(2,out_h/400);
        const SDL_Rect frame{hud.side.x-b,hud.side.y-b,hud.side.w+2*b,hud.side.h+2*b};
        SDL_SetRenderDrawColor(window->renderer,200,170,90,255);SDL_RenderFillRect(window->renderer,&frame);
        if(!part({0,0,256,192},hud.side))return false;
    }
    if(plan.info.w>0) {
        if(plan.info_on_top) {
            const int b=std::max(2,out_h/400);
            const SDL_Rect frame{plan.info.x-b,plan.info.y-b,plan.info.w+2*b,plan.info.h+2*b};
            SDL_SetRenderDrawColor(window->renderer,200,170,90,255);
            SDL_RenderFillRect(window->renderer,&frame);
        }
        const SDL_Rect info{plan.info.x,plan.info.y,plan.info.w,plan.info.h};
        if(SDL_RenderCopy(window->renderer,window->texture,&upper,&info)!=0)return false;
    }
    if(plan.reserved.w>16 && plan.reserved.h>16) {
        const SDL_Rect box{plan.reserved.x+8,plan.reserved.y+8,plan.reserved.w-16,plan.reserved.h-16};
        SDL_SetRenderDrawColor(window->renderer,60,80,110,255);
        SDL_RenderDrawRect(window->renderer,&box);
    }
    draw_quit_hold(window,plan.main.x,plan.main.y,plan.main.w,plan.main.h);
    return true;
}
} // namespace

int dev_window_requested() {return enabled("IVALICE_DEV_WINDOW");}
DevWindow* dev_window_create(DevWindowReadAudio callback) {
    // SteamOS exposes the built-in controls through Steam's virtual gamepad.
    // This default is local to this process and preserves an explicit override.
    SDL_setenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD","1",0);
    auto* window=new DevWindow;
    if(SDL_InitSubSystem(subsystems)!=0) {delete window;return nullptr;}
    window->initialized=true;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"0");
    window->layout=viewer_layout::parse(std::getenv("IVALICE_DEV_LAYOUT"));
    int width=512,height=768;
    if(single_screen(window)) {
        SDL_Rect usable{0,0,1280,880};
        if(SDL_GetDisplayUsableBounds(0,&usable)!=0)usable={0,0,1280,880};
        viewer_layout::initial_size(usable.w,usable.h,width,height);
        std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=single arrange=%s info=%d client=%dx%d\n",
                     viewer_layout::name(window->layout.arrange),window->layout.info?1:0,width,height);
    }
    // SDL has no text drawing here; the single-screen hint goes in the title.
    {
        const viewer_controls::Map controls=viewer_controls::load_from_environment();
        window->keys=controls.sdl_table();window->pad_map=controls.pad;window->actions=controls.sdl_actions();
    }
    window->title=single_screen(window)?"Project Ivalice - I / R3: Info   F2: layout   F11: full screen   Hold Esc: quit"
        :"Project Ivalice - Native development";
    window->handle=SDL_CreateWindow(window->title.c_str(),SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,width,height,SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(window->handle) {
        window->renderer=SDL_CreateRenderer(window->handle,-1,SDL_RENDERER_ACCELERATED);
        if(!window->renderer)window->renderer=SDL_CreateRenderer(window->handle,-1,SDL_RENDERER_SOFTWARE);
    }
    if(window->renderer && (single_screen(window) || SDL_RenderSetLogicalSize(window->renderer,256,384)==0))
        recreate_texture(window);
    if(!window->texture) {
        std::fprintf(stderr,"DEV_WINDOW create failed: %s\n",SDL_GetError());
        dev_window_destroy(window);return nullptr;
    }
    window->focused=(SDL_GetWindowFlags(window->handle)&SDL_WINDOW_INPUT_FOCUS)!=0;
    for(int index=0;index<SDL_NumJoysticks();++index)add_controller(window,index);
    if(enabled("IVALICE_DEV_WINDOW_AUDIO"))window->audio.enable(callback);
    window->present_on_time=viewer_pacing::present_on_time(std::getenv("IVALICE_DEV_PRESENT_ON_TIME"));
    std::fprintf(stderr,"DEV_WINDOW_PRESENT_ON_TIME %s\n",window->present_on_time?"on":"off");
    return window;
}
int dev_window_poll(DevWindow* window,uint32_t* buttons) {
    if(!window || !buttons)return 0;
    const uint64_t measured=dev_perf_clock();
    const auto now=Clock::now();
    if(now>=window->next_pump) {
        pump(window);window->next_pump=now+std::chrono::milliseconds(4);
        check_quit_hold(window);
        if(!window->closing) {
            // Keep the sound device fed between frames, so a slow frame does
            // not drain it. This only moves already-mixed host PCM.
            if(window->audio.enabled())window->audio.present(audio_audible(window));
            show_speed(window,now);
        }
    }
    if(window->closing) {dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    // Only the 12 DS buttons reach the game; host-only bits (R3 info) never do.
    *buttons=window->held&viewer_pad::DS_BUTTON_MASK;
    for(unsigned bit=0;bit<12;++bit)
        if(window->frames<window->latch_until[bit])*buttons|=1u<<bit;
    dev_perf_add(DEV_PERF_WINDOW,measured);
    return 1;
}
DevTouch dev_window_touch(const DevWindow* window) {
    return window?window->touch.sample(window->frames):DevTouch{};
}
// Widescreen prototype: the SDL viewer presents the native lower screen for now.
int dev_window_present_wide(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t*,unsigned,const int*,unsigned,uint64_t frame) {
    return dev_window_present(window,upper,lower,frame);
}
int dev_window_wide_hud(const DevWindow*) {return 0;}
void dev_window_guest_ram(DevWindow*,const uint8_t*) {}
unsigned dev_window_take_state_request(DevWindow* window) {
    if(!window)return 0;
    const unsigned request=window->state_request;window->state_request=0;
    if(request)std::fprintf(stderr,"DEV_WINDOW_STATE_REQUEST action=%s frame=%llu\n",request==1?"save":"load",static_cast<unsigned long long>(window->frames));
    return request;
}
void dev_window_snapshot_loaded(DevWindow* window){window->pacing.snapshot_loaded();}
void dev_window_notice(DevWindow* window,const char* text) {
    if(!window || !text || !window->handle)return;
    SDL_SetWindowTitle(window->handle,(std::string("Project Ivalice - ")+text).c_str());
    window->notice_until=Clock::now()+std::chrono::milliseconds(std::max<long long>(2500,45LL*static_cast<long long>(std::strlen(text))));
}
int dev_window_present(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame) {
    if(!window || !upper || !lower)return 0;
    uint64_t measured=dev_perf_clock();pump(window);check_quit_hold(window);
    if(window->closing) {dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    std::memcpy(window->pixels.data(),upper,256*192*sizeof(uint32_t));
    std::memcpy(window->pixels.data()+256*192,lower,256*192*sizeof(uint32_t));
    if(hud_mode(window))window->hud.update(window->pixels.data(),window->pixels.data()+256*192); // host pixels only
    // A loaded save state (F8) moves the frame number back: drop short-tap latches set at
    // later frames, or those DS buttons stay pressed until the count catches up.
    if(frame<window->frames){window->latch_until.fill(0);window->touch.rewind();}
    window->frames=frame;
    // Limit only the viewer to approximately real time; guest/device clocks
    // and headless runs retain their existing behavior.
    auto pace=[window,frame]() {
        const auto before=Clock::now();
        const auto due=window->pacing.deadline(frame,before);
        if(before<due) {
            std::this_thread::sleep_until(due);
            const auto after=Clock::now();
            dev_perf_pacing(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count()),
                            static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(due-before).count()));
        }
    };
    if(window->present_on_time) {
        // Same schedule; the frame is shown at its slot (viewer_pacing::present_on_time).
        // The wait is not counted as window time.
        dev_perf_add(DEV_PERF_WINDOW,measured);
        pace();
        measured=dev_perf_clock();
    }
    const uint64_t painted=dev_perf_clock();
    if(!render_frame(window)) {
        std::fprintf(stderr,"DEV_WINDOW present failed: %s\n",SDL_GetError());
        close_window(window);return 0;
    }
    SDL_RenderPresent(window->renderer);
    dev_perf_add(DEV_PERF_PAINT,painted);dev_perf_painted(frame);
    dev_perf_add(DEV_PERF_WINDOW,measured);
    if(window->audio.enabled())window->audio.present(audio_audible(window));
    if(!window->present_on_time)pace();
    return 1;
}
void dev_window_destroy(DevWindow* window) {
    if(!window)return;
    if(window->initialized)
        std::fprintf(stderr,"DEV_WINDOW_PACING close frames=%llu dropped_debt=%llu wait=sleep_until\n",
                     static_cast<unsigned long long>(window->frames),static_cast<unsigned long long>(window->pacing.rebases));
    window->audio.close();window->sound_device.shutdown();
    for(const auto& controller:window->controllers)if(controller.handle)SDL_GameControllerClose(controller.handle);
    if(window->queue_texture)SDL_DestroyTexture(window->queue_texture);
    if(window->texture)SDL_DestroyTexture(window->texture);
    if(window->renderer)SDL_DestroyRenderer(window->renderer);
    if(window->handle)SDL_DestroyWindow(window->handle);
    if(window->initialized)SDL_QuitSubSystem(subsystems);
    delete window;
}
