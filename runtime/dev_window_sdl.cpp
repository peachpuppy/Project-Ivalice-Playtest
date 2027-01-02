/* Original optional SDL2 development display/input adapter. Guest state is
 * accessed only from the runner thread, including audio reads.
 *
 * Host-side behavior follows the Windows viewer (dev_window_win32.cpp) through
 * the same portable pieces:
 *   pacing    viewer_pacing::Pacer (real time; debt after a slow stretch is
 *             dropped, never caught up; only held Tab or an unmapped R2 runs faster)
 *   sound     viewer_audio::Playback (WSOLA stretch + tempo governor), here
 *             with an SDL queue as its output device instead of WASAPI
 *   gamepad   face buttons by position, as viewer_pad maps XInput/DualSense:
 *             bottom A, right B, left Y, top X; left stick also moves
 *   title     viewer_speed readout (fps and % of DS speed)
 *   widescreen (v0.4.3, Linux/SteamOS): the same 16:9 menu cards, battle HUD,
 *             Judge card, Clan/System/Pub/Trials/Bazaar/Dispatch/auction pages
 *             and the same per-frame card rules as the Windows viewer. The card
 *             headers are shared; only drawing (SDL renderer instead of GDI or
 *             Direct3D 11) and window/input plumbing live here. SDL draws no text:
 *             the Windows viewer's small hint texts go to the window title.
 * None of this reads or writes guest state except the read-only main RAM view
 * (dev_window_guest_ram); headless runs never create it. */
#include "dev_window.h"
#include "dev_window_touch.hpp"
#include "dev_title_crest.hpp"
#include "dev_window_audio.hpp"
#include "dev_window_gamepad.hpp"
#include "dev_window_pacing.hpp"
#include "dev_window_slow_screen.hpp"
#include "dev_window_speed.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_page_memory.hpp"
#include "dev_menu_sprite.hpp"
#include "dev_window_clan.hpp"
#include "dev_clan_transition.hpp"
#include "dev_window_scene.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_config.hpp"
#include "dev_system_slots.hpp"
#include "dev_slot_message_bar.hpp"
#include "dev_system_transition.hpp"
#include "dev_quick_save.hpp"
#include "dev_wide_sheets.hpp"
#include "dev_window_capture.hpp"
#include "dev_window_shop.hpp"
#include "dev_window_notice.hpp"
#include "dev_window_placement.hpp"
#include "dev_shop_card_state.hpp"
#include "dev_shop_cards.hpp"
#include "dev_item_cards.hpp"
#include "dev_fitting_cards.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_last_step.hpp"
#include "dev_page_guard.hpp"
#include "dev_page_leaving.hpp"
#include "dev_card_jump.hpp"
#include "dev_hidden_window.hpp"
#include "dev_message_layer.hpp"
#include "dev_page_messages.hpp"
#include "dev_shown_page.hpp"
#include "dev_menu_cards.hpp"
#include "dev_merchant_cards.hpp"
#include "dev_battle_unit_view.hpp"
#include "dev_window_new_picture.hpp"
#include "dev_view_switch.hpp"
#include "dev_window_view_plan.hpp"
#include "dev_window_buttons.hpp"
#include "dev_window_pointer.hpp"
#include "dev_window_whole_page.hpp"
#include "dev_window_layers.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_party_equipment_view.hpp"
#include "dev_unit_info_view.hpp"
#include "dev_pub_cards.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_card_hint.hpp"
#include "dev_window_clan_spots.hpp"
#include "dev_bazaar_cards.hpp"
#include "dev_bazaar_new_item.hpp"
#include "dev_dispatch_view.hpp"
#include "dev_pub_trials.hpp"
#include "dev_pub_page_change.hpp"
#include "dev_pub_trials_movement.hpp"
#include "dev_ability_list.hpp"
#include "dev_ability_card_state.hpp"
#include "dev_auction_bidding.hpp"
#include "dev_auction_bidding_controls.hpp"
#include "dev_auction_bidding_state.hpp"
#include "dev_auction_preview.hpp"
#include "dev_auction_house.hpp"
#include "dev_window_law.hpp"
#include "dev_window_broken_law.hpp"
#include "dev_window_roster.hpp"
#include "dev_make_way.hpp"
#include "dev_window_names.hpp"
#include "dev_job_resume.hpp"
#include "dev_window_battle_affinity.hpp"
#include "dev_window_weak.hpp"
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
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace viewer_sdl {
bool enabled(const char* name) {
    const char* value=std::getenv(name);
    return value && value[0]=='1' && !value[1];
}
bool present(const char* name) { // set to anything of two or more characters, like getenv_s length>1 on Windows
    const char* value=std::getenv(name);
    return value && value[0];
}

using Clock=std::chrono::steady_clock;

// A finished picture of ours for the whole view.
bool is_view_canvas(const std::vector<uint32_t>& pixels) {
    return pixels.size() == static_cast<size_t>(viewer_clan::width) * viewer_clan::height;
}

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
    bool has_replacement() const {return false;} // it opens one only when Playback asks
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
    uint32_t held_stick_clicks = 0; // physical clicks survive clear_input until release or disconnect
    viewer_pad::Trigger left_trigger{}, right_trigger{};
};

// Pictures for the single-screen layouts. Every scaled element follows the Windows viewer's
// rule ("keep it all relative", crisp, no uneven 2/3-pixel rows): the source is first
// enlarged by whole pixels on the CPU, then the graphics card scales that by less than 2x
// with linear filtering, so a colour only blends across the edge between two source pixels
// (as viewer_gpu / EnlargedPixels do on Windows). Shrinking uses linear filtering directly.
// Pictures with see-through pixels (`clear`) are uploaded with alpha and blended.
struct Painter {
    SDL_Renderer* renderer=nullptr;
    int ox=0,oy=0;              // origin of the 16:9 box in output pixels
    bool failed=false;
    int light=viewer_clan_page::light_full; // fills and pictures get the game's own fade (viewer_clan_page::lit)
    int opacity=255;            // below 255 fills and pictures are laid see-through over what is there
    std::map<std::pair<int,int>,SDL_Texture*> opaque,alpha; // exact sizes: linear sampling never reads past the picture
    std::vector<uint32_t> big;
    void release(){
        for(auto& t:opaque)SDL_DestroyTexture(t.second);
        for(auto& t:alpha)SDL_DestroyTexture(t.second);
        opaque.clear();alpha.clear();
    }
    ~Painter(){release();}
    SDL_Texture* texture(bool keyed,int w,int h){
        auto& cache=keyed?alpha:opaque;
        const auto key=std::make_pair(w,h);
        if(auto found=cache.find(key);found!=cache.end())return found->second;
        if(cache.size()>=48){for(auto& t:cache)SDL_DestroyTexture(t.second);cache.clear();}
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1"); // read when the texture is created
        SDL_Texture* t=SDL_CreateTexture(renderer,keyed?SDL_PIXELFORMAT_ARGB8888:SDL_PIXELFORMAT_RGB888,SDL_TEXTUREACCESS_STREAMING,w,h);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"0");
        if(!t)return nullptr;
        SDL_SetTextureBlendMode(t,keyed?SDL_BLENDMODE_BLEND:SDL_BLENDMODE_NONE);
        cache[key]=t;
        return t;
    }
    void fill(const viewer_layout::Rect& r,uint32_t rgb){
        if(r.w<=0 || r.h<=0)return;
        rgb=viewer_clan_page::lit(rgb,light);
        SDL_SetRenderDrawColor(renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,static_cast<Uint8>(opacity));
        const SDL_Rect box{ox+r.x,oy+r.y,r.w,r.h};
        if(opacity<255)SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_RenderFillRect(renderer,&box);
        if(opacity<255)SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    }
    // Source rectangle (sx,sy,sw,sh) of a top-down 0x00RRGGBB picture (row stride `stride`) into
    // (dx,dy,dw,dh). keyed: pixels equal to `clear` are not drawn.
    void image(int dx,int dy,int dw,int dh,const uint32_t* src,int stride,int sx,int sy,int sw,int sh,
               bool keyed=false,uint32_t clear=0,bool fades=false){ // fades: a top byte in 1..254 is the pixel's opacity
        if(dw<=0 || dh<=0 || sw<=0 || sh<=0 || !src || failed)return;
        const bool enlarge=dw>=sw && dh>=sh;
        const int kx=enlarge?std::max(1,dw/sw):1,ky=enlarge?std::max(1,dh/sh):1;
        const int bw=sw*kx,bh=sh*ky;
        big.resize(static_cast<size_t>(bw)*static_cast<size_t>(bh));
        for(int y=0;y<sh;++y){
            const uint32_t* row=src+static_cast<size_t>(sy+y)*static_cast<size_t>(stride)+static_cast<size_t>(sx);
            uint32_t* out=big.data()+static_cast<size_t>(y)*static_cast<size_t>(ky)*static_cast<size_t>(bw);
            for(int x=0;x<sw;++x){
                uint32_t v=row[x];
                const bool hidden=keyed && v==clear;
                if(light!=viewer_clan_page::light_full)v=(v&0xff000000u)|viewer_clan_page::lit(v,light);
                if(keyed)v=hidden?0u:(fades && (v>>24))?v:(0xff000000u|(v&0xffffffu));
                for(int j=0;j<kx;++j)out[x*kx+j]=v;
            }
            for(int j=1;j<ky;++j)std::memcpy(out+static_cast<size_t>(j)*bw,out,static_cast<size_t>(bw)*4);
        }
        SDL_Texture* t=texture(keyed,bw,bh);
        if(!t || SDL_UpdateTexture(t,nullptr,big.data(),bw*4)!=0){failed=true;return;}
        const SDL_Rect to{ox+dx,oy+dy,dw,dh};
        if(opacity<255){SDL_SetTextureBlendMode(t,SDL_BLENDMODE_BLEND);SDL_SetTextureAlphaMod(t,static_cast<Uint8>(opacity));}
        if(SDL_RenderCopy(renderer,t,nullptr,&to)!=0)failed=true;
        if(opacity<255){SDL_SetTextureAlphaMod(t,255);SDL_SetTextureBlendMode(t,keyed?SDL_BLENDMODE_BLEND:SDL_BLENDMODE_NONE);}
    }
    void picture(const uint32_t* pixels,const viewer_layout::Rect& to,int width,int height){
        if(to.w>0 && to.h>0)image(to.x,to.y,to.w,to.h,pixels,width,0,0,width,height);
    }
    void screen(const uint32_t* pixels,const viewer_layout::Rect& to){picture(pixels,to,256,192);}
    void part(const uint32_t* pixels,const viewer_layout::Rect& from,const viewer_layout::Rect& to){
        if(to.w>0 && to.h>0 && from.w>0 && from.h>0)image(to.x,to.y,to.w,to.h,pixels,256,from.x,from.y,from.w,from.h);
    }
};
} // namespace

using namespace viewer_sdl;
using namespace viewer_shown_page;
using namespace viewer_menu_cards;
using namespace viewer_merchant_cards;
using namespace viewer_view_plan;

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
    viewer_pacing::FastPaint<Clock> fast_paint; // fast-forward draws ~60 pictures a second, not every frame
    bool present_on_time=true; // viewer_pacing::present_on_time (IVALICE_DEV_PRESENT_ON_TIME=0: off)
    viewer_pacing::SlowScreen<Clock> slow_screen; // below 60 Hz pictures are left out, so the game keeps its speed
    SdlOutput sound_device; // declared before audio: destroyed after it
    viewer_audio::Playback<SdlOutput> audio{sound_device};
    viewer_speed::Meter<> speed;
    Clock::time_point next_pump{};
    // Presentation only (IVALICE_DEV_LAYOUT). Stacked keeps the original window.
    viewer_layout::Options layout{};
    bool fullscreen=false;
    viewer_hud::Tracker hud; // battle HUD page detection (single-hud only)
    viewer_hud::Restart restart; // a soft reset: nothing of ours until the game draws again
    viewer_page_memory::Reader pages; // v0.4.3: the page from game memory (dev_window_page_memory.hpp)
    bool law_open=false;     // objective/law panel (L3 / J / helm click)
    const uint8_t* guest_ram=nullptr; // read-only main RAM (0x02000000, 4 MiB)
    // Player controls (IVALICE_DEV_CONTROLS file, else the built-in map) and
    // "hold Esc to quit" (dev_window_controls.hpp).
    viewer_controls::Map controls;
    std::array<uint32_t,512> keys=viewer_controls::Map{}.sdl_table();
    // Save states (F5 / F8 unless changed): taken by the runtime between turns; its answer
    // is shown over the play view for a moment (draw_notice).
    std::array<uint8_t,512> actions=viewer_controls::Map{}.sdl_actions();
    unsigned state_request=0;
    std::string notice;Clock::time_point notice_until{};
    viewer_pad::PadMap pad_map{};
    viewer_controls::QuitHold<Clock> quit_hold;
    std::string title; // window title while Esc is not held
    bool last_input_pad=false; // the Auction House shows its buttons for the pad or for the keyboard
    bool presented_single=false; // a single-screen picture is on screen (Windows: last_single_box)
    bool has_last_picture() const { return layout.mode == viewer_layout::Mode::single && presented_single; }
    void forget_page_picture() {} // SDL retires its displayed picture only after loading.
    // Only Windows has these switches for tests (dev_shown_page.hpp, dev_menu_cards.hpp).
    static constexpr bool card_drop_now = false;
    static constexpr bool has_doubt = false;
    static constexpr bool auction_trace = false;
    viewer_capture::Frames captures;
    Painter painter;
    // ---- widescreen (IVALICE_DEV_WIDE with the HUD layout), as in dev_window_win32.cpp ----
    std::vector<uint32_t> wide=std::vector<uint32_t>(448u*192u,0);
    unsigned wide_w=256;
    viewer_hud::UiLayout ui;
    Clock::time_point edge_until{};
    DevWindowScaledSource scaled_source=nullptr;
    std::vector<uint32_t> fine_pixels;
    unsigned fine_w=0,fine_h=0;
    menu_sprite::Pack menu_pack;
    std::array<menu_sprite::Match,viewer_hud::queue_slots> menu_match{};
    uint64_t menu_queue_key=0;
    bool menu_seen=false;
    TitleCrest title_crest;int crest_logged=0;
    viewer_clan_transition::State clan_transition;
    viewer_scene::View scene; // a summon over both DS screens
    viewer_clan::QuestCatalog clan_catalog;
    int clan_row=-1;
    using SystemPage=viewer_system_transition::Page;
    SystemPage system_page=SystemPage::none;
    viewer_system_transition::State system_transition;
    viewer_system_slots::State system_slots;
    viewer_quick_save::State quick_save;
    viewer_wide_sheets::LedgerExit ledger_exit;
    viewer_wide_sheets::NamePrompt name_prompt;
    viewer_clan::Layout system_hits;
    std::vector<uint32_t> system_canvas;
    unsigned lost_pictures=0; // in a row, see give_up_after_lost_picture()
    bool shop_logged=false;
    viewer_shop::Tracker shop;
    std::vector<uint32_t> held_card;viewer_card_owner::Family held_family=viewer_card_owner::Family::none;
    bool fitting_room_owner=false;
    viewer_card_owner::Show logged_show=viewer_card_owner::Show::normal;
    viewer_card_owner::Family logged_held=viewer_card_owner::Family::none;uint64_t hold_since=0;
    viewer_shop_list_page::State shop_cards;
    viewer_item_cards::State item_cards;
    viewer_fitting_cards::State fitting_cards;
    viewer_jobs_cards::State jobs_cards;
    bool roster_sliding=false,roster_items=false; // viewer_unit_info::rows_wanted
    viewer_jobs_cards::PlainRoster plain_roster; // v0.4.3 B + rework: the roster with no Unit Info card, at the cards' place
    // v0.4.3 B + rework: the presentation this frame's 16:9 rows were rendered for, and the matching Unit Info picture
    // (dev_unit_info_view.hpp; as Windows).
    int frame_presented=0;
    viewer_view_switch::ShownPicture shown_picture;
    viewer_layout::MapDialSwitch map_dial;
    int incoming_dial=0;
    viewer_unit_info::Presenter unit_view;
    viewer_last_step::Watch last_step;viewer_last_step::Screens last_screens; // watches what is shown, changes nothing
    viewer_page_guard::Guard page_guard; // keeps the last picture while a page is unsure
    viewer_page_leaving::Watch page_leaving; // measures only
    viewer_card_jump::Watch card_jump; // measures only
    viewer_hidden_window::Watch hidden_window; // watches as well
    viewer_message_layer::MessageLayer messages; // the game's messages over a page that does not show them
    viewer_selected_unit::View selected_unit;
    viewer_party_equipment::View party_equipment;
    int logged_equipment=-1;
    viewer_dispatch::View dispatch;
    viewer_pub_cards::State pub_cards;int pub_logged=-1;
    // The clan page on the area map: the DS clan sheet as strip, button and slide-in page (dev_window_clan_page.hpp).
    viewer_clan_page::State clan_page;viewer_clan_page::KeyGuard clan_keys;int clan_page_logged=0;
    bool clan_follows=false; // viewer_clan_spots::read
    bool clan_layer=false; // the last composed picture had the clan page's layer in it (draw_clan_layer)
    int panel_top=-1,picture_light=viewer_clan_page::light_full,upper_light=viewer_clan_page::light_full; // this frame's picture (dev_window_area_panel)
    viewer_bazaar::State bazaar_cards;
    viewer_new_item::State new_item;
    viewer_pub_trials::Card trials_card;viewer_pub_trials::MovingPage trials_movement;bool trials_visible=false,trial_slides_in=false;viewer_pub_change::PageChange pub_change;int trials_logged=-1;
    viewer_auction_house::Card house_card;int house_logged=-1; // v0.4.3: the Auction House card (dev_auction_house.hpp)
    viewer_ability_cards::State ability_cards;
    viewer_auction_bidding::State bidding_state;
    viewer_auction_bidding::Presentation bidding_page=viewer_auction_bidding::Presentation::native;
    viewer_auction_bidding::Card bidding_card;
    std::vector<uint32_t> bidding_fade;
    bool bidding_has_picture=false,bidding_current=false,auction_preview_logged=false;
    viewer_shop::IconMemory icon_memory;
    viewer_law::Assets law_assets;viewer_law::State law;uint32_t law_charset=0;bool law_logged=false;
    viewer_law::ScreenLine law_line; // the objective as the DS upper screen shows it
    viewer_broken::Cards law_cards;  // after a broken law: the DS page with the compartments, as a card of its own
    viewer_roster::Card place_card; // the placement card (dev_window_roster.hpp)
    viewer_names::Names names;      // level, job and status under the turn queue (dev_window_names.hpp)
    viewer_make_way::MakeWay make_way; // ours goes while a window of the game is there (dev_make_way.hpp)
    viewer_battle_affinity::Box affinity_box; // the same words at the right edge (dev_window_battle_affinity.hpp)
    viewer_weak::Band weak;         // Weak / Half Damage / Immune / Absorb beside the attack preview (dev_window_weak.hpp)
    viewer_hud::CardPlace law_place; // where it stands while it is open
    unsigned law_slide=0;std::vector<uint32_t> law_card_px;
    viewer_battle_unit::View battle_unit; // Unit Info in a battle
    viewer_fitting_room::Tracker fitting;int fitting_logged=-1;
    int page_logged=-1;

    // Asked for by dev_menu_cards.hpp.
    void cancel_pointer() { touch.cancel(); }
    void toggle_law() {
        law_open = !law_open;
        hud.law_auto = 0;
        law_cards.popup.left = 0;
    }
    void read_test_switches(uint64_t) {}
    // Asked for by dev_window_whole_page.hpp.
    bool can_draw_card(const std::vector<uint32_t>& pixels) const { return is_view_canvas(pixels); }
    // Asked for by dev_window_battle_update.hpp: everything of ours in the 16:9 box.
    viewer_hud::Plan whole_plan() const;
    // Asked for by dev_merchant_cards.hpp. Only Windows writes this line.
    void log_unit_card(bool, uint64_t) {}
};

namespace {
constexpr Uint32 subsystems=SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER;
// Output pixels (they differ from window units on HiDPI).
void output_size(const DevWindow* window,int& w,int& h){
    w=h=0;
    if(SDL_GetRendererOutputSize(window->renderer,&w,&h)!=0)w=h=0;
}
// The two screens of the stacked (Standard) window under its key-help band, in output pixels.
viewer_layout::Rect stacked_rect(int w,int h){
    return viewer_notice::stacked_display(w,h,viewer_place::stacked_band(96*viewer_notice::band_scale(h)));
}
} // namespace

viewer_hud::Plan DevWindow::whole_plan() const {
    int width = 0;
    int height = 0;
    output_size(this, width, height);
    const viewer_layout::Rect box = layout_box(this, width, height);
    return whole_hud_plan(this, box.w, box.h);
}

namespace {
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
    window->painter.release(); // renderer reset: every cached picture texture is rebuilt on use
    return true;
}
// A new renderer with new textures. Without the graphics card the processor draws.
bool make_renderer(DevWindow* window, bool may_use_graphics_card) {
    window->painter.release();
    if (window->texture) SDL_DestroyTexture(window->texture);
    if (window->renderer) SDL_DestroyRenderer(window->renderer);
    window->texture = nullptr;
    window->renderer = nullptr;
    if (may_use_graphics_card) window->renderer = SDL_CreateRenderer(window->handle, -1, SDL_RENDERER_ACCELERATED);
    if (!window->renderer) window->renderer = SDL_CreateRenderer(window->handle, -1, SDL_RENDERER_SOFTWARE);
    window->painter.renderer = window->renderer;
    return window->renderer && recreate_texture(window);
}
// The window can go to another screen, and the player can change the refresh rate.
void look_at_screen(DevWindow* window) {
    SDL_DisplayMode mode{};
    const int display = SDL_GetWindowDisplayIndex(window->handle);
    const bool is_known = display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0;
    window->slow_screen.screen_is(is_known ? mode.refresh_rate : 0);
}
bool viewer_active(const DevWindow* window) {return window->focused && !window->minimized;}
bool audio_audible(const DevWindow* window) {
    return viewer_active(window) && window->pacing.mode!=Pacing::Mode::fast_forward;
}
void toggle_info(DevWindow* window){
    window->cancel_pointer(); // the same place of the window is another place of the game in the other view
    window->map_dial.toggle(window->layout.info);
}
// The keyboard and all gamepads together.
void update_buttons(DevWindow* window) {
    uint32_t held=0;
    if(viewer_active(window)) {
        for(unsigned i=0;i<window->down.size();++i)
            if(window->down[i] && i<window->keys.size())held|=window->keys[i];
        for(const auto& controller:window->controllers)held|=window->pad_map.apply(controller.buttons)|controller.stick;
    }
    viewer_buttons::change_held_buttons(window, held, toggle_info);
}
void clear_input(DevWindow* window) {
    window->held=0;window->down.fill(false);window->latch_until.fill(0);
    window->quit_hold.release();
    window->touch.cancel();
    for(auto& controller:window->controllers)controller.buttons=controller.stick=0;
    window->pacing.clear_holds();
    window->audio.suspend();
}
int trigger_value(int axis) { return axis / 128; } // SDL counts to 32767, viewer_pad::Trigger to 255
void add_controller(DevWindow* window,int index) {
    if(!SDL_IsGameController(index))return;
    const SDL_JoystickID id=SDL_JoystickGetDeviceInstanceID(index);
    for(const auto& controller:window->controllers)if(controller.id==id)return;
    if (SDL_GameController* handle = SDL_GameControllerOpen(index)) {
        // A controller can reconnect while a stick is still pressed.
        Controller controller{handle, id};
        if (SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_LEFTSTICK)) {
            controller.held_stick_clicks |= viewer_pad::PAD_L3;
        }
        if (SDL_GameControllerGetButton(handle, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) {
            controller.held_stick_clicks |= viewer_pad::PAD_R3;
        }
        controller.left_trigger.connect(trigger_value(SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_TRIGGERLEFT)));
        controller.right_trigger.connect(trigger_value(SDL_GameControllerGetAxis(handle, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)));
        window->controllers.push_back(controller);
    }
}
void close_window(DevWindow* window) {window->closing=true;window->audio.suspend();}
// One step of the mouse with its left button, in window units (single-screen layouts).
void follow_mouse(DevWindow* window, viewer_pointer::Step step, int x, int y) {
    using viewer_pointer::Step;
    if (step == Step::press) {
        window->law_cards.popup.player_input = true;
    }
    int width = 0;
    int height = 0;
    output_point(window, x, y);
    output_size(window, width, height);
    const auto touch = viewer_pointer::point_of_step(window, step, width, height, x, y);
    if (!touch) {
        return;
    }
    if (step == Step::press) {
        if (viewer_active(window)) {
            window->touch.press(touch->x, touch->y, window->frames);
        }
        return;
    }
    window->touch.move(touch->x, touch->y);
    if (step == Step::release) {
        window->touch.release();
    }
}
// Window units -> the stacked 256x384 pair; outside it {-1,-1}, which lifts the stylus (as on Windows).
viewer_layout::Point stacked_point(DevWindow* window,int x,int y){
    output_point(window,x,y);
    int w=0,h=0;output_size(window,w,h);
    const viewer_layout::Rect at=stacked_rect(w,h);
    if(at.w<=0 || at.h<=0 || !at.contains(x,y))return {-1,-1};
    return {(x-at.x)*256/at.w,(y-at.y)*384/at.h};
}
// A held trigger sends many axis events. Only a new press with a binding
// means that the player has taken up the pad (last_input_pad).
void set_controller_button(DevWindow* window, Controller& controller, uint32_t bit, bool down) {
    // A repeated down after a focus reset must not toggle the view again.
    // Track releases even in the background.
    const uint32_t click = bit & (viewer_pad::PAD_L3 | viewer_pad::PAD_R3);
    if (down) {
        if (controller.held_stick_clicks & click) return;
        controller.held_stick_clicks |= click;
    } else {
        controller.held_stick_clicks &= ~click;
    }
    if (down && viewer_active(window)) {
        if (!(controller.buttons & bit) && window->pad_map.apply(bit)) {
            window->last_input_pad = true;
        }
        controller.buttons |= bit;
    } else {
        controller.buttons &= ~bit;
    }
    update_buttons(window);
}

void handle_window_event(DevWindow* window, const SDL_WindowEvent& event) {
    switch (event.event) {
    case SDL_WINDOWEVENT_CLOSE:
        close_window(window);
        break;
    case SDL_WINDOWEVENT_FOCUS_GAINED:
        window->focused = true;
        window->minimized = false; // a window that was maximized before comes back without RESTORED
        break;
    case SDL_WINDOWEVENT_FOCUS_LOST:
        window->focused = false;
        clear_input(window);
        break;
    case SDL_WINDOWEVENT_LEAVE:
        if (window->touch.held) {
            window->touch.cancel();
        }
        break;
    case SDL_WINDOWEVENT_MINIMIZED:
        window->minimized = true;
        clear_input(window);
        break;
    case SDL_WINDOWEVENT_RESTORED:
    case SDL_WINDOWEVENT_MAXIMIZED:
        window->minimized = false;
        break;
    default:
        break;
    }
}
void handle_left_button(DevWindow* window, const SDL_MouseButtonEvent& event, bool is_down) {
    if (single_screen(window)) {
        if (!is_down || window->focused) {
            const auto step = is_down ? viewer_pointer::Step::press : viewer_pointer::Step::release;
            follow_mouse(window, step, event.x, event.y);
        }
        return;
    }
    const auto touch = stacked_point(window, event.x, event.y);
    if (!is_down) {
        window->touch.move(touch.x, touch.y);
        window->touch.release();
    } else if (viewer_active(window)) {
        window->touch.press(touch.x, touch.y, window->frames);
    }
}
void handle_mouse_motion(DevWindow* window, const SDL_MouseMotionEvent& event) {
    if (!single_screen(window)) {
        const auto touch = stacked_point(window, event.x, event.y);
        window->touch.move(touch.x, touch.y);
    } else if (window->touch.held) {
        follow_mouse(window, viewer_pointer::Step::move, event.x, event.y);
    }
}
void toggle_fullscreen(DevWindow* window) {
    window->fullscreen = !window->fullscreen;
    SDL_SetWindowFullscreen(window->handle, window->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}
// Tab, Esc and the keys of the single-screen layouts. False: the key is not one of them.
bool handle_view_key(DevWindow* window, SDL_Scancode code, bool is_down) {
    if (code == SDL_SCANCODE_TAB) {
        if (is_down) {
            window->audio.suspend();
            window->pacing.press();
        } else {
            window->pacing.release();
        }
        return true;
    }
    if (code == SDL_SCANCODE_ESCAPE) { // it must be held (QuitHold, about 1.5 s); a short press does nothing
        if (is_down) {
            window->quit_hold.press(Clock::now());
        } else if (window->quit_hold.held) {
            window->quit_hold.release();
        }
        return true;
    }
    if (!single_screen(window)) {
        return false;
    }
    if (code == SDL_SCANCODE_I) {
        if (is_down) {
            toggle_info(window);
        }
        return true;
    }
    if (code == SDL_SCANCODE_J && is_down) {
        card_key(window);
        return true;
    }
    if (code == SDL_SCANCODE_F11 && is_down) {
        toggle_fullscreen(window);
        return true;
    }
    return false;
}
void handle_key(DevWindow* window, const SDL_KeyboardEvent& event, bool is_down) {
    const SDL_Scancode code = event.keysym.scancode;
    if (is_down && (!viewer_active(window) || event.repeat)) {
        return;
    }
    if (handle_view_key(window, code, is_down) || code < 0 || code >= SDL_NUM_SCANCODES) {
        return;
    }
    const auto index = static_cast<size_t>(code);
    if (index < window->actions.size() && window->actions[index]) { // save and load state
        if (is_down) {
            window->state_request = window->actions[index];
        }
        return;
    }
    if (is_down && !window->down[index] && index < window->keys.size() && window->keys[index]) {
        window->last_input_pad = false;
    }
    window->down[index] = is_down;
    update_buttons(window);
}
Controller* find_controller(DevWindow* window, SDL_JoystickID id) {
    for (Controller& controller : window->controllers) {
        if (controller.id == id) {
            return &controller;
        }
    }
    return nullptr;
}
void remove_controller(DevWindow* window, SDL_JoystickID id) {
    const Controller* controller = find_controller(window, id);
    if (!controller) {
        return;
    }
    if (controller->handle) {
        SDL_GameControllerClose(controller->handle);
    }
    window->controllers.erase(window->controllers.begin() + (controller - window->controllers.data()));
    update_buttons(window);
}
void handle_trigger(DevWindow* window, Controller& controller, bool is_left, int value) {
    viewer_pad::Trigger& trigger = is_left ? controller.left_trigger : controller.right_trigger;
    set_controller_button(window, controller, is_left ? viewer_pad::PAD_L2 : viewer_pad::PAD_R2,
                          trigger.update(trigger_value(value)));
}
void handle_controller_axis(DevWindow* window, Controller& controller, const SDL_ControllerAxisEvent& event) {
    const int value = event.value / 256; // -128..127; SDL +y is down
    switch (event.axis) {
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
        handle_trigger(window, controller, event.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT, event.value);
        return;
    case SDL_CONTROLLER_AXIS_LEFTX:
        controller.x = value;
        break;
    case SDL_CONTROLLER_AXIS_LEFTY:
        controller.y = value;
        break;
    default:
        return;
    }
    // Returning to centre and stick drift are no use of the pad.
    const uint32_t direction =
        viewer_active(window) ? viewer_pad::stick_dpad(controller.x, controller.y, controller.stick) : 0;
    if (direction & ~controller.stick) {
        window->last_input_pad = true;
    }
    controller.stick = direction;
    update_buttons(window);
}
void handle_controller(DevWindow* window, const SDL_Event& event) {
    switch (event.type) {
    case SDL_CONTROLLERDEVICEADDED:
        add_controller(window, event.cdevice.which);
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        remove_controller(window, event.cdevice.which);
        break;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        if (Controller* controller = find_controller(window, event.cbutton.which)) {
            const uint32_t bit = controller_button(event.cbutton.button);
            set_controller_button(window, *controller, bit, event.type == SDL_CONTROLLERBUTTONDOWN);
        }
        break;
    case SDL_CONTROLLERAXISMOTION:
        if (Controller* controller = find_controller(window, event.caxis.which)) {
            handle_controller_axis(window, *controller, event.caxis);
        }
        break;
    default:
        break;
    }
}
void handle_event(DevWindow* window, const SDL_Event& event) {
    const Uint32 id = SDL_GetWindowID(window->handle);
    switch (event.type) {
    case SDL_QUIT:
        close_window(window);
        break;
    case SDL_RENDER_DEVICE_RESET:
        if (!recreate_texture(window)) { // the next picture tries again
            std::fprintf(stderr, "DEV_WINDOW renderer reset failed: %s\n", SDL_GetError());
        }
        break;
    case SDL_RENDER_TARGETS_RESET:
        window->painter.release();
        break;
    case SDL_WINDOWEVENT:
        if (event.window.windowID == id) {
            handle_window_event(window, event.window);
        }
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (event.button.windowID == id && event.button.button == SDL_BUTTON_LEFT) {
            handle_left_button(window, event.button, event.type == SDL_MOUSEBUTTONDOWN);
        }
        break;
    case SDL_MOUSEMOTION:
        if (event.motion.windowID == id) {
            handle_mouse_motion(window, event.motion);
        }
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (event.key.windowID == id) {
            handle_key(window, event.key, event.type == SDL_KEYDOWN);
        }
        break;
    default:
        handle_controller(window, event);
        break;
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
    char title[128];
    if(viewer_speed::format_title(title,sizeof(title),reading,window->pacing.mode==Pacing::Mode::fast_forward)>0)
        SDL_SetWindowTitle(window->handle,title);
}
// ---- text in the picture (dev_window_notice.hpp) ----
// SDL has no text: every letter is a few rectangles of the viewer's own pixel font. Output pixels.
void draw_letters(DevWindow* window,const viewer_notice::Text& text,int x,int y,int room,bool centred,uint32_t rgb){
    std::vector<SDL_Rect> runs;
    text.draw(room,centred,[&](int dx,int dy,int w,int h){runs.push_back({x+dx,y+dy,w,h});});
    if(runs.empty())return;
    SDL_SetRenderDrawColor(window->renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);
    SDL_RenderFillRects(window->renderer,runs.data(),static_cast<int>(runs.size()));
}
// Save-state answer or start message in the same place as on Windows.
void draw_notice(DevWindow* window, const viewer_layout::Rect& view, bool equipment_slots = false) {
    if(window->notice.empty() || Clock::now()>=window->notice_until || view.w<=0 || view.h<=0)return;
    const int size=viewer_notice::letter_size(view.h);
    const viewer_notice::Text text=viewer_notice::text(window->notice,size,viewer_notice::text_room(view.w,size));
    const auto box = viewer_notice::notice_box(view, size, text.w, text.h(), equipment_slots, window->notice);
    auto fill=[&](const SDL_Rect& r,uint32_t rgb){
        SDL_SetRenderDrawColor(window->renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);SDL_RenderFillRect(window->renderer,&r);
    };
    fill({box.x-2,box.y-2,box.w+4,box.h+4},viewer_notice::frame_rgb);
    fill({box.x,box.y,box.w,box.h},viewer_notice::paper_rgb);
    draw_letters(window,text,box.x+size,box.y+size/2,box.w-2*size,true,viewer_notice::ink_rgb);
}
// "Keep holding Esc to quit" with a filling bar, over the play view while Esc is held: as on Windows.
void draw_quit_hold(DevWindow* window,const viewer_layout::Rect& view){
    if(!window->quit_hold.held || view.w<=0 || view.h<=0)return;
    const int size=viewer_notice::quit_letter_size(view.h);
    const viewer_notice::Text text=viewer_notice::one_line(viewer_controls::quit_hold_text(),size,view.w-8-2*size);
    const viewer_notice::QuitBox at=viewer_notice::quit_box(view,size,text.w,text.h(),window->quit_hold.progress(Clock::now()));
    auto fill=[&](const SDL_Rect& r,uint32_t rgb){
        SDL_SetRenderDrawColor(window->renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);SDL_RenderFillRect(window->renderer,&r);
    };
    fill({at.box.x-2,at.box.y-2,at.box.w+4,at.box.h+4},viewer_notice::frame_rgb);
    fill({at.box.x,at.box.y,at.box.w,at.box.h},viewer_notice::paper_rgb);
    draw_letters(window,text,at.text.x,at.text.y,at.text.w,true,viewer_notice::ink_rgb);
    fill({at.track.x,at.track.y,at.track.w,at.track.h},viewer_notice::track_rgb);
    if(at.done.w>0)fill({at.done.x,at.done.y,at.done.w,at.done.h},viewer_notice::frame_rgb);
}
// The connected gamepad's own names for its buttons; without one, the names on SteamOS handhelds.
viewer_notice::PadNames pad_names(const DevWindow* window){
#if SDL_VERSION_ATLEAST(2,0,12)
    for(const auto& controller:window->controllers)if(controller.handle)switch(SDL_GameControllerGetType(controller.handle)){
    case SDL_CONTROLLER_TYPE_PS3:return viewer_notice::playstation3_names;
    case SDL_CONTROLLER_TYPE_PS4:return viewer_notice::playstation_names;
#if SDL_VERSION_ATLEAST(2,0,14)
    case SDL_CONTROLLER_TYPE_PS5:return viewer_notice::playstation_names;
#endif
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:return viewer_notice::plus_button_names;
    default:return viewer_notice::xbox_names;
    }
#endif
    return viewer_notice::xbox_names;
}
// The key help above the two screens (compose_stacked on Windows): same words, colour and place.
void draw_key_help(DevWindow* window,int w,int h){
    const int scale=viewer_notice::band_scale(h),band=viewer_place::stacked_band(96*scale);
    viewer_notice::Text text;text.scale=scale;text.line_h=13*scale;
    text.lines=viewer_notice::wrap(viewer_notice::key_help(pad_names(window)),scale,w);
    while(!text.lines.empty() && text.h()>band-2)text.lines.pop_back(); // a very narrow window: never over the picture
    draw_letters(window,text,0,0,w,true,viewer_notice::help_rgb);
}
// The part of the 16:9 box (w x h) a message belongs to, as in compose_single on Windows: the whole box
// under a page drawn by the viewer, else the play view.
viewer_layout::Rect notice_view(const DevWindow* window,int w,int h){
    if(classic_view(window) || has_whole_system_page(window) || menu_view(window).canvas)return {0,0,w,h};
    return hud_plan(window,w,h).base.main;
}
// Queue sprites (transparent pixels) over the battlefield, as one keyed picture.
void draw_queue(DevWindow* window,Painter& dc,const viewer_hud::Plan& hud){
    const viewer_layout::Rect& a=hud.queue_area;
    if(a.w<=0 || a.h<=0)return;
    static thread_local std::vector<uint32_t> keyed;
    constexpr uint32_t none=0xff000000u;
    keyed.assign(static_cast<size_t>(a.w)*a.h,0);
    const int m=hud.mini;
    viewer_hud::each_figure(window->hud.queue,[&](int i){
        const viewer_hud::Sprite& s=window->hud.queue.slot[static_cast<size_t>(i)];
        const int ox=hud.place[static_cast<size_t>(i)].x-a.x,oy=hud.place[static_cast<size_t>(i)].y-a.y;
        for(int y=0;y<s.h*m;++y){
            const int ty=oy+y;if(ty<0 || ty>=a.h)continue;
            uint32_t* row=keyed.data()+static_cast<size_t>(ty)*a.w;
            for(int x=0;x<s.w*m;++x){
                const int tx=ox+x;if(tx<0 || tx>=a.w)continue;
                const auto& custom=window->menu_match[static_cast<size_t>(i)];
                const uint32_t v=custom.frame>=0?window->menu_pack.sample(custom,x,y,m):s.get(x/m,y/m);
                if(v)row[tx]=viewer_hud::laid(v&0xffffffu,row[tx],s.alpha);
            }
        }
    });
    for(uint32_t& v:keyed){const uint32_t seen=v>>24;v=seen?(v&0xffffffu)|(seen==255u?0u:seen<<24):none;} // a top byte of 0 = solid there
    dc.image(a.x,a.y,a.w,a.h,keyed.data(),a.w,0,0,a.w,a.h,true,none,true);
}
// Clan Trials coming or going (dev_pub_trials_movement.hpp): `field` is where the Pub draws its room.
void draw_moving_trials_page(DevWindow* window,Painter& dc,int w,int h,const viewer_layout::Rect& field){
    const viewer_pub_trials::MovingPage& page=window->trials_movement;
    const viewer_layout::Rect room=viewer_pub_trials::room_place(page.movement.step,field,w,h,static_cast<int>(window->wide_w));
    if(window->fine_w){
        dc.picture(window->fine_pixels.data(),room,static_cast<int>(window->fine_w),static_cast<int>(window->fine_h));
    }else{
        dc.picture(window->wide.data(),room,static_cast<int>(window->wide_w),192);
    }
    dc.image(0,0,w,h,page.canvas.data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,
             viewer_pub_trials::opening_colour);
}
// The clan page is the top layer of every page it opens on. A page that is not drawn here takes no button and no click.
void draw_clan_layer(DevWindow* window,Painter& dc,int w,int h){
    if(!window->clan_page.visible() || !hud_mode(window) || !is_view_canvas(window->clan_page.canvas))return;
    dc.image(0,0,w,h,window->clan_page.canvas.data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,viewer_clan_page::clear);
    window->clan_layer=true;
}
// A finished 384x216 picture over the whole view.
void draw_view_canvas(Painter& dc, int w, int h, const std::vector<uint32_t>& pixels) {
    dc.image(0, 0, w, h, pixels.data(), viewer_clan::width, 0, 0, viewer_clan::width, viewer_clan::height);
}
void draw_both_screens(DevWindow* window, Painter& dc, int w, int h) {
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256u * 192u;
    viewer_layout::Rect left;
    viewer_layout::Rect right;
    viewer_layout::classic_rects(w, h, left, right);
    dc.image(left.x, left.y, left.w, left.h, upper, 256, 0, 0, 256, 192);
    dc.image(right.x, right.y, right.w, right.h, lower, 256, 0, 0, 256, 192);
}
// Our crest with the game's shimmer and lettering, put together once for each picture of the game.
void draw_title(DevWindow* window, Painter& dc, int w, int h) {
    const TitleWide& title = window->title_crest.wide;
    const viewer_layout::Rect place = viewer_layout::fit_aspect(0, 0, w, h, 16, 9);
    dc.image(place.x, place.y, place.w, place.h, title.frame.data(), title.w, 0, 0, title.w, title.h);
}
// Draws the page that fills the view. False: no such page is up. The notices come later, in render_frame().
bool draw_whole_page(DevWindow* window, Painter& dc, int w, int h, const viewer_hud::Plan& hud,
                     bool& equipment_slots) {
    using viewer_whole_page::WholePage;
    const WholePage page = viewer_whole_page::whole_page(window, hud);
    switch (page) {
    case WholePage::none:
        return false;
    case WholePage::both_screens:
        draw_both_screens(window, dc, w, h);
        break;
    case WholePage::summon: {
        const viewer_scene::View& scene = window->scene;
        dc.picture(scene.pixels(), scene.place(w, h), scene.width(), scene.height());
        break;
    }
    case WholePage::white:
        dc.fill({0, 0, w, h}, window->pixels[256u * 192u] & 0xffffffu);
        break;
    case WholePage::system: {
        const auto* with_messages = window->messages.picture();
        draw_view_canvas(dc, w, h, with_messages ? *with_messages : window->system_canvas);
        break;
    }
    case WholePage::moving_trials:
        draw_moving_trials_page(window, dc, w, h, hud.wide);
        break;
    case WholePage::card: {
        const auto card = menu_view(window);
        draw_view_canvas(dc, w, h, *card.canvas);
        equipment_slots = viewer_notice::is_equipment_slots(*window, card);
        break;
    }
    case WholePage::title:
        draw_title(window, dc, w, h);
        break;
    }
    if (viewer_whole_page::can_have_clan_page(page)) {
        draw_clan_layer(window, dc, w, h);
    }
    return true;
}
// The small windows of the System menu, and Config on its way in, which may cover the whole view.
void draw_system_popup(DevWindow* window, Painter& dc, int w, int h) {
    using namespace viewer_system_menu;
    const auto& pixels = window->system_canvas;
    if (!is_view_canvas(pixels)) {
        return;
    }
    const bool is_transition = window->system_page == DevWindow::SystemPage::overlay;
    const bool has_config = window->system_transition.config_shown;
    const int first_column = is_transition ? viewer_system_transition::corner_left : bounds.x;
    const int left = has_config ? 0 : viewer_system_transition::popup_start(pixels, first_column);
    const int right = is_transition ? viewer_clan::width : bounds.x + bounds.w;
    const int top = has_config ? 0 : bounds.y;
    const int rows = has_config ? viewer_clan::height : bounds.h;
    const int x = left * w / viewer_clan::width;
    const int y = top * h / viewer_clan::height;
    const int drawn_width = right * w / viewer_clan::width - x;
    const int drawn_height = (top + rows) * h / viewer_clan::height - y;
    dc.image(x, y, drawn_width, drawn_height, pixels.data(), viewer_clan::width, left, top, right - left, rows, true,
             transparent);
}
// How this window draws each layer of the live scene. dev_window_layers.hpp says what each one is, and their order.
struct SceneLayers {
    DevWindow* window;
    Painter& canvas;
    int width; // of the 16:9 box
    int height;
    const viewer_hud::Plan& hud;

    void field() {
        const viewer_layout::Rect& main = hud.base.main;
        const int fine_width = static_cast<int>(window->fine_w);
        const int fine_height = static_cast<int>(window->fine_h);
        const int wide_width = static_cast<int>(window->wide_w);
        if (hud.wide.w > 0) {
            if (window->fine_w) {
                canvas.picture(window->fine_pixels.data(), hud.wide, fine_width, fine_height);
            } else {
                canvas.picture(window->wide.data(), hud.wide, wide_width, 192);
            }
        } else if (window->fine_w) {
            const int scale = fine_height / 192;
            const int side_columns = (wide_width - 256) / 2 * scale;
            canvas.image(main.x, main.y, main.w, main.h, window->fine_pixels.data(), fine_width, side_columns, 0,
                         256 * scale, 192 * scale);
        } else {
            canvas.screen(window->pixels.data() + 256u * 192u, main);
        }
    }

    void plates() {
        viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& place, uint32_t rgb) { cell(place, rgb); });
    }

    void helm() {
        if (hud.helm.w <= 0) {
            return;
        }
        viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& place, uint32_t rgb) {
            if (hud.helm.contains(place.x, place.y)) {
                cell(place, rgb);
            }
        });
    }

    void queue() { draw_queue(window, canvas, hud); }

    void part(const uint32_t* pixels, const viewer_layout::Rect& piece) {
        using viewer_roster::grid_h;
        using viewer_roster::grid_w;
        const viewer_layout::Rect box = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
        const int left = box.x + piece.x * box.w / grid_w;
        const int right = box.x + (piece.x + piece.w) * box.w / grid_w;
        const int top = box.y + piece.y * box.h / grid_h;
        const int bottom = box.y + (piece.y + piece.h) * box.h / grid_h;
        canvas.image(left, top, right - left, bottom - top, pixels, grid_w, piece.x, piece.y, piece.w, piece.h, true,
                     viewer_roster::clear);
    }

    void law_tab(const viewer_layout::Rect& place, int tab_width, int tab_height) {
        canvas.image(place.x, place.y, place.w, place.w * tab_height / tab_width, window->law_card_px.data(),
                     tab_width, 0, 0, tab_width, tab_height, true, viewer_law::card_clear);
    }

    void judge_card(int y) {
        const viewer_layout::Rect& home = hud.law_home;
        const int field_top = hud.anchor.y;
        inside({0, field_top, width, std::max(0, height - field_top)}, [&] {
            canvas.image(home.x, y, home.w, home.h, window->law_card_px.data(), hud.law_w, 0, 0, hud.law_w, hud.law_h,
                         true, viewer_law::card_clear);
        });
    }

    void cell(const viewer_layout::Rect& place, uint32_t rgb) { canvas.fill(place, rgb & 0xffffffu); }

    // Afterwards everything in the 16:9 box can be drawn on again.
    template <class Draw>
    void inside(const viewer_layout::Rect& place, Draw draw) {
        const SDL_Rect only{canvas.ox + place.x, canvas.oy + place.y, place.w, place.h};
        SDL_RenderSetClipRect(canvas.renderer, &only);
        draw();
        const SDL_Rect box{canvas.ox, canvas.oy, width, height};
        SDL_RenderSetClipRect(canvas.renderer, &box);
    }

    void overlay(const std::vector<uint32_t>& pixels, uint32_t clear) {
        if (is_view_canvas(pixels)) {
            canvas.image(0, 0, width, height, pixels.data(), viewer_clan::width, 0, 0, viewer_clan::width,
                         viewer_clan::height, true, clear);
        }
    }

    void system_popup() { draw_system_popup(window, canvas, width, height); }

    void clan_page() { draw_clan_layer(window, canvas, width, height); }
};
// The widescreen and single-screen picture inside the 16:9 box (w x h), as compose_single on Windows.
void compose_single(DevWindow* window, Painter& dc, int w, int h, bool& equipment_slots) {
    window->clan_layer = false;
    const viewer_hud::Plan hud = hud_plan(window, w, h);
    if (!draw_whole_page(window, dc, w, h, hud, equipment_slots)) {
        SceneLayers layers{window, dc, w, h, hud};
        viewer_layers::draw_layers(window, layers, hud, w, h);
    }
}
bool render_frame(DevWindow* window) {
    if(SDL_UpdateTexture(window->texture,nullptr,window->pixels.data(),256*4)!=0)return false;
    // One backbuffer composition, then one presentation; no visible erase.
    SDL_SetRenderDrawColor(window->renderer,0,0,0,255);
    SDL_RenderSetClipRect(window->renderer,nullptr);
    if(SDL_RenderClear(window->renderer)!=0)return false;
    int out_w=0,out_h=0;output_size(window,out_w,out_h);
    if(!single_screen(window)) { // stacked: both screens at one even scale
        const viewer_layout::Rect at=stacked_rect(out_w,out_h);
        const SDL_Rect to{at.x,at.y,at.w,at.h};
        if(at.w>0 && at.h>0 && SDL_RenderCopy(window->renderer,window->texture,nullptr,&to)!=0)return false;
        draw_key_help(window,out_w,out_h);
        draw_notice(window,at);
        draw_quit_hold(window,at);
        return true;
    }
    const viewer_layout::Rect box=layout_box(window,out_w,out_h);
    Painter& dc=window->painter;
    dc.renderer=window->renderer;dc.ox=box.x;dc.oy=box.y;dc.failed=false;
    const SDL_Rect clip{box.x,box.y,box.w,box.h};
    SDL_RenderSetClipRect(window->renderer,&clip);
    bool equipment_slots = false;
    compose_single(window, dc, box.w, box.h, equipment_slots);
    SDL_RenderSetClipRect(window->renderer,nullptr);
    if(dc.failed)return false;
    viewer_layout::Rect view=notice_view(window,box.w,box.h);view.x+=box.x;view.y+=box.y;
    draw_notice(window, view, equipment_slots);
    draw_quit_hold(window,view);
    return true;
}
// The graphics card can refuse a picture, for example after a sleep or while its driver starts again. The textures are
// made anew and the game goes on. When that is not enough the renderer is made anew, and after that the processor
// draws, as Windows goes over to GDI. Only when nothing has worked for some seconds does the window close (true).
bool give_up_after_lost_picture(DevWindow* window) {
    constexpr unsigned most_lost_pictures = 300; // five seconds
    constexpr unsigned pictures_between_tries = 60; // a second
    if (window->lost_pictures == 0) {
        std::fprintf(stderr, "DEV_WINDOW picture lost: %s\n", SDL_GetError());
    }
    ++window->lost_pictures;
    if (window->lost_pictures == 1) {
        recreate_texture(window);
    } else if (window->lost_pictures == 2) {
        make_renderer(window, true);
    } else if (window->lost_pictures % pictures_between_tries == 3) {
        make_renderer(window, false);
    }
    return window->lost_pictures >= most_lost_pictures;
}
// Before a new picture is painted. window->pixels has both DS screens already.
void observe_frame(DevWindow* window, const uint32_t* upper, const uint32_t* lower, const uint32_t* lower_wide,
                   unsigned lower_width, const int* ui_groups, unsigned ui_count, uint64_t frame) {
    viewer_new_picture::observe(window, {upper, lower, lower_wide, lower_width, ui_groups, ui_count, frame});
}
// Judge panel names and the Clan quest catalog: IVALICE_DEV_WIDE_ASSETS, else wide-assets.ivwa beside the game.
void load_wide_assets(DevWindow* window){
    auto load_assets=[&](const std::string& path){
        if(!window->law_assets.load(path.c_str()))return false;
        const auto catalog=std::filesystem::path(path).parent_path()/"clan-quests.bin"; // Linux paths are UTF-8 bytes
        window->clan_catalog.load(catalog.string().c_str());
        return true;
    };
    if(const char* chosen=std::getenv("IVALICE_DEV_WIDE_ASSETS");chosen && chosen[0] && chosen[1])load_assets(chosen);
    if(!window->law_assets.ok()){
        if(char* base=SDL_GetBasePath()){
            const std::string dir(base);SDL_free(base);
            for(const char* rel:{"wide-assets.ivwa","../wide-assets.ivwa"})if(load_assets(dir+rel))break;
        }
    }
    std::fprintf(stderr,"DEV_WINDOW_LAW assets=%d icons=%d\n",window->law_assets.ok()?1:0,window->law_assets.icons.ok()?1:0);
    window->fitting.page_art=window->law_assets.page_art.ok()?&window->law_assets.page_art:nullptr;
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
    {   // v0.4.3 (decision 3): only single-hud with IVALICE_DEV_WIDE (any non-empty value, as on Windows) opens the
        // single-screen (Widescreen) layout; any other value keeps the standard window, with a one-line note.
        const char* value=std::getenv("IVALICE_DEV_LAYOUT");const char* note=nullptr;
        window->layout=viewer_layout::parse(value,present("IVALICE_DEV_WIDE"),&note);
        if(note)std::fprintf(stderr,"DEV_WINDOW_LAYOUT value=%s: %s\n",value,note);
    }
    window->captures.configure();
    window->title_crest.load();
    // Standard: both screens at twice their size under the key help, or as large as this display allows.
    int width=512,height=768+viewer_place::stacked_band(96);
    if(SDL_Rect usable{};!single_screen(window) && SDL_GetDisplayUsableBounds(0,&usable)==0 && usable.h>0 && usable.h<height)
        viewer_place::largest_client(usable.w,usable.h,0,0,viewer_place::stacked_shape(viewer_place::stacked_band(96)),100,width,height);
    if(single_screen(window)) {
        load_wide_assets(window);
        SDL_Rect usable{0,0,1280,880};
        if(SDL_GetDisplayUsableBounds(0,&usable)!=0)usable={0,0,1280,880};
        viewer_layout::initial_size(usable.w,usable.h,width,height);
        std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=single info=%d client=%dx%d\n",
                     window->layout.info?1:0,width,height);
    }
    {
        window->controls=viewer_controls::load_from_environment();
        window->keys=window->controls.sdl_table();window->pad_map=window->controls.pad;window->actions=window->controls.sdl_actions();
    }
    // SDL has no text drawing here; the single-screen hint goes in the title.
    window->title=single_screen(window)?"Project Ivalice - R3 / I: DS screens   L3 / J: Clan or Judge   F11: full screen   Hold Esc: quit"
        :"Project Ivalice - Hold Esc: quit";
    window->handle=SDL_CreateWindow(window->title.c_str(),SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,width,height,SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!window->handle || !make_renderer(window,true)) {
        std::fprintf(stderr,"DEV_WINDOW create failed: %s\n",SDL_GetError());
        dev_window_destroy(window);return nullptr;
    }
    {
        SDL_RendererInfo info{};
        if(SDL_GetRendererInfo(window->renderer,&info)==0)
            std::fprintf(stderr,"DEV_WINDOW_SDL renderer=%s video=%s\n",info.name?info.name:"?",SDL_GetCurrentVideoDriver()?SDL_GetCurrentVideoDriver():"?");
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
    bool close=false;*buttons=window->clan_keys.pass(*buttons,clan_page_blocks(window),close);
    if(close)window->clan_page.toggle();
    if(system_panel(window) && window->system_page==DevWindow::SystemPage::slots)
        *buttons=viewer_system_slots::directions(window->system_slots,*buttons);
    dev_perf_add(DEV_PERF_WINDOW,measured);
    return 1;
}
DevTouch dev_window_touch(const DevWindow* window) {
    return window?window->touch.sample(window->frames):DevTouch{};
}
int dev_window_present(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame) {
    return dev_window_present_wide(window,upper,lower,lower,256,nullptr,0,frame);
}
int dev_window_present_wide(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame) {
    if(!window || !upper || !lower)return 0;
    uint64_t measured=dev_perf_clock();pump(window);check_quit_hold(window);
    if(window->closing) {dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    if(viewer_view_switch::take_picture(window)){
        std::memcpy(window->pixels.data(),upper,256*192*sizeof(uint32_t));
        std::memcpy(window->pixels.data()+256*192,lower,256*192*sizeof(uint32_t));
        if(single_screen(window))observe_frame(window,upper,lower,lower_wide,lower_width,ui_groups,ui_count,frame);
    }
    // A loaded save state (F8) moves the frame number back: drop short-tap latches set at
    // later frames, or those DS buttons stay pressed until the count catches up.
    if(frame<window->frames){window->latch_until.fill(0);window->touch.rewind();}
    window->frames=frame;
    window->slow_screen.frame_finished(Clock::now());
    const viewer_pacing::GameGoesOn goes_on{window->slow_screen};
    if(window->slow_screen.asks_for_screen())look_at_screen(window);
    // A slow screen shows the picture as soon as it can; waiting first would only make it later.
    const bool waits_first=window->present_on_time && !window->slow_screen.found();
    // Limit only the viewer to approximately real time; guest/device clocks
    // and headless runs retain their existing behavior.
    auto pace=[window,frame]() {
        const auto before=Clock::now();
        window->pacing.max_debt=window->slow_screen.max_debt();
        const auto due=window->pacing.deadline(frame,before);
        if(before<due) {
            std::this_thread::sleep_until(due);
            const auto after=Clock::now();
            dev_perf_pacing(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count()),
                            static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(due-before).count()));
        }
    };
    if(waits_first) {
        // Same schedule; the frame is shown at its slot (viewer_pacing::present_on_time).
        // The wait is not counted as window time.
        dev_perf_add(DEV_PERF_WINDOW,measured);
        pace();
        measured=dev_perf_clock();
    }
    // Fast-forward: draw about 60 pictures a second instead of every frame, so a screen that
    // waits for its refresh (SteamOS / gamescope) cannot hold the game at normal speed.
    // QA capture frames always draw. While a menu's next page is not ready (holding_menu_parent),
    // the previous finished picture stays on screen: nothing new is drawn or presented.
    const bool hold=still_picture(window);
    if(hold && window->captures.wants(frame)){
        const bool saved=window->captures.save_kept(frame);
        std::fprintf(stderr,"DEV_WINDOW_CAPTURE held frame=%llu (previous picture kept on screen%s)\n",
                     static_cast<unsigned long long>(frame),saved?", saved":", none kept to save");
    }
    if(hold || viewer_pacing::leaves_picture_out(*window,frame,Clock::now()) ||
       (!window->fast_paint.due(window->pacing.mode==Pacing::Mode::fast_forward,Clock::now()) && !window->captures.wants(frame))) {
        dev_perf_add(DEV_PERF_WINDOW,measured);
        if(window->audio.enabled())window->audio.present(audio_audible(window));
        if(!waits_first)pace();
        return 1;
    }
    const uint64_t painted=dev_perf_clock();
    if(!render_frame(window)) {
        if(give_up_after_lost_picture(window)){
            std::fprintf(stderr,"DEV_WINDOW present failed: %s\n",SDL_GetError());
            close_window(window);return 0;
        }
        dev_perf_add(DEV_PERF_WINDOW,measured);
        if(window->audio.enabled())window->audio.present(audio_audible(window));
        if(!waits_first)pace();
        return 1;
    }
    window->lost_pictures=0;
    const bool wanted=window->captures.wants(frame);
    if(wanted || window->captures.is_due_within(frame)){
        int w=0,h=0;output_size(window,w,h);
        std::vector<uint32_t> shot(static_cast<size_t>(std::max(0,w))*static_cast<size_t>(std::max(0,h)));
        if(w>0 && h>0 && SDL_RenderReadPixels(window->renderer,nullptr,SDL_PIXELFORMAT_RGB888,shot.data(),w*4)==0){
            if(wanted)window->captures.save(frame,shot.data(),w,h);
            window->captures.keep(shot.data(),w,h); // what a later held frame keeps on screen
        }else if(wanted)std::fprintf(stderr,"DEV_WINDOW_CAPTURE failed frame=%llu: %s\n",static_cast<unsigned long long>(frame),SDL_GetError());
    }
    window->slow_screen.picture_given(Clock::now());
    SDL_RenderPresent(window->renderer);
    window->slow_screen.picture_taken(Clock::now());
    window->presented_single=single_screen(window);
    dev_perf_add(DEV_PERF_PAINT,painted);dev_perf_painted(frame);
    dev_perf_add(DEV_PERF_WINDOW,measured);
    if(window->audio.enabled())window->audio.present(audio_audible(window));
    if(!waits_first)pace();
    return 1;
}
// 1 while the viewer shows a widescreen battle (the runtime then moves the battle HUD pieces to the
// widened edges); never in the classic view or while the Clan Trials card shows the game's 4:3 screen.
int dev_window_wide_hud(const DevWindow* window) {
    const viewer_view_switch::AskedView view(window);
    return window && moves_edge_pieces(window);
}
// v0.4.3 B + rework: the 16:9 picture without the game's windows while a Unit Info card replaces them (as Windows).
int dev_window_presented_ui(const DevWindow* window) {
    const viewer_view_switch::AskedView view(window);
    if(window && shows_widescreen(window) && window->dispatch.wants_board)return 3;
    if(window && window->battle_unit.is_open && shows_widescreen(window))return viewer_battle_unit::presented_mode;
    if(window && wants_bare_scene(window))return 5; // dev_bare_scene_mode: the shop without the game's list and words
    if(window && window->pub_cards.bare && window->wide_w>256u)return 5; // the Pub without the game's quest list, notice and footers (dev_pub_cards.hpp)
    if(!window)return 0;
    // The first render after loading is requested before the window has seen the Jobs page.
    if (job_resume::transition.take_request() && hud_mode(window) &&
        !window->layout.info && !shows_both_screens(window) && !trials_view(window)) {
        return 1;
    }
    const bool cards=shows_widescreen(window) && !shows_both_screens(window) && !trials_view(window) && window->wide_w>256u;
    // Both DS screens are up inside these two. Our page follows them at once, so its rows are asked for all the time: a
    // request takes two pictures, and those would show the hall with no page at all.
    const bool has_page_afterwards = window->ability_cards.native_page ||
                                     viewer_selected_unit::is_inside_recruit({window->guest_ram});
    const int rows=viewer_unit_info::rows_wanted((shows_widescreen(window) && has_page_afterwards) ||
           (cards && (window->jobs_cards.visible || window->ability_cards.visible || window->party_equipment.visible ||
           window->selected_unit.visible || window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
           window->selected_unit.holding_parent || window->selected_unit.preparing || window->unit_view.bridge ||
           (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id))),
           cards && window->roster_items,window->plain_roster.visible,cards && window->roster_sliding);
    const int request = scene_room::pack(rows, rows == 1 ? window->selected_unit.room() : scene_room::Room{});
    job_resume::transition.record_request(window->frames, request);
    return request;
}
int dev_window_full_pictures(const DevWindow* window){ // as Windows
    const viewer_view_switch::AskedView view(window);
    return window && hud_mode(window) && !shows_both_screens(window) && !trials_view(window) &&
           !house_view(window) && !window->title_crest.loaded();
}
int dev_window_shows_scenes(const DevWindow* window) {
    const viewer_view_switch::AskedView view(window);
    return window && hud_mode(window) && !classic_view(window);
}
void dev_window_scene(DevWindow* window, const uint32_t* pixels, unsigned width, unsigned height) {
    if (window) {
        window->scene.set(pixels, width, height);
    }
}
void dev_window_area_panel(DevWindow* window,int panel_top,int light,int upper_light){
    if(window){window->panel_top=panel_top;window->picture_light=light;window->upper_light=upper_light;}
}
void dev_window_presented_frame(DevWindow* window,int mode,int shifted_dial){
    if(window){
        window->frame_presented=scene_room::mode_of(mode);window->selected_unit.room_drawn=scene_room::room_of(mode);
        window->incoming_dial=shifted_dial;
    }
}
void dev_window_roster_floor(DevWindow*,const uint32_t* pixels,unsigned frame_width){
    viewer_jobs::floor_beyond={pixels,static_cast<int>(frame_width)};
}
void dev_window_guest_ram(DevWindow* window,const uint8_t* main_ram) {if(window)window->guest_ram=main_ram;}
int dev_window_wants_page_under_help(const DevWindow* window, int place[4]) {
    if (!window || !window->guest_ram || !window->party_equipment.wants_page_under_help({window->guest_ram})) {
        return 0;
    }
    constexpr auto help = viewer_party_equipment::help_window;
    place[0] = help.x;
    place[1] = help.y;
    place[2] = help.w;
    place[3] = help.h;
    return 1;
}
void dev_window_page_under_help_source(DevWindow* window, DevWindowBoardSource source) {
    if (window) {
        window->party_equipment.under_help.source = source;
    }
}
void dev_window_board_source(DevWindow* window,DevWindowBoardSource source){
    if(window)window->dispatch.board_source=source;
}
void dev_window_scaled_source(DevWindow* window,DevWindowScaledSource source,unsigned scale) {
    if(!window)return;
    window->scaled_source=source;
    const char* chosen=std::getenv("IVALICE_DEV_MENU_SPRITE_PACK");
    std::filesystem::path path;
    if(chosen && *chosen)path=chosen;
    else if(const char* battle=std::getenv("IVALICE_DEV_SPRITE_PACK");battle && *battle){
        path=battle;path.replace_extension(".ivms");
        std::error_code ec;
        if(!std::filesystem::is_regular_file(path,ec))return;
    }
    if(!path.empty())std::fprintf(stderr,"DEV_MENU_SPRITE_PACK scale=%u loaded=%u\n",scale,
                                  window->menu_pack.load(path.string().c_str(),scale)?1u:0u);
}
unsigned dev_window_take_state_request(DevWindow* window) {
    if(!window)return 0;
    const unsigned request=window->state_request;window->state_request=0;
    if(request)std::fprintf(stderr,"DEV_WINDOW_STATE_REQUEST action=%s frame=%llu\n",request==1?"save":"load",static_cast<unsigned long long>(window->frames));
    return request;
}
void dev_window_snapshot_loaded(DevWindow* window) {
    if (!window) {
        return;
    }
    window->audio.suspend(); // the sound from before must not run into the sound of the state
    reset_loaded_pages(window);
    window->presented_single = false;
}
void dev_window_notice(DevWindow* window,const char* text) {
    if(!window || !text || !window->handle)return;
    window->notice=text;
    window->notice_until=Clock::now()+std::chrono::milliseconds(viewer_notice::duration_ms(window->notice.size()));
}
void dev_window_destroy(DevWindow* window) {
    if(!window)return;
    if(window->initialized)
        std::fprintf(stderr,"DEV_WINDOW_PACING close frames=%llu dropped_debt=%llu wait=sleep_until\n",
                     static_cast<unsigned long long>(window->frames),static_cast<unsigned long long>(window->pacing.rebases));
    if(window->initialized)
        std::fprintf(stderr,"DEV_WINDOW_FAST_FORWARD undrawn_frames=%llu\n",static_cast<unsigned long long>(window->fast_paint.skipped));
    if(window->initialized)window->slow_screen.report();
    window->audio.close();window->sound_device.shutdown();
    for(const auto& controller:window->controllers)if(controller.handle)SDL_GameControllerClose(controller.handle);
    window->painter.release();
    if(window->texture)SDL_DestroyTexture(window->texture);
    if(window->renderer)SDL_DestroyRenderer(window->renderer);
    if(window->handle)SDL_DestroyWindow(window->handle);
    if(window->initialized)SDL_QuitSubSystem(subsystems);
    delete window;
}
