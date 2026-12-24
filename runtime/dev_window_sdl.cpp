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
#include "dev_battle_unit_info.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_last_step.hpp"
#include "dev_page_guard.hpp"
#include "dev_page_leaving.hpp"
#include "dev_card_jump.hpp"
#include "dev_hidden_window.hpp"
#include "dev_message_layer.hpp"
#include "dev_page_messages.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_party_equipment_view.hpp"
#include "dev_unit_info_view.hpp"
#include "dev_pub_cards.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_window_clan_spots.hpp"
#include "dev_bazaar_cards.hpp"
#include "dev_bazaar_new_item.hpp"
#include "dev_dispatch_view.hpp"
#include "dev_pub_trials.hpp"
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
    bool law_open=false;     // objective/law panel (J / L3 / helm click)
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
    bool last_input_pad=false;
    bool presented_single=false; // a single-screen picture is on screen (Windows: last_single_box)
    viewer_capture::Frames captures;
    Painter painter;
    // ---- widescreen (IVALICE_DEV_WIDE with the HUD layout), as in dev_window_win32.cpp ----
    bool wide_mode=false;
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
    bool clan_menu_prototype=false;
    std::vector<uint32_t> clan_paper;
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
    std::vector<uint32_t> system_canvas,system_paper;
    unsigned lost_pictures=0; // in a row, see give_up_after_lost_picture()
    bool shop_panel=false,shop_logged=false;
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
    viewer_pub_trials::Card trials_card;viewer_pub_trials::MovingPage trials_movement;bool trials_visible=false;int trials_logged=-1;
    viewer_auction_house::Card house_card;int house_logged=-1; // v0.4.3: the Auction House card (dev_auction_house.hpp)
    viewer_ability_cards::State ability_cards;
    bool auction_bidding_enabled=true;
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
    viewer_weak::Band weak;         // Weak / Half Damage / Immune / Absorb beside the attack preview (dev_window_weak.hpp)
    viewer_hud::CardPlace law_place; // where it stands while it is open
    unsigned law_slide=0;std::vector<uint32_t> law_card_px;
    viewer_fitting_room::BattlePageSlide bpage;std::vector<uint32_t> bpage_px;viewer_layout::Rect bpage_rect{};int bpage_w=0,bpage_h=0;
    viewer_fitting_room::Tracker fitting;int fitting_logged=-1;
    int page_logged=-1;
};

namespace {
constexpr Uint32 subsystems=SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER;
bool single_screen(const DevWindow* window) {return window->layout.mode==viewer_layout::Mode::single;}
// v0.4.3 (owner, decision 3 "Delete"): the widescreen HUD layout is the only single-screen layout.
bool hud_mode(const DevWindow* window) {return single_screen(window);}
// A soft reset has begun and the game has not drawn a picture since (viewer_hud::Restart): no page of ours, no held picture.
bool screens_white(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && window->restart.on;
}
// ---- which page the window presents (same rules as dev_window_win32.cpp) ----
bool bidding_view(const DevWindow* window){
    return window->bidding_page!=viewer_auction_bidding::Presentation::native && window->bidding_page!=viewer_auction_bidding::Presentation::both && window->wide_mode && hud_mode(window);
}
bool clan_prototype(const DevWindow* window){
    return window->clan_menu_prototype && hud_mode(window) && window->clan_transition.visible && !window->layout.info;
}
bool system_panel(const DevWindow* window){
    return window->system_page!=DevWindow::SystemPage::none && viewer_clan::is_drawn(window->system_canvas) &&
           window->wide_mode && hud_mode(window) && !window->layout.info;
}
// Save, Load, Config: a page for the whole window. The popups of the System menu leave the map around them.
bool has_whole_system_page(const DevWindow* window) {
    return system_panel(window) && window->system_page != DevWindow::SystemPage::menu &&
           window->system_page != DevWindow::SystemPage::overlay;
}
bool shop_card(const DevWindow* window){return window->shop_cards.visible && !window->layout.info && hud_mode(window);}
bool trials_view(const DevWindow* window){return window->trials_visible && window->wide_mode && hud_mode(window) && !window->layout.info;}
bool is_trials_page_moving(const DevWindow* window){
    return window->trials_movement.movement.is_moving() && window->wide_mode && hud_mode(window) && !window->layout.info;
}
bool house_view(const DevWindow* window){return window->house_card.visible && window->wide_mode && hud_mode(window) && !window->layout.info;}
bool pub_view(const DevWindow* window){return window->pub_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info;}
struct MenuView {
    const std::vector<uint32_t>* canvas=nullptr;
    const viewer_clan::Layout* hits=nullptr;
};
bool cards_on(const DevWindow* window){return window->wide_mode && hud_mode(window) && !window->layout.info;}
bool holding_menu_parent(const DevWindow* window){
    if(!cards_on(window))return false;
    if(bidding_view(window))return window->bidding_page==viewer_auction_bidding::Presentation::hold && !window->bidding_has_picture;
    if(window->fitting_cards.visible)return window->fitting_cards.page==viewer_fitting_cards::Page::opening;
    if(window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
       window->selected_unit.holding_parent)return true;
    return window->item_cards.hold_previous_parent;
}
// The Bazaar's card on its way over the live shop or off it (as Windows).
bool bazaar_sliding(const DevWindow* window){return window->bazaar_cards.visible && window->bazaar_cards.above && cards_on(window);}
// The Bazaar's "A new item is available" page (as Windows).
bool new_item_page(const DevWindow* window){return window->new_item.page && cards_on(window);}
bool new_item_view(const DevWindow* window){return new_item_page(window) && window->new_item.visible && window->frame_presented==5;}
MenuView open_menu_view(const DevWindow* window){
    if(window->bazaar_cards.visible && !window->bazaar_cards.above && cards_on(window))return {&window->bazaar_cards.canvas,&window->bazaar_cards.hits};
    if(window->dispatch.visible)return {&window->dispatch.canvas,&window->dispatch.hits};
    if(bidding_view(window) && !window->layout.info){
        using Page=viewer_auction_bidding::Presentation;
        const auto& card=window->bidding_card;
        if(window->bidding_page==Page::live || window->bidding_current)return {&card.canvas,&card.hits};
        return {holding_menu_parent(window)?nullptr:&window->bidding_fade,&card.hits};
    }
    if(holding_menu_parent(window)){
        // While a menu's first readable page is not ready, the previous finished picture stays on
        // screen with every pointer action disabled (dev_window_present_wide skips the repaint, as
        // the Windows viewer does). Only when nothing was presented yet is the opening card drawn.
        static const viewer_clan::Layout no_targets{};
        return {window->fitting_cards.visible && !window->presented_single?&window->fitting_cards.canvas:nullptr,&no_targets};
    }
    if(window->fitting_cards.visible && cards_on(window))return {&window->fitting_cards.canvas,&window->fitting_cards.hits};
    if(window->jobs_cards.visible && cards_on(window))return {&window->jobs_cards.canvas,&window->jobs_cards.hits};
    if(window->ability_cards.visible && cards_on(window))return {&window->ability_cards.picture(),&window->ability_cards.hits};
    if(window->party_equipment.visible && cards_on(window))return {&window->party_equipment.canvas,&window->party_equipment.hits};
    if(clan_prototype(window))return {&window->clan_transition.canvas,&window->clan_transition.hits};
    if(shop_card(window))return {&window->shop_cards.canvas,&window->shop_cards.hits};
    if(window->item_cards.visible && cards_on(window))return {&window->item_cards.canvas,&window->item_cards.hits};
    if(window->selected_unit.visible && cards_on(window))return {&window->selected_unit.canvas,&window->selected_unit.hits};
    if(trials_view(window))return {&window->trials_card.canvas,&window->trials_card.hits};
    if(house_view(window))return {&window->house_card.canvas,&window->house_card.hits};
    if(window->plain_roster.visible && cards_on(window))return {&window->plain_roster.canvas,&window->plain_roster.hits};
    return {};
}
// The open card, once it has a picture. Until then the game's own screens are shown.
MenuView ready_menu_view(const DevWindow* window){
    const MenuView card=open_menu_view(window);
    return card.canvas && !viewer_clan::is_drawn(*card.canvas)?MenuView{}:card;
}
bool merchant_layout(const DevWindow* window){
    return window->shop_panel && (window->shop.reserve_layout() || window->fitting.active);
}
viewer_card_owner::Frame merchant_frame(const DevWindow* window){
    using viewer_card_owner::Family;
    viewer_card_owner::Frame f;
    f.hud=hud_mode(window);
    f.classic=window->wide_mode && f.hud && window->layout.info;
    const MenuView live=ready_menu_view(window);
    f.card=live.canvas!=nullptr;
    f.card_family=live.canvas==&window->shop_cards.canvas?Family::shop:
                  live.canvas==&window->fitting_cards.canvas?Family::fitting:Family::none;
    f.merchant=merchant_layout(window);
    f.battle=viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w));
    f.holding_parent=holding_menu_parent(window);
    f.shop_visit=window->shop.visit.list!=0;
    f.fitting_room=window->fitting_room_owner;
    f.shop_list=window->shop.active && !window->shop.visit.list;
    f.unit_page=window->fitting.active;
    return f;
}
viewer_card_owner::Show merchant_show(const DevWindow* window){
    return viewer_card_owner::decide(merchant_frame(window),window->held_family);
}
MenuView page_view(const DevWindow* window){
    const MenuView live=ready_menu_view(window);
    if(window->unit_view.use){
        static const viewer_clan::Layout no_targets{};
        return {&window->unit_view.out,window->unit_view.live_card && live.hits?live.hits:&no_targets};
    }
    if(window->unit_view.game)return {}; // a Unit Info card whose rows still show the game's windows: the game's picture
    if(live.canvas)return live;
    if(!window->held_card.empty() && merchant_show(window)==viewer_card_owner::Show::held){
        static const viewer_clan::Layout no_targets{};
        return {&window->held_card,&no_targets};
    }
    return live;
}
// The card with the game's messages over it that it does not show itself (dev_message_layer.hpp).
MenuView menu_view(const DevWindow* window) {
    const MenuView page = page_view(window);
    if (page.canvas && window->messages.picture()) {
        return {window->messages.picture(), &window->messages.hits()};
    }
    return page;
}
// A page is unsure for a moment: the last finished picture stays and takes no click (dev_page_guard.hpp).
bool is_page_held(const DevWindow* window) {
    return window->page_guard.is_holding() && !window->layout.info && !screens_white(window);
}
bool page_needs_ds_places(const DevWindow* window) {
    viewer_hud::PageState page;
    page.is_reserved = merchant_layout(window);
    const bool has_page = menu_view(window).canvas != nullptr && !window->shop_cards.is_room_only;
    page.is_on_screen = has_page || is_page_held(window);
    page.has_player_left = window->shop.player_left;
    return viewer_hud::page_needs_ds_places(page);
}
bool classic_view(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && (window->layout.info || window->party_equipment.native_pair || window->dispatch.native_pair || window->pub_cards.native_pair ||
           window->ability_cards.native_page || window->new_item.native_pair || window->item_cards.native_pair ||
           viewer_selected_unit::is_inside_recruit({window->guest_ram}) ||
           window->clan_transition.native_pair || window->messages.has_unreadable_message() || window->bidding_page==viewer_auction_bidding::Presentation::both);
}
// Both DS screens are really on the window, not only wanted by a page that is unsure for a moment. The runtime asks this
// one: while the last picture stays, it goes on drawing for 16:9, so nothing starts from a wrong place afterwards.
bool shows_both_screens(const DevWindow* window) {
    return classic_view(window) && !is_page_held(window);
}
// Which Unit Info picture the window wants this frame, and the presenter's choice for this frame's rows (as Windows).
void update_unit_view(DevWindow* window,const uint32_t* wide,uint64_t frame){
    int want=0;const std::vector<uint32_t>* card=nullptr;uint64_t id=0;bool between=false;
    if(cards_on(window) && !classic_view(window) && !trials_view(window)){
        const MenuView ready=ready_menu_view(window);
        const auto* c=ready.canvas;
        const bool holding=window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
                           window->selected_unit.holding_parent ||
                           (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id);
        if(c==&window->jobs_cards.canvas){want=1;card=c;id=viewer_card_number::change_jobs;}
        else if(c==&window->ability_cards.picture()){want=1;card=c;id=window->ability_cards.layout_id();}
        else if(c==&window->party_equipment.canvas){want=1;card=c;id=window->party_equipment.layout_id();}
        else if(c==&window->selected_unit.canvas){
            want=1;card=c;
            id=window->selected_unit.why==16?viewer_card_number::manual_sort:
               window->selected_unit.why>=7?viewer_card_number::unit_menu:viewer_card_number::roster_card;
        }
        else if(!c && holding)want=1;
        else if(c==&window->plain_roster.canvas)want=2;
        else if(c==&window->item_cards.canvas && viewer_selected_unit::is_roster_behind(viewer_shop::Ram{window->guest_ram})){
            // The Item List over the roster. The roster card waits, and the list leaves as on the DS.
            window->unit_view.set_aside(window->fitting.unit.record);
            if(!window->unit_view.slide_in(*c,window->item_cards.coming,window->frame_presented,wide,static_cast<int>(window->wide_w)))
                window->unit_view.slide_out(*c,window->item_cards.slide,window->frame_presented,wide,static_cast<int>(window->wide_w));
            return;
        }
        else if(c){window->unit_view.reset();return;} // another card (shop...) owns the picture: nothing held over it
        between=!card && !window->party_equipment.native_pair && !window->item_cards.native_pair && !window->item_cards.hold_previous_parent &&
                window->unit_view.can_bridge() && viewer_selected_unit::command_or_idle(viewer_shop::Ram{window->guest_ram});
    }
    window->unit_view.returning(viewer_shop::Ram{window->guest_ram}.u32(viewer_fitting_room::unit_ptr_addr),
                                viewer_fitting_room::info_light(window->pixels.data()));
    const bool was=window->unit_view.use,game=window->unit_view.game;
    window->unit_view.update(want,card,id,window->frame_presented,wide,static_cast<int>(window->wide_w),between);
    if(window->unit_view.use!=was || window->unit_view.game!=game)
        std::fprintf(stderr,"DEV_WINDOW_UNIT_VIEW use=%d game=%d want=%d rows=%d id=%llu lag=%d frame=%llu\n",window->unit_view.use?1:0,
                     window->unit_view.game?1:0,want,window->frame_presented,static_cast<unsigned long long>(id),window->unit_view.lag,
                     static_cast<unsigned long long>(frame));
}
void classic_rects(int w,int h,viewer_layout::Rect& top,viewer_layout::Rect& bottom){
    const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,w,h,512,192);
    top={r.x,r.y,r.w/2,r.h};
    bottom={r.x+r.w/2,r.y,r.w-r.w/2,r.h};
}
// Output pixels (they differ from window units on HiDPI).
void output_size(const DevWindow* window,int& w,int& h){
    w=h=0;
    if(SDL_GetRendererOutputSize(window->renderer,&w,&h)!=0)w=h=0;
}
// The two screens of the stacked (Standard) window under its key-help band, in output pixels.
viewer_layout::Rect stacked_rect(int w,int h){
    return viewer_notice::stacked_display(w,h,viewer_place::stacked_band(96*viewer_notice::band_scale(h)));
}
// The 16:9 box the HUD layouts live in (whole output otherwise).
viewer_layout::Rect layout_box(const DevWindow* window,int w,int h){
    if(!hud_mode(window))return {0,0,w,h};
    return viewer_hud::layout_box(w,h);
}
// Plan for an area of w x h (the box), with everything of ours, also what makes way for a window of the game at the moment.
viewer_hud::Plan whole_hud_plan(const DevWindow* window,int w,int h){
    viewer_hud::Plan p=viewer_hud::plan(w,h,window->hud,window->layout.info,window->law_open,static_cast<int>(window->wide_w),&window->ui);
    if(merchant_layout(window) && viewer_card_owner::legacy_geometry(merchant_show(window))){
        const viewer_shop::Layout L=viewer_shop::layout(w,h);
        if(L.ok() && p.wide.w>0 && viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w))){
            if (window->fitting.active) p.cover = viewer_fitting_room::battle_page_rect(p.wide,L.pw,L.panel.h,L.ph);
        }
    }
    p.panels=window->place_card.cover(w,h);
    const int first=p.law_home.y;
    if(p.queue && window->names.visible()){p.panels[0]=window->names.cover(w,h);viewer_names::Names::make_room(p);}
    window->law_place.hold(p,first);
    return p;
}
viewer_hud::Plan hud_plan(const DevWindow* window, int w, int h) {
    viewer_hud::Plan plan = whole_hud_plan(window, w, h);
    window->make_way.leave_out_what_is_gone(plan);
    return plan;
}
// Pointer (box coordinates) -> stacked lower-screen coordinates for the current single-screen plan.
viewer_layout::Point single_touch(const DevWindow* window,int w,int h,int x,int y){
    if(bidding_view(window) && window->bidding_page!=viewer_auction_bidding::Presentation::preview && window->bidding_page!=viewer_auction_bidding::Presentation::watch){
        if(!window->layout.info && window->bidding_page==viewer_auction_bidding::Presentation::modal && w>0 && h>0){
            const int sx=int(int64_t(x)*viewer_clan::width/w)-(viewer_clan::width-256)/2;
            const int sy=int(int64_t(y)*viewer_clan::height/h)-(viewer_clan::height-192)/2;
            if(window->bidding_state.retire_area.contains(sx,sy))return {sx,sy+192};
        }
        return {};
    }
    if (has_whole_system_page(window) && window->messages.picture()) {
        return viewer_clan::touch(window->messages.hits(), w, h, x, y);
    }
    if(system_panel(window)){
        if(window->system_page==DevWindow::SystemPage::cover || window->system_page==DevWindow::SystemPage::overlay)return {};
        if(window->system_page!=DevWindow::SystemPage::menu || w<=0 || h<=0 ||
           viewer_system_menu::bounds.contains(int(int64_t(x)*viewer_clan::width/w),int(int64_t(y)*viewer_clan::height/h)))
            return viewer_clan::touch(window->system_hits,w,h,x,y);
        return viewer_hud::to_stacked(hud_plan(window,w,h),x,y,&window->ui);
    }
    if(const auto card=menu_view(window);card.hits)return viewer_clan::touch(*card.hits,w,h,x,y);
    if(window->wide_mode && !window->layout.info && window->title_crest.shown && window->title_crest.wide.valid()){
        const TitleWide& t=window->title_crest.wide;
        const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,w,h,16,9);
        if(r.w<=0 || !r.contains(x,y))return {};
        int dx=0,dy=0;
        if(!t.to_ds(static_cast<int>(static_cast<int64_t>(x-r.x)*t.w/r.w),static_cast<int>(static_cast<int64_t>(y-r.y)*t.h/r.h),dx,dy))return {};
        return {dx,viewer_layout::screen_h+dy};
    }
    if(pub_view(window)){
        // Only the card's own places: the game's tab bar and footers are not in the picture, so the room beside the
        // card must not answer for them.
        bool covered=false;
        if(window->messages.picture())return viewer_clan::touch(window->messages.hits(),w,h,x,y);
        return window->pub_cards.touch(w,h,x,y,covered);
    }
    if(new_item_view(window)){
        bool covered=false;
        const viewer_layout::Point p=window->new_item.touch(w,h,x,y,covered);
        if(covered)return p;
    }
    return viewer_hud::to_stacked(hud_plan(window,w,h),x,y,&window->ui);
}
// Actions on the painted card (DS buttons); everything else follows its stylus map.
uint32_t menu_button_at(const DevWindow* window,int w,int h,int x,int y){
    if(w<=0 || h<=0 || x<0 || x>=w || y<0 || y>=h || system_panel(window))return 0;
    const auto* canvas=page_view(window).canvas;
    if(canvas && canvas==&window->unit_view.out)canvas=window->unit_view.live_card?ready_menu_view(window).canvas:nullptr;
    if(!canvas)return 0;
    const int cx=int(int64_t(x)*viewer_clan::width/w),cy=int(int64_t(y)*viewer_clan::height/h);
    if (window->messages.covers(cx, cy)) {
        return 0; // a click on the message, not on what lies under it
    }
    if(canvas==&window->bidding_card.canvas && window->bidding_page==viewer_auction_bidding::Presentation::live &&
       window->bidding_state.input_ready)
        return window->bidding_card.key_at(cx,cy)&viewer_pad::DS_BUTTON_MASK;
    if(canvas==&window->fitting_cards.canvas)return window->fitting_cards.key_at(cx,cy)&viewer_pad::DS_BUTTON_MASK;
    if(canvas==&window->jobs_cards.canvas)return window->jobs_cards.key_at(cx,cy)&viewer_pad::DS_BUTTON_MASK;
    if(canvas==&window->selected_unit.canvas)return window->selected_unit.button_at(cx,cy)&viewer_pad::DS_BUTTON_MASK;
    if(canvas==&window->ability_cards.picture())return window->ability_cards.key_at(cx,cy)&viewer_pad::DS_BUTTON_MASK;
    if(canvas==&window->shop_cards.canvas && window->shop_cards.confirm_at(cx,cy))return DEV_BUTTON_A;
    return 0;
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
bool viewer_active(const DevWindow* window) {return window->focused && !window->minimized;}
bool audio_audible(const DevWindow* window) {
    return viewer_active(window) && window->pacing.mode!=Pacing::Mode::fast_forward;
}
void cancel_pointer(DevWindow* window){window->touch.cancel();}
void toggle_info(DevWindow* window){
    if(bidding_view(window))cancel_pointer(window);
    window->map_dial.toggle(window->layout.info);
}
void toggle_law(DevWindow* window){window->law_open=!window->law_open;window->hud.law_auto=0;window->law_cards.popup.left=0;}
// The open clan page is in the picture on screen (window->clan_layer): not in the two-screen view, not where nothing drew it.
bool clan_page_blocks(const DevWindow* window){
    return window->clan_layer && window->clan_page.blocks() && window->wide_mode && hud_mode(window) && !window->layout.info && !classic_view(window);
}
// J / L3: the law card in a battle, the clan page on the area map, nothing elsewhere.
void card_key(DevWindow* window){
    if(!hud_mode(window))return;
    switch(viewer_clan_page::key_target(window->hud.page==viewer_hud::Page::battle,window->clan_layer && window->clan_page.visible())){
        case viewer_clan_page::Key::law:toggle_law(window);break;
        case viewer_clan_page::Key::clan:if(window->clan_page.toggle() && window->clan_page.open)cancel_pointer(window);break;
        case viewer_clan_page::Key::none:break;
    }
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
    const uint32_t pressed=held&~window->held,released=window->held&~held;
    window->held=held;
    // Host-only R2 hold: the same fast-forward as holding Tab.
    if(pressed&viewer_pad::VIEWER_HOST_FAST){window->audio.suspend();window->pacing.press();}
    if(released&viewer_pad::VIEWER_HOST_FAST)window->pacing.release();
    // Host-only pad buttons (right / left stick click); removed before the game sees buttons.
    if((pressed&viewer_pad::VIEWER_HOST_INFO) && single_screen(window))toggle_info(window);
    if(pressed&viewer_pad::VIEWER_HOST_LAW)card_key(window);
    if(pressed&viewer_pad::DS_BUTTON_MASK)window->law_cards.popup.player_input=true;
    for(unsigned bit=0;bit<12;++bit)
        if(pressed&(1u<<bit))window->latch_until[bit]=window->frames+3;
}
void latch_game_buttons(DevWindow* window,uint32_t mask){
    for(unsigned bit=0;bit<12;++bit)if(mask&(1u<<bit))window->latch_until[bit]=window->frames+3;
}
void clear_input(DevWindow* window) {
    window->held=0;window->down.fill(false);window->latch_until.fill(0);
    window->quit_hold.release();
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
// A left-button press/move/release in window units (single-screen layouts).
void single_pointer(DevWindow* window,int kind,int wx,int wy){ // kind: 0 down, 1 move, 2 up
    if(kind==0)window->law_cards.popup.player_input=true;
    int x=wx,y=wy;output_point(window,x,y);
    int out_w=0,out_h=0;output_size(window,out_w,out_h);
    viewer_layout::Point point{-1,-1};
    if(classic_view(window)){
        // Classic view: the right-hand (lower) screen is the stylus, as on the DS.
        const viewer_layout::Rect box=layout_box(window,out_w,out_h);
        viewer_layout::Rect top,bottom;classic_rects(box.w,box.h,top,bottom);
        bottom.x+=box.x;bottom.y+=box.y;
        if(bottom.contains(x,y) && !is_page_held(window))point={(x-bottom.x)*256/std::max(1,bottom.w),192+(y-bottom.y)*192/std::max(1,bottom.h)};
    }else{
        const viewer_layout::Rect box=layout_box(window,out_w,out_h);
        x-=box.x;y-=box.y;
        const int w=box.w,h=box.h;
        const bool card=system_panel(window) || bidding_view(window) || menu_view(window).hits;
        if(kind==0){
            if(window->clan_layer){ // the clan button and its page: the top layer, never a stylus tap
                const auto hit=window->clan_page.hit(w,h,x,y);
                if(hit==viewer_clan_page::Hit::toggle && window->clan_page.toggle() && window->clan_page.open)cancel_pointer(window);
                if(hit!=viewer_clan_page::Hit::none)return;
            }
            if(const uint32_t button=menu_button_at(window,w,h,x,y)){latch_game_buttons(window,button);return;}
            if(!card && hud_mode(window) && hud_plan(window,w,h).helm.contains(x,y)){toggle_law(window);return;}
        }
        point=single_touch(window,w,h,x,y);
        if(kind==0){
            const viewer_hud::Plan plan=hud_plan(window,w,h);
            const bool refused=card?point.x<0:hud_mode(window) && viewer_hud::refused_point(plan,x,y,&window->ui);
            const bool edge=!card && !refused && hud_mode(window) && viewer_hud::edge_point(plan,x,y,&window->ui);
            const auto now=Clock::now();
            const bool ignored=edge && now<window->edge_until;
            if(ignored)point={-1,-1};else if(edge)window->edge_until=now+std::chrono::milliseconds(500);
            std::fprintf(stderr,"DEV_WINDOW_CLICK frame=%llu client=%d,%d size=%dx%d wide=%u touch=%d,%d%s\n",
                         static_cast<unsigned long long>(window->frames),x,y,w,h,window->wide_w,point.x,
                         point.y>=192?point.y-192:-1,refused?" refused":ignored?" edge-ignored":edge?" edge":"");
        }
    }
    if(kind==0){if(viewer_active(window))window->touch.press(point.x,point.y,window->frames);}
    else{window->touch.move(point.x,point.y);if(kind==2)window->touch.release();}
}
// Window units -> the stacked 256x384 pair; outside it {-1,-1}, which lifts the stylus (as on Windows).
viewer_layout::Point stacked_point(DevWindow* window,int x,int y){
    output_point(window,x,y);
    int w=0,h=0;output_size(window,w,h);
    const viewer_layout::Rect at=stacked_rect(w,h);
    if(at.w<=0 || at.h<=0 || !at.contains(x,y))return {-1,-1};
    return {(x-at.x)*256/at.w,(y-at.y)*384/at.h};
}
void handle_event(DevWindow* window,const SDL_Event& event) {
    const Uint32 id=SDL_GetWindowID(window->handle);
    switch(event.type) {
    case SDL_QUIT:close_window(window);break;
    case SDL_RENDER_DEVICE_RESET:
        if(!recreate_texture(window)) {
            std::fprintf(stderr,"DEV_WINDOW renderer reset failed: %s\n",SDL_GetError()); // the next picture tries again
        }
        break;
    case SDL_RENDER_TARGETS_RESET:window->painter.release();break;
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
        if(single_screen(window)){
            if(event.type==SDL_MOUSEBUTTONDOWN && !window->focused)break;
            single_pointer(window,event.type==SDL_MOUSEBUTTONDOWN?0:2,event.button.x,event.button.y);
            break;
        }
        if(const auto at=stacked_point(window,event.button.x,event.button.y);event.type==SDL_MOUSEBUTTONDOWN){
            if(viewer_active(window))window->touch.press(at.x,at.y,window->frames);
        }else{
            window->touch.move(at.x,at.y);
            window->touch.release();
        }
        break;
    case SDL_MOUSEMOTION:
        if(event.motion.windowID!=id)break;
        if(single_screen(window)){if(window->touch.held)single_pointer(window,1,event.motion.x,event.motion.y);}
        else{const auto at=stacked_point(window,event.motion.x,event.motion.y);window->touch.move(at.x,at.y);}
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
            } else if(window->quit_hold.held) {
                window->quit_hold.release();
            }
        } else if(hud_mode(window) && down && code==SDL_SCANCODE_J) {
            card_key(window);
        } else if(single_screen(window) && code==SDL_SCANCODE_I) {
            if(down)toggle_info(window); // held I never falls through to a mapped game button
        } else if(single_screen(window) && down && code==SDL_SCANCODE_F11) {
            window->fullscreen=!window->fullscreen;
            SDL_SetWindowFullscreen(window->handle,window->fullscreen?SDL_WINDOW_FULLSCREEN_DESKTOP:0);
        } else if(code>=0 && static_cast<unsigned>(code)<window->actions.size() && window->actions[static_cast<unsigned>(code)]) {
            if(down)window->state_request=window->actions[static_cast<unsigned>(code)];
        } else if(code>=0 && code<SDL_NUM_SCANCODES) {
            if(down && !window->down[static_cast<unsigned>(code)])window->last_input_pad=false;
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
            else if(viewer_active(window)){controller.buttons|=bit;window->last_input_pad=true;}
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
// Save-state answer or start message near the top of the play view: the same box, place and duration
// as draw_notice on Windows.
void draw_notice(DevWindow* window,const viewer_layout::Rect& view){
    if(window->notice.empty() || Clock::now()>=window->notice_until || view.w<=0 || view.h<=0)return;
    const int size=viewer_notice::letter_size(view.h);
    const viewer_notice::Text text=viewer_notice::text(window->notice,size,viewer_notice::text_room(view.w,size));
    const viewer_layout::Rect box=viewer_notice::box(view,size,text.w,text.h());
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
// The widescreen and single-screen picture inside the 16:9 box (w x h), as compose_single on Windows.
// The clan page is the top layer of every page it opens on. A page that is not drawn here takes no button and no click.
void draw_clan_layer(DevWindow* window,Painter& dc,int w,int h){
    if(!window->clan_page.visible() || !hud_mode(window) || window->clan_page.canvas.size()!=static_cast<size_t>(viewer_clan::width)*viewer_clan::height)return;
    dc.image(0,0,w,h,window->clan_page.canvas.data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,viewer_clan_page::clear);
    window->clan_layer=true;
}
void compose_single(DevWindow* window,Painter& dc,int w,int h){
    window->clan_layer=false;
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=window->pixels.data()+256u*192u;
    if(classic_view(window)){
        viewer_layout::Rect top,bottom;classic_rects(w,h,top,bottom);
        dc.image(top.x,top.y,top.w,top.h,upper,256,0,0,256,192);
        dc.image(bottom.x,bottom.y,bottom.w,bottom.h,lower,256,0,0,256,192);
        return;
    }
    if (window->scene.is_shown()) {
        const viewer_scene::View& scene = window->scene;
        dc.picture(scene.pixels(), scene.place(w, h), scene.width(), scene.height());
        draw_clan_layer(window, dc, w, h);
        return;
    }
    if(screens_white(window)){
        dc.fill({0,0,w,h},lower[0]&0xffffffu);return;
    }
    const viewer_hud::Plan hud=hud_plan(window,w,h);
    const viewer_layout::Plan& plan=hud.base;
    if (has_whole_system_page(window)) {
        const auto* with_messages = window->messages.picture();
        dc.image(0,0,w,h,(with_messages ? *with_messages : window->system_canvas).data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height);
        draw_clan_layer(window,dc,w,h);
        return;
    }
    if(is_trials_page_moving(window) && hud.wide.w>0){
        draw_moving_trials_page(window,dc,w,h,hud.wide);
        draw_clan_layer(window,dc,w,h);
        return;
    }
    if(const auto card=menu_view(window);card.canvas &&
       card.canvas->size()==static_cast<size_t>(viewer_clan::width)*viewer_clan::height){
        dc.image(0,0,w,h,card.canvas->data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height);
        draw_clan_layer(window,dc,w,h);
        return;
    }
    const viewer_card_owner::Show show=merchant_show(window);
    if(window->wide_mode && !window->layout.info && window->title_crest.shown){
        auto& crest=window->title_crest;
        if(crest.wide.valid()){
            const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,w,h,16,9);
            dc.image(r.x,r.y,r.w,r.h,crest.wide.frame.data(),crest.wide.w,0,0,crest.wide.w,crest.wide.h);
            return;
        }
        crest.update(lower);
        const int width=plan.main.w*4/3;
        dc.image(plan.main.x+(plan.main.w-width)/2,plan.main.y,width,plan.main.h,crest.frame.data(),crest.width,0,0,crest.width,crest.height);
        return;
    }
    const auto draw_field=[&](){
        if(hud.wide.w>0){
            if(window->fine_w)dc.picture(window->fine_pixels.data(),hud.wide,static_cast<int>(window->fine_w),static_cast<int>(window->fine_h));
            else dc.picture(window->wide.data(),hud.wide,static_cast<int>(window->wide_w),192);
        }else if(window->fine_w){
            const int n=static_cast<int>(window->fine_h)/192;
            const int inset=(static_cast<int>(window->wide_w)-256)/2*n;
            dc.image(plan.main.x,plan.main.y,plan.main.w,plan.main.h,window->fine_pixels.data(),static_cast<int>(window->fine_w),inset,0,256*n,192*n);
        }else dc.screen(lower,plan.main);
    };
    draw_field();
    // Battle HUD: lip, gold marker and helm plate, then the queue sprites, then the law panel.
    // What the DS shows on its upper screen fades with that screen (viewer_clan_page::panel_fade).
    const viewer_clan_page::PanelFade fade=viewer_clan_page::panel_fade(window->upper_light,window->picture_light,window->hud.own_opacity());
    dc.light=fade.light;
    const viewer_layout::Rect& helm=hud.helm;
    viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){dc.fill(r,rgb&0xffffffu);});
    auto draw_helm=[&](){ // the helm plate's own fills again (it stays above the Judge card)
        if(helm.w<=0)return;
        viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){if(helm.contains(r.x,r.y))dc.fill(r,rgb&0xffffffu);});
    };
    if(hud.queue)draw_queue(window,dc,hud);
    if(hud.queue && window->names.visible() && !window->make_way.is_gone(viewer_make_way::unit_label)){
        const viewer_layout::Rect box=viewer_layout::fit_aspect(0,0,w,h,16,9);const viewer_layout::Rect& r=viewer_names::label_part;
        const uint32_t* px=window->names.draw(((hud.browse_cx>=0?hud.browse_cx:hud.marker_cx)-box.x)*viewer_roster::grid_w/std::max(1,box.w)).px.data();
        const int x0=box.x+r.x*box.w/viewer_roster::grid_w,x1=box.x+(r.x+r.w)*box.w/viewer_roster::grid_w;
        const int y0=box.y+r.y*box.h/viewer_roster::grid_h,y1=box.y+(r.y+r.h)*box.h/viewer_roster::grid_h;
        dc.image(x0,y0,x1-x0,y1-y0,px,viewer_roster::grid_w,r.x,r.y,r.w,r.h,true,viewer_roster::clear);
    }
    if(hud.law_tab.w>0 && window->law.ok && window->law_assets.font.ok() && window->law_slide==0){
        static_assert(viewer_law::tab_w==viewer_hud::law_tab_w,"law tab width");
        const int tw=viewer_law::tab_w,th=viewer_law::tab_height(window->law,window->law_assets);
        const viewer_layout::Rect& to=hud.law_tab;
        window->law_card_px.assign(static_cast<size_t>(tw)*th,0);
        viewer_law::render_tab(window->law,window->law_assets,window->law_card_px.data(),tw,th);
        dc.image(to.x,to.y,to.w,to.w*th/tw,window->law_card_px.data(),tw,0,0,tw,th,true,viewer_law::card_clear);
    }
    const bool broken_law=window->law_cards.shown;
    const bool law_card=(broken_law?!window->law_line.text.empty():window->law.ok) && window->law_assets.font.ok() && hud.law_home.w>0;
    const auto draw_law_card=[&](){
        if(!law_card || window->law_slide<=0)return;
        // The Judge card slides down from the battlefield's top edge into place under the Judge button.
        const int cw=hud.law_w,ch=hud.law_h;
        window->law_card_px.assign(static_cast<size_t>(cw)*ch,0);
        if(broken_law)viewer_broken::render(window->law_cards.page,window->law_line.text.c_str(),window->law_assets.font,window->law_card_px.data(),cw,ch);
        else viewer_law::render_card(window->law,window->law_assets,window->law_card_px.data(),cw,ch);
        const viewer_layout::Rect& home=hud.law_home;
        const int top_edge=hud.anchor.y;
        const int y0=viewer_hud::law_slide_y(home.y,home.h,top_edge,window->law_slide);
        const SDL_Rect clip{dc.ox,dc.oy+top_edge,w,std::max(0,h-top_edge)}; // rows above the battlefield stay hidden
        SDL_RenderSetClipRect(dc.renderer,&clip);
        dc.image(home.x,y0,home.w,home.h,window->law_card_px.data(),cw,0,0,cw,ch,true,viewer_law::card_clear);
        const SDL_Rect box{dc.ox,dc.oy,w,h};
        SDL_RenderSetClipRect(dc.renderer,&box);
        draw_helm(); // the card slides out from behind the Judge button
    };
    if(fade.opacity<255){ // see-through panels: the same field once more over the finished ones, so overlapping parts fade as one
        draw_law_card();
        dc.light=viewer_clan_page::light_full;dc.opacity=255-fade.opacity;
        draw_field();
        dc.opacity=255;
    }
    dc.light=viewer_clan_page::light_full; // the placing card follows the page by itself
    if(window->place_card.visible()){
        const uint32_t* px=window->place_card.draw().px.data();
        const viewer_layout::Rect box=viewer_layout::fit_aspect(0,0,w,h,16,9);
        for(const viewer_layout::Rect& r:{viewer_roster::card_part,viewer_roster::box_part}){
            const int x0=box.x+r.x*box.w/viewer_roster::grid_w,x1=box.x+(r.x+r.w)*box.w/viewer_roster::grid_w;
            const int y0=box.y+r.y*box.h/viewer_roster::grid_h,y1=box.y+(r.y+r.h)*box.h/viewer_roster::grid_h;
            dc.image(x0,y0,x1-x0,y1-y0,px,viewer_roster::grid_w,r.x,r.y,r.w,r.h,true,viewer_roster::clear);
        }
    }
    if(fade.opacity==255){dc.light=fade.light;draw_law_card();}
    dc.light=viewer_clan_page::light_full;
    window->make_way.fade(hud, [&](const viewer_layout::Rect& place, int opacity) {
        const SDL_Rect only{dc.ox + place.x, dc.oy + place.y, place.w, place.h};
        SDL_RenderSetClipRect(dc.renderer, &only);
        dc.opacity = opacity;
        draw_field();
        dc.opacity = 255;
        const SDL_Rect box{dc.ox, dc.oy, w, h};
        SDL_RenderSetClipRect(dc.renderer, &box);
    });
    if(merchant_layout(window) && hud_mode(window) && viewer_card_owner::legacy_geometry(show)){
        const viewer_shop::Layout L=viewer_shop::layout(w,h);
        const bool battle_page=L.ok() && hud.cover.w>0 && window->fitting.active;
        if(battle_page && window->bpage.redraw){
            const int ww=viewer_fitting_room::wide_page_w(L.pw),wh=viewer_fitting_room::wide_page_h;
            window->bpage_px.assign(static_cast<size_t>(ww)*static_cast<size_t>(wh),0);
            const viewer_shop::ItemIcons* icons=window->law_assets.icons.ok()?&window->law_assets.icons:nullptr;
            viewer_fitting_room::render_wide(window->fitting,window->bpage_px.data(),L.pw,L.ph,icons,&window->icon_memory,
                                             window->law_assets.page_art.ok()?&window->law_assets.page_art:nullptr,&window->law_assets);
            window->bpage_w=ww;window->bpage_h=wh;
        }
        if(battle_page)window->bpage_rect=hud.cover;
    }
    if(window->bpage.slide>0 && !window->bpage_px.empty() && hud_mode(window) && hud.wide.w>0){
        // Battle Unit Info panel, sliding in from the field's left edge; the part left of the field stays hidden.
        const viewer_layout::Rect& r=window->bpage_rect;
        const int x0=viewer_hud::law_slide_y(r.x,r.w,hud.wide.x,window->bpage.slide);
        const SDL_Rect clip{dc.ox+hud.wide.x,dc.oy,std::max(0,w-hud.wide.x),h};
        SDL_RenderSetClipRect(dc.renderer,&clip);
        dc.image(x0,r.y,r.w,r.h,window->bpage_px.data(),window->bpage_w,0,0,window->bpage_w,window->bpage_h,true,viewer_fitting_room::wide_clear);
        const SDL_Rect box{dc.ox,dc.oy,w,h};
        SDL_RenderSetClipRect(dc.renderer,&box);
    }
    // v0.4.3 (decision 3): no info pop-up is drawn here: with I / R3 on, widescreen shows the classic view (above).
    if(pub_view(window) && window->pub_cards.canvas.size()==static_cast<size_t>(viewer_clan::width)*viewer_clan::height)
        dc.image(0,0,w,h,(window->messages.picture()?*window->messages.picture():window->pub_cards.canvas).data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,viewer_pub_cards::clear);
    if(bazaar_sliding(window) && window->bazaar_cards.overlay.size()==static_cast<size_t>(viewer_clan::width)*viewer_clan::height)
        dc.image(0,0,w,h,window->bazaar_cards.overlay.data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,viewer_bazaar::State::clear);
    if(new_item_view(window) && window->new_item.overlay.size()==static_cast<size_t>(viewer_clan::width)*viewer_clan::height)
        dc.image(0,0,w,h,window->new_item.overlay.data(),viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height,true,viewer_new_item::clear);
    if(system_panel(window) && (window->system_page==DevWindow::SystemPage::menu || window->system_page==DevWindow::SystemPage::overlay) &&
       !window->system_transition.main_shown && window->system_canvas.size()==static_cast<size_t>(viewer_clan::width)*viewer_clan::height){
        using namespace viewer_system_menu;
        const bool transition=window->system_page==DevWindow::SystemPage::overlay;
        const bool config = window->system_transition.config_shown; // may cover the whole picture
        const int left=config?0:viewer_system_transition::popup_start(window->system_canvas,
            transition?viewer_system_transition::corner_left:bounds.x);
        const int right=transition?viewer_clan::width:bounds.x+bounds.w;
        const int top = config ? 0 : bounds.y;
        const int rows = config ? viewer_clan::height : bounds.h;
        const int x0=left*w/viewer_clan::width,x1=right*w/viewer_clan::width;
        const int y0=top*h/viewer_clan::height,y1=(top+rows)*h/viewer_clan::height;
        dc.image(x0,y0,x1-x0,y1-y0,window->system_canvas.data(),viewer_clan::width,left,top,right-left,rows,true,transparent);
    }
    draw_clan_layer(window,dc,w,h);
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
    compose_single(window,dc,box.w,box.h);
    SDL_RenderSetClipRect(window->renderer,nullptr);
    if(dc.failed)return false;
    viewer_layout::Rect view=notice_view(window,box.w,box.h);view.x+=box.x;view.y+=box.y;
    draw_notice(window,view);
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
// ---- per-frame card updates (same order and rules as dev_window_present_wide on Windows) ----
void update_merchant_cards(DevWindow* window,const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,uint64_t frame){
    const bool rewind=frame<window->frames;
    if(rewind){
        window->shop_cards.reset();window->fitting_cards.reset();window->jobs_cards.reset();
        window->party_equipment.reset();window->selected_unit.reset();window->ability_cards.reset();
        window->item_cards.reset();
    }
    window->fitting_room_owner=false;
    const uint32_t* paper=window->system_paper.empty()?nullptr:window->system_paper.data();
    const int stride=static_cast<int>(window->wide_w);
    const bool fitting=viewer_fitting_cards::guest_owner(window->guest_ram,window->fitting_cards.visible,upper,lower);
    window->fitting_room_owner=fitting;
    window->fitting_cards.update(upper,lower,wide,stride,window->fitting,window->law_assets,window->icon_memory,fitting,window->guest_ram,paper);
    if(fitting){
        window->selected_unit.reset();window->party_equipment.reset();window->ability_cards.reset();
        window->shop_cards.reset();window->item_cards.reset();window->jobs_cards.reset();
        return;
    }
    // While Change Equipment has the screen, its question included, no other Unit Menu card may claim the frame. The slots
    // of Set Abilities stay behind after a visit, and between inventory and slots the game's step is 0 as there: its card
    // took one picture (4344), and the Equipment card dissolved into the bare windows and back.
    if(viewer_party_equipment::has_screen({window->guest_ram})){window->jobs_cards.reset();window->ability_cards.reset();}
    else{
        window->jobs_cards.update(upper,lower,wide,stride,window->fitting,window->law_assets,window->icon_memory,window->guest_ram);
        window->ability_cards.update(upper,lower,wide,stride,window->fitting,window->law_assets,window->icon_memory,window->guest_ram);
    }
    if(window->jobs_cards.visible || window->ability_cards.visible || window->ability_cards.holding_parent || window->ability_cards.native_page){
        window->party_equipment.reset();window->selected_unit.reset();
        window->shop_cards.reset();window->item_cards.reset();
        return;
    }
    window->party_equipment.update(upper,lower,wide,stride,window->fitting,window->law_assets,
                                   window->icon_memory,window->guest_ram);
    {   // Diagnostic: one line per change of what the Equipment reader saw and the view decided.
        const auto& e=window->party_equipment;
        const int now=int(e.seen)*16+int(e.seen_question)*4+(e.visible?2:0)+(e.native_pair?1:0);
        if(now!=window->logged_equipment){
            window->logged_equipment=now;
            std::fprintf(stderr,"DEV_WINDOW_EQUIPMENT page=%d question=%d visible=%d native=%d held=%d frame=%llu\n",
                         int(e.seen),int(e.seen_question),e.visible?1:0,e.native_pair?1:0,e.question_held?1:0,
                         static_cast<unsigned long long>(frame));
        }
    }
    if(window->party_equipment.visible && window->party_equipment.leaving){
        // Back to the Unit Menu: the Equipment card stays only until the Unit Menu card can draw.
        window->shop_cards.reset();window->item_cards.reset();
        window->selected_unit.update(upper,lower,wide,stride,window->fitting,window->law_assets,
                                     window->icon_memory,window->guest_ram);
        if(window->selected_unit.visible)window->party_equipment.reset();
        else window->selected_unit.reset();
        return;
    }
    if(window->party_equipment.visible || window->party_equipment.holding_parent || window->party_equipment.native_pair){
        window->selected_unit.reset();window->shop_cards.reset();window->item_cards.reset();
        return;
    }
    if(window->fitting.tracking)window->shop_cards.reset();
    else window->shop_cards.update(upper,lower,wide,stride,window->shop,window->law_assets,window->guest_ram);
    const bool roster=window->fitting.active && window->fitting.unit_menu && window->fitting.unit.ok &&
                      window->fitting.step==viewer_fitting_room::Step::choose_unit;
    window->item_cards.update(upper,lower,window->shop,&window->law_assets,paper,roster,window->guest_ram);
    if(window->shop_cards.visible || window->item_cards.visible || window->item_cards.native_pair || window->item_cards.hold_previous_parent)
        window->selected_unit.reset();
    else
        window->selected_unit.update(upper,lower,wide,stride,window->fitting,window->law_assets,
                                     window->icon_memory,window->guest_ram);
}
bool other_card(const DevWindow* window){
    return window->dispatch.visible || window->dispatch.native_pair || window->hud.clan_open || window->shop_cards.visible ||
           window->item_cards.visible || window->fitting_cards.visible || window->jobs_cards.visible || window->ability_cards.visible ||
           window->ability_cards.holding_parent || window->selected_unit.visible || window->selected_unit.holding_parent ||
           window->party_equipment.visible || window->party_equipment.holding_parent ||
           clan_prototype(window) || system_panel(window) || bidding_view(window);
}
void update_trials_card(DevWindow* window,uint64_t frame){
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=upper+256*192;
    const bool other=other_card(window) || window->bazaar_cards.visible;
    const bool usable=cards_on(window) && !other && frame>=window->frames;
    const viewer_pub_trials::Page page=usable?viewer_pub_trials::trials_page(window->guest_ram):viewer_pub_trials::Page::none;
    window->trials_visible=page!=viewer_pub_trials::Page::none;
    window->trials_movement.update(usable && window->wide_w>256u,window->trials_visible,viewer_hud::clan_upper(upper)?upper:nullptr);
    if(window->trials_visible)window->trials_card.draw(upper,lower,viewer_hud::clan_upper(upper),window->wide.data(),
                                                       static_cast<int>(window->wide_w),&window->ui);
    else window->trials_card.reset();
    const int logged=static_cast<int>(page);
    if(logged!=window->trials_logged){
        window->trials_logged=logged;
        static const char* const names[]={"none","list","notice"};
        std::fprintf(stderr,"DEV_PUB_TRIALS page=%s sheet=%d frame=%llu\n",names[logged],viewer_hud::clan_upper(upper)?1:0,
                     static_cast<unsigned long long>(frame));
    }
}
// v0.4.3: the Auction House card (same rule as dev_window_win32.cpp's update_house_card).
void update_house_card(DevWindow* window,uint64_t frame){
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=upper+256*192;
    const bool other=other_card(window) || window->bazaar_cards.visible || window->trials_visible;
    if(cards_on(window) && !other && frame>=window->frames &&
       viewer_auction_house::shows(window->hud.page==viewer_hud::Page::auction,window->hud.memory,upper,
                                   window->house_card.visible))
        window->house_card.update(upper,lower);
    else window->house_card.reset();
    const auto& c=window->house_card;
    const int state=c.visible?c.level*8+c.rows:-1;
    if(state!=window->house_logged){
        window->house_logged=state;
        std::fprintf(stderr,"DEV_AUCTION_HOUSE visible=%d level=%d rows=%d frame=%llu\n",c.visible?1:0,c.level,c.rows,
                     static_cast<unsigned long long>(frame));
    }
}
void update_pub_card(DevWindow* window,uint64_t frame){
    const uint32_t* lower=window->pixels.data()+256*192;
    // In the two-screen view (I) the card is not shown, but it follows on, so the 16:9 picture is right at once on the way back.
    if(!window->wide_mode || !hud_mode(window) || other_card(window) || frame<window->frames || window->trials_visible)window->pub_cards.reset();
    else window->pub_cards.update(lower,window->guest_ram,
        {window->pixels.data(),&window->law_assets.font,&window->clan_catalog});
    const int page=static_cast<int>(window->pub_cards.page);
    if(page!=window->pub_logged){
        window->pub_logged=page;
        static const char* const names[]={"none","list","notice","held","moving"};
        static_assert(sizeof(names)/sizeof(names[0])==static_cast<size_t>(viewer_pub_cards::Page::moving)+1,"one name per Pub card page");
        std::fprintf(stderr,"DEV_PUB_CARD page=%s row=%d quest=%d bare=%d frame=%llu\n",names[page],window->pub_cards.row,
                     static_cast<int>(window->pub_cards.quest),window->pub_cards.bare?1:0,static_cast<unsigned long long>(frame));
    }
}
// The clan page (dev_window_clan_page.hpp) on the two maps: only on the map itself, never with a card or menu up.
bool clan_page_allowed(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && !window->layout.info && !system_panel(window) && !bidding_view(window) &&
           !pub_view(window) && !menu_view(window).hits && !menu_view(window).canvas && !holding_menu_parent(window);
}
// On the other pages with the clan sheet it lies over the page's own card.
bool clan_layer_allowed(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && !classic_view(window) && !bidding_view(window);
}
void update_clan_page(DevWindow* window,uint64_t frame){
    if(frame<window->frames){window->clan_page.reset();window->clan_follows=false;} // a save state was loaded
    static const viewer_clan_page::KeyFrames keys(std::getenv("IVALICE_DEV_CARD_KEYS"));
    if(keys.has(frame))card_key(window);
    // Two independent proofs of the page: the location panel the renderer laid out, and the game's own area map widget
    // (on the world map: the game's Main Menu tag, and its map widgets).
    using viewer_clan_page::Spot;
    const Spot was=window->clan_page.spot();
    Spot spot=viewer_clan_spots::read(window->guest_ram,window->system_page,window->clan_follows);
    const bool on_map=spot==Spot::none,layer=!on_map || was==Spot::menu || was==Spot::key; // also while it leaves such a page
    const int panel=on_map && viewer_page_memory::area_map(window->guest_ram)?window->panel_top:-1;
    if(on_map && viewer_page_memory::world_map(window->guest_ram) &&
       viewer_clan_page::menu_tag(window->pixels.data()+256*192,window->picture_light))spot=Spot::world;
    window->clan_page.update({layer?clan_layer_allowed(window):clan_page_allowed(window),panel,window->picture_light,window->pixels.data(),
                              {&window->law_assets,&window->clan_catalog,-1},window->last_input_pad,spot});
    const auto& c=window->clan_page;
    const int state=!c.visible()?0:c.shown<viewer_clan_page::slide_frames?1:c.page==0?2:c.page<viewer_clan_page::slide_frames?3:4;
    if(state!=window->clan_page_logged){ // one line per change (diagnostic)
        window->clan_page_logged=state;
        static const char* const names[]={"none","strip_moving","strip","page_moving","page"};
        std::fprintf(stderr,"DEV_CLAN_PAGE state=%s open=%d spot=%d panel=%d light=%d frame=%llu\n",names[state],c.open?1:0,
                     static_cast<int>(c.spot()),panel,window->picture_light,static_cast<unsigned long long>(frame));
    }
}
bool update_bidding_card(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame){
    using Page=viewer_auction_bidding::Presentation;
    if(frame<window->frames || !window->wide_mode || !hud_mode(window) || !window->auction_bidding_enabled){
        if(window->bidding_page==Page::modal)cancel_pointer(window);
        window->bidding_state={};
        window->bidding_page=Page::native;
        window->bidding_has_picture=false;
    }
    if(!window->wide_mode || !hud_mode(window) || !window->auction_bidding_enabled)return false;
    const auto previous=window->bidding_page;
    window->bidding_page=window->bidding_state.update(upper,lower,window->guest_ram);
    const int preview_light=window->bidding_page==Page::native?viewer_auction_preview::decide(upper,lower,window->guest_ram):-1;
    if(preview_light>=0)window->bidding_page=Page::preview;
    if((preview_light>=0)!=window->auction_preview_logged){
        window->auction_preview_logged=preview_light>=0;
        std::fprintf(stderr,"DEV_AUCTION_PREVIEW shown=%d light=%d frame=%llu\n",preview_light>=0?1:0,preview_light,
                     static_cast<unsigned long long>(frame));
    }
    if((previous==Page::native && window->bidding_page!=Page::native) ||
       (previous==Page::modal && window->bidding_page!=Page::modal) ||
       (previous!=window->bidding_page && (previous==Page::watch || window->bidding_page==Page::watch)))cancel_pointer(window);
    const auto& state=window->bidding_state;
    window->bidding_current=false;
    auto positions=[&](){
        return window->last_input_pad?viewer_auction_bidding::controller_positions(window->controls.pad):
                                      viewer_auction_bidding::native_positions;
    };
    switch(window->bidding_page){
        case Page::native:window->bidding_has_picture=false;return false;
        case Page::both:window->bidding_has_picture=false;break; // the two DS screens (classic_view)
        case Page::modal:
        case Page::closing_modal:
            window->bidding_card.draw_modal(window->bidding_page==Page::closing_modal?upper:lower);
            window->bidding_current=true;window->bidding_has_picture=true;
            break;
        case Page::preview:
            window->bidding_card.draw_preview(lower,upper,preview_light,positions(),window->last_input_pad);
            window->bidding_current=true;window->bidding_has_picture=true;
            break;
        case Page::watch:
            window->bidding_card.draw_watch(upper,lower,state.light,positions(),window->last_input_pad);
            window->bidding_current=true;
            window->bidding_has_picture=true;
            break;
        case Page::live:
            window->bidding_card.draw(upper,lower,positions(),window->last_input_pad);
            window->bidding_has_picture=true;
            break;
        case Page::black:
            window->bidding_fade.assign(viewer_clan::width*viewer_clan::height,0);
            break;
        case Page::hold:
            if(state.upper_light>=0 && state.lower_light>=0){
                window->bidding_card.draw_transition(upper,lower,state.upper_light,state.lower_light,positions(),window->last_input_pad);
                window->bidding_current=true;window->bidding_has_picture=true;
                break;
            }
            if(window->bidding_has_picture){
                const auto& card=window->bidding_card.canvas;
                window->bidding_fade.resize(card.size());
                const int light=window->bidding_state.light;
                std::transform(card.begin(),card.end(),window->bidding_fade.begin(),[light](uint32_t p){
                    return light==16?p:viewer_fitting_cards::native_fade(p,light);
                });
            }
            break;
    }
    return true;
}
void update_menu_cards(DevWindow* window,bool wide,uint64_t frame){
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=upper+256*192;
    const bool bidding=update_bidding_card(window,upper,lower,frame);
    const bool unit_card=window->jobs_cards.visible || window->ability_cards.visible ||
                         window->ability_cards.holding_parent || window->selected_unit.visible || window->selected_unit.holding_parent ||
                         window->party_equipment.visible || window->party_equipment.holding_parent;
    if(frame<window->frames || window->fitting_cards.visible || unit_card || bidding){
        window->clan_transition.reset();
        window->system_slots={};window->quick_save={};window->ledger_exit.reset();window->name_prompt.reset();
        window->system_transition={};
        window->system_page=DevWindow::SystemPage::none;
    }
    if(window->fitting_cards.visible || unit_card || bidding)return;
    if(!window->hud.clan_open){
        if(!window->clan_paper.empty()){window->system_paper.swap(window->clan_paper);window->clan_paper.clear();}
        window->clan_row=-1;
    }
    else if(viewer_clan_transition::home_ready(upper,lower)){
        if(window->clan_paper.empty())window->clan_paper.assign(lower,lower+256*192);
        const int row=viewer_clan::home_row(lower);
        if(row>=0)window->clan_row=row;
    }
    const auto* clan_paper=window->clan_paper.empty()?nullptr:window->clan_paper.data();
    if(hud_mode(window))
        window->clan_transition.update(upper,lower,wide?window->wide.data():nullptr,window->wide_w,
            window->hud.clan_open,clan_paper,{&window->law_assets,&window->clan_catalog,window->clan_row},{window->guest_ram});
    using Page=DevWindow::SystemPage;
    window->system_page=Page::none;
    if(window->wide_mode && hud_mode(window) && window->law_assets.font.ok()){
        if(viewer_quick_save::compose(window->quick_save,{window->guest_ram},frame,
                                      {&window->law_assets},window->system_canvas,window->system_hits)){
            window->ledger_exit.reset();window->name_prompt.reset();
            window->system_page=Page::quick_save;
            window->system_transition={};
            window->system_slots={};
            return;
        }
        if(viewer_wide_sheets::compose(window->ledger_exit,window->name_prompt,{window->guest_ram},
                                        frame,upper,lower,{&window->law_assets},window->system_canvas,window->system_hits)){
            window->system_page=Page::wide_sheet;
            window->system_transition={};
            window->system_slots={};
            return;
        }
        viewer_system_slots::update(window->system_slots,lower,wide?window->wide.data():nullptr,window->wide_w,{window->guest_ram});
        const auto* paper=window->system_paper.empty()?nullptr:window->system_paper.data();
        viewer_clan::DrawData data{&window->law_assets};
        auto& hits=window->system_hits;
        auto& canvas=window->system_canvas;
        auto commands=viewer_system_menu::commands({window->guest_ram});
        auto& config_motion = window->system_transition.config_motion;
        config_motion.read({window->guest_ram});
        if(viewer_system_slots::active(window->system_slots)){
            viewer_system_slots::compose(window->system_slots,upper,lower,canvas,paper,data,hits,wide?window->wide.data():nullptr,window->wide_w);
            window->system_page=Page::slots;
        } else if (viewer_config_opening::draw_settled_page(config_motion, lower,
                                                            {wide ? window->wide.data() : nullptr,
                                                             static_cast<int>(window->wide_w)},
                                                            paper, data, canvas, hits)) {
            window->system_page=Page::config;
        }else if(viewer_system_menu::matches(lower,commands)){
            if(commands.other_system())viewer_system_menu::compose(lower,data,canvas,hits,commands.box);
            else viewer_system_menu::compose(lower,data,canvas,hits);
            window->system_page=Page::menu;
        }
        window->system_page=viewer_system_transition::step(window->system_transition,window->system_page,
            upper,lower,wide?window->wide.data():nullptr,window->wide_w,canvas,hits,data,paper,commands,
            window->system_slots,{window->guest_ram});
        viewer_slot_message_bar::draw(window->system_slots, window->system_page, canvas);
        auto& motion=window->system_transition;
        if(wide){
            viewer_system_transition::hold_main(motion,motion.main_wide,window->wide.data(),static_cast<int>(window->wide_w));
            if(window->fine_w)viewer_system_transition::hold_main(motion,motion.main_fine,window->fine_pixels.data(),
                static_cast<int>(window->fine_w),static_cast<int>(window->fine_h/192u));
        }
    }
}
void update_card_hold(DevWindow* window,uint64_t frame){
    using namespace viewer_card_owner;
    if(frame<window->frames){window->held_card.clear();window->held_family=Family::none;}
    const Frame f=merchant_frame(window);
    const Family next=next_held(f,window->held_family);
    if(f.card && next!=Family::none){
        const MenuView live=ready_menu_view(window);
        if(live.canvas)window->held_card=*live.canvas;
    }
    if(next==Family::none)window->held_card.clear();
    window->held_family=window->held_card.empty()?Family::none:next;
    if(!window->wide_mode)return;
    const Show show=decide(f,window->held_family);
    window->hud.card_frame(show==Show::card || show==Show::held);
    if(show==Show::held && window->logged_show!=Show::held)window->hold_since=frame;
    if(show!=window->logged_show || window->held_family!=window->logged_held){
        if(window->logged_show==Show::held && show!=Show::held)
            std::fprintf(stderr,"DEV_WINDOW_CARD_HOLD family=%s frames=%llu end=%llu\n",name(window->logged_held),
                         static_cast<unsigned long long>(frame-window->hold_since),static_cast<unsigned long long>(frame));
        std::fprintf(stderr,"DEV_WINDOW_SHOW show=%s held=%s visit=%d fitting_room=%d list=%d unit=%d frame=%llu\n",name(show),
                     name(window->held_family),f.shop_visit?1:0,f.fitting_room?1:0,f.shop_list?1:0,f.unit_page?1:0,
                     static_cast<unsigned long long>(frame));
        window->logged_show=show;window->logged_held=window->held_family;
    }
}
// A page of ours asks for the last finished picture while it opens or leaves (as Windows).
bool page_keeps_picture(const DevWindow* window){
    return single_screen(window) && window->presented_single &&
        viewer_unit_info::still_picture(holding_menu_parent(window),
        window->selected_unit.entering || window->selected_unit.leaving ||
        (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id),window->unit_view) && !screens_white(window);
}
// The last finished picture stays on screen: nothing is drawn or presented.
bool still_picture(const DevWindow* window) {
    return page_keeps_picture(window) || (is_page_held(window) && single_screen(window) && window->presented_single);
}
// What this picture is drawn from, in the order compose_single asks, and one line for each wrong moment (dev_last_step.hpp).
viewer_last_step::View shown_view(const DevWindow* window){
    using namespace viewer_last_step;
    if(classic_view(window)){
        const Page asks=window->party_equipment.native_pair?Page::equipment:window->dispatch.native_pair?Page::dispatch:
                        window->ability_cards.native_page?Page::abilities:window->item_cards.native_pair?Page::items:
                        window->pub_cards.native_pair?Page::pub:window->new_item.native_pair?Page::new_item:
                        window->clan_transition.native_pair?Page::clan:
                        window->bidding_page==viewer_auction_bidding::Presentation::both?Page::auction:Page::other;
        return {Kind::both,window->layout.info?Page::none:asks,window->layout.info};
    }
    if(screens_white(window))return {Kind::white,Page::none,false};
    if(has_whole_system_page(window))
        return {Kind::system,Page::none,false};
    if(const auto card=page_view(window);card.canvas)return {Kind::card,page_of(*window,card.canvas),false};
    // Cards laid over the live scene.
    if(pub_view(window))return {Kind::card,Page::pub,false};
    if(window->pub_cards.between)return {Kind::scene,Page::pub,false,true};
    if(bazaar_sliding(window))return {Kind::card,Page::bazaar,false};
    if(new_item_view(window))return {Kind::card,Page::new_item,false};
    if(window->wide_mode && window->title_crest.shown)return {Kind::title,Page::none,false};
    return {Kind::scene,Page::none,false};
}
// What the game's messages lie over: a page or card for the whole window, or the Pub's cards over the live scene.
MenuView page_under_messages(const DevWindow* window) {
    if (has_whole_system_page(window)) {
        return {&window->system_canvas, &window->system_hits};
    }
    const MenuView card = page_view(window);
    if (!card.canvas && pub_view(window)) {
        return {&window->pub_cards.canvas, &window->pub_cards.hits};
    }
    return card;
}
// The last thing drawn over a page of ours, before the watchers look at it.
void update_messages(DevWindow* window, uint64_t frame) {
    if (!window->wide_mode || !hud_mode(window)) {
        window->messages.forget();
        return;
    }
    const MenuView card = page_under_messages(window);
    auto page = viewer_last_step::page_of(*window, card.canvas);
    if (card.canvas == &window->pub_cards.canvas) {
        page = viewer_last_step::Page::pub;
    } else if (card.canvas == &window->system_canvas) {
        page = viewer_last_step::Page::system;
    }
    const auto shown = viewer_page_messages::of_pages(*window, page, {window->guest_ram});
    const uint32_t* upper = window->pixels.data();
    window->messages.update({window->guest_ram}, shown, card.canvas, card.hits, {upper}, {upper + 256u * 192u});
    if (window->messages.has_new_message()) {
        viewer_message_layer::print(stderr, window->messages, viewer_last_step::name(page), frame);
    }
}
void watch_last_step(DevWindow* window,uint64_t frame){
    if (!window->wide_mode || !hud_mode(window)) {
        window->last_step.reset();
        window->last_screens.forget();
        window->hidden_window.forget();
        window->page_guard.forget();
        window->page_leaving.forget();
        window->card_jump.forget();
        return;
    }
    window->last_screens.read(window->pixels.data(),2u*256u*192u);
    viewer_last_step::Finding found[2];
    const int n=window->last_step.see(frame,shown_view(window),page_keeps_picture(window),window->last_screens.blank,found);
    for(int i=0;i<n;++i)viewer_last_step::print(stderr,found[i],frame,window->last_screens.changed);

    const viewer_last_step::View view = shown_view(window);
    const bool has_last_picture = single_screen(window) && window->presented_single;
    const auto guarded = window->page_guard.see({frame, view, window->last_screens.blank, has_last_picture});
    if (guarded.is_finished) {
        viewer_page_guard::print(stderr, guarded, frame);
    }
    const auto left = window->page_leaving.see(view, {window->guest_ram}, window->last_screens.blank);
    if (left.end != viewer_page_leaving::End::none) {
        viewer_page_leaving::print(stderr, left, frame);
    }
    const auto* page = view.kind == viewer_last_step::Kind::card ? menu_view(window).canvas : nullptr;
    const auto jump = window->card_jump.see(view.page, page);
    if (jump.kind != viewer_card_jump::Kind::none) {
        viewer_card_jump::print(stderr, jump, frame);
    }
    const auto hidden = window->hidden_window.see({window->guest_ram}, page, window->pixels.data() + 256u * 192u);
    if (hidden.is_hidden) {
        viewer_hidden_window::print(stderr, hidden, viewer_last_step::name(view.page), frame);
    }
}
// Everything the Windows viewer does with a new frame before painting it.
// Every page of ours is shut and forgets its pictures, as if it had never been open.
void forget_pages(DevWindow* window){
    if(window->bidding_page==viewer_auction_bidding::Presentation::modal)cancel_pointer(window);
    window->clan_transition.reset();
    window->fitting_cards.reset();
    window->jobs_cards.reset();
    window->selected_unit.reset();
    window->party_equipment.reset();
    window->ability_cards.reset();
    window->shop_cards.reset();
    window->item_cards.reset();
    window->pub_cards.reset();window->clan_page.reset();
    window->bazaar_cards.reset();window->new_item.reset();
    window->dispatch.reset();
    window->trials_card.reset();window->trials_movement.reset();window->trials_visible=false;
    window->house_card.reset();
    window->held_card.clear();window->held_family=viewer_card_owner::Family::none;
    window->bidding_state={};
    window->bidding_page=viewer_auction_bidding::Presentation::native;
    window->bidding_has_picture=false;
    window->system_transition={};
    window->system_slots={};window->quick_save={};window->ledger_exit.reset();window->name_prompt.reset();
    window->system_page=DevWindow::SystemPage::none;
}
// The same after a soft reset, where the game too starts from nothing.
void forget_restarted(DevWindow* window){
    forget_pages(window);
    window->shop.leave();window->fitting.leave();window->unit_view.reset();
    // The story turns both screens white too (128 and 176 pictures in one chapter). A battle and its law card end only
    // when the game has really left: by the black part of a reset its memory names no scene any more.
    if(window->guest_ram && viewer_page_memory::Mem{window->guest_ram}.u32(viewer_page_memory::scene_addr)!=0)return;
    window->hud.end_page();window->hud.law_auto=0;window->law_open=false;window->law_slide=0;
    window->place_card.reset();window->bpage={};
}
void observe_frame(DevWindow* window,const uint32_t* upper,const uint32_t* lower,const uint32_t* lower_wide,
                   unsigned lower_width,const int* ui_groups,unsigned ui_count,uint64_t frame){
    window->restart.update(upper,lower);
    if(window->wide_mode && window->title_crest.loaded()){
        const int shown=window->title_crest.present(upper,lower)?window->title_crest.fade:0;
        if((shown>0)!=(window->crest_logged>0))std::fprintf(stderr,"DEV_TITLE_CREST shown=%d fade=%d frame=%llu\n",shown>0?1:0,shown,static_cast<unsigned long long>(frame));
        window->crest_logged=shown;
    }
    const bool wide=hud_mode(window) && lower_wide && lower_width>256u && lower_width<=448u;
    window->wide_w=wide?lower_width:256u;
    if(wide)std::memcpy(window->wide.data(),lower_wide,static_cast<size_t>(lower_width)*192u*sizeof(uint32_t));
    window->fine_w=0;
    if(window->scaled_source){
        unsigned width=0,height=0;
        const uint32_t* fine=window->scaled_source(wide?lower_wide:lower,window->wide_w,&width,&height);
        const unsigned scale=height/192u;
        if(fine && scale>=2u && scale<=4u && height==192u*scale && width==window->wide_w*scale){
            window->fine_pixels.assign(fine,fine+static_cast<size_t>(width)*height);
            window->fine_w=width;window->fine_h=height;
        }
    }
    window->law_assets.follow({window->guest_ram}); // before any page of ours draws its fixed words
    viewer_hud::set_groups(window->ui,ui_groups,ui_count,wide?static_cast<int>(lower_width):256);
    if(cards_on(window))window->dispatch.update(upper,lower,window->guest_ram,&window->law_assets.jobs_portraits);
    else window->dispatch.reset();
    window->fitting_room_owner=false;
    if(window->shop_panel && hud_mode(window)){
        window->shop.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,window->wide_mode,
                            viewer_unit_pages::items(viewer_shop::Ram{window->guest_ram}).list);
        if(window->shop.active && window->shop.item.ok && !window->icon_memory.known(window->shop.item.id) &&
           window->icon_memory.learn(window->pixels.data()+256u*192u,window->law_assets.icons,window->shop.item.id))
            std::fprintf(stderr,"DEV_WINDOW_ICON item=%d palette=%d frame=%llu\n",window->shop.item.id,
                         window->icon_memory.get(window->shop.item.id),static_cast<unsigned long long>(frame));
        if(window->shop.active!=window->shop_logged){
            window->shop_logged=window->shop.active;
            std::fprintf(stderr,"DEV_WINDOW_SHOP active=%d ram=%d item=%d id=%d names=%d frame=%llu\n",window->shop.active?1:0,window->guest_ram?1:0,
                         window->shop.item.ok?1:0,window->shop.item.id,window->shop.item_names?1:0,static_cast<unsigned long long>(frame));
        }
        window->fitting.effect_texts=window->law_assets.effect_lines(dev_game_language::read(window->guest_ram));
        window->fitting.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram);
        update_merchant_cards(window,upper,lower,wide?lower_wide:nullptr,frame);
        {   // v0.4.3 B + rework: no Unit Info card up -> the roster at the cards' place (viewer_jobs_cards::PlainRoster)
            const bool unit_card=window->jobs_cards.visible || window->ability_cards.visible || window->ability_cards.holding_parent ||
                                 window->party_equipment.visible || window->party_equipment.holding_parent ||
                                 window->selected_unit.visible || window->selected_unit.holding_parent;
            const bool roster_menu=(window->fitting.active && window->fitting.unit_menu) ||
                                   viewer_selected_unit::is_roster_behind(viewer_shop::Ram{window->guest_ram});
            window->plain_roster.update(roster_menu,unit_card,wide?lower_wide:nullptr,
                                        static_cast<int>(window->wide_w));
            const viewer_shop::Ram ram{window->guest_ram};
            window->roster_sliding=viewer_selected_unit::roster_idle(ram) &&
                                   !viewer_fitting_room::x_tab_at_bottom(window->pixels.data()+256u*192u);
            window->roster_items=window->item_cards.visible && window->item_cards.list_moving && viewer_selected_unit::is_roster_behind(ram);
            update_unit_view(window,wide?lower_wide:nullptr,frame);
        }
        if(window->fitting.active && window->fitting.unit.ok && window->law_assets.icons.ok() &&
           window->icon_memory.learn_menu(window->pixels.data(),window->law_assets.icons,window->fitting.unit.equipment.data(),viewer_fitting_room::equipment_slots)>0)
            std::fprintf(stderr,"DEV_WINDOW_ICON unit_info frame=%llu\n",static_cast<unsigned long long>(frame));
        const int fit=window->fitting.active?static_cast<int>(window->fitting.step):-1;
        if(fit!=window->fitting_logged){
            window->fitting_logged=fit;
            std::fprintf(stderr,"DEV_WINDOW_FITTING active=%d step=%d unit=%d names=%d frame=%llu\n",fit>=0?1:0,fit,
                         window->fitting.unit.ok?window->fitting.unit.name_id:0,window->fitting.unit_names?1:0,static_cast<unsigned long long>(frame));
        }
    }
    // The battle's phase from game memory decides when the Judge card shows by itself.
    const uint32_t phase_word=window->guest_ram?viewer_shop::Ram{window->guest_ram}.u32(viewer_hud::battle_phase_addr):0u;
    window->hud.phase=window->guest_ram?viewer_hud::battle_phase(phase_word):viewer_hud::BattlePhase{};
    window->hud.phase_memory=window->guest_ram!=nullptr;
    {
        const viewer_page_memory::Reading page=window->pages.read(window->guest_ram);
        if(window->wide_mode && hud_mode(window)){
            window->bazaar_cards.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,&window->law_assets);
            window->new_item.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,window->fitting,&window->law_assets);
        }else{window->bazaar_cards.reset();window->new_item.reset();}
        window->hud.memory={page.known,page.page,page.privilege_menu,page.known && (page.scene>>24)!=0x01u};
        const int state=page.known?static_cast<int>(page.page):-1;
        if(state!=window->page_logged){window->page_logged=state;
            std::fprintf(stderr,"DEV_WINDOW_PAGE source=%s page=%d scene=%08x widgets=%u frame=%llu\n",page.known?"memory":"colours",
                         state,static_cast<unsigned>(page.scene),page.widgets,static_cast<unsigned long long>(frame));}
    }
    const bool law_auto_before=window->hud.law_auto>0;
    if(const bool fading=window->upper_light!=viewer_clan_page::light_full;fading!=window->hud.fading){window->hud.fading=fading;
        if(window->hud.page==viewer_hud::Page::battle) // diagnostic: one line when a fade begins or ends in a battle
            std::fprintf(stderr,"DEV_WINDOW_HUD_FADE on=%d light=%d frame=%llu\n",fading?1:0,window->upper_light,static_cast<unsigned long long>(frame));}
    window->hud.dark=window->upper_light<=0 || window->upper_light>=32;
    if(hud_mode(window))window->hud.update(window->pixels.data(),window->pixels.data()+256u*192u,
                                           window->ui.n?window->wide.data():nullptr,static_cast<int>(window->wide_w)); // host pixels only
    if((window->hud.law_auto>0)!=law_auto_before)
        std::fprintf(stderr,"DEV_WINDOW_LAW_AUTO open=%d word=%08x frame=%llu\n",window->hud.law_auto>0?1:0,
                     static_cast<unsigned>(phase_word),static_cast<unsigned long long>(frame));
    if(window->hud.battle_began)window->law_open=false; // each battle starts with the card closed
    if(window->clan_menu_prototype)update_menu_cards(window,wide,frame);
    update_trials_card(window,frame);
    update_house_card(window,frame);
    update_pub_card(window,frame);
    update_card_hold(window,frame);
    update_clan_page(window,frame);
    if(!window->menu_pack.frames.empty() && window->hud.queue.key!=window->menu_queue_key){
        auto& queue=window->hud.queue;
        window->menu_queue_key=queue.key;window->menu_match={};
        for(int i=0;i<queue.count;++i){
            auto& s=queue.slot[i];
            auto& match=window->menu_match[i];
            match=window->menu_pack.match(s);
            if(match.frame<0)continue;
            const auto& art=window->menu_pack.frames[match.frame];
            const int scale=static_cast<int>(window->menu_pack.scale);
            const int full=menu_sprite::width*scale-1;
            s.ox0=std::max(0,match.x+(match.mirror?full-art.max_x:art.min_x)*match.factor/scale);
            s.ox1=std::min(s.w-1,match.x+(match.mirror?full-art.min_x:art.max_x)*match.factor/scale);
            s.oy0=std::max(0,match.y+art.min_y*match.factor/scale);
            if(!window->menu_seen){
                std::fprintf(stderr,"DEV_MENU_SPRITE_FIRST frame=%llu slot=%d pose=%d\n",static_cast<unsigned long long>(frame),i,match.frame);
                window->menu_seen=true;
            }
        }
    }
    {   // Judge card: one slide step per game frame; battle Unit Info panel: the same eased slide.
        if(window->hud.battle_began)window->law_cards.page.reset();
        if(window->wide_mode && window->hud.page==viewer_hud::Page::battle && window->law_cards.page.update(window->pixels.data()))
            std::fprintf(stderr,"DEV_WINDOW_BROKEN_LAW broken=%d behind_bars=%d frame=%llu\n",window->law_cards.page.broken?1:0,
                         window->law_cards.page.count(),static_cast<unsigned long long>(frame));
        const bool popped=window->law_cards.popup.left>0;
        const bool popup=window->law_cards.popup.step(window->law_cards.page,viewer_broken::pieces_up(window->ui),
                         viewer_broken::message_box(window->pixels.data()+256u*192u));
        if(popup!=popped) // diagnostic: one line when the card opens or leaves by itself
            std::fprintf(stderr,"DEV_WINDOW_LAW_POPUP open=%d frame=%llu\n",popup?1:0,static_cast<unsigned long long>(frame));
        const bool wanted=(window->law_open || window->hud.law_auto>0) && !window->make_way.is_covered(viewer_make_way::law_card);
        const bool open=hud_mode(window) && (wanted || popup) && !window->layout.info && // the pop-up waits for the game's messages by itself
                        window->hud.page==viewer_hud::Page::battle;
        window->law_cards.step(window->law_slide,open,viewer_hud::law_slide_frames);
        const bool page=hud_mode(window) && window->shop_panel && window->fitting.active && window->wide_w>viewer_hud::screen_w &&
                        viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w));
        window->bpage.step(page,window->fitting.fade,viewer_hud::law_slide_frames);
    }
    // Placement card: the DS upper screen's objective, law and unit strip while units are placed (16:9 only).
    if(window->wide_mode && hud_mode(window) && window->wide_w>viewer_hud::screen_w)
        window->place_card.update(window->pixels.data(),window->hud.page==viewer_hud::Page::battle &&
                              viewer_roster::placing(phase_word,window->hud.deploy),window->law_slide>0);
    else window->place_card.reset();
    window->names.update(window->pixels.data(),window->hud,window->wide_mode && hud_mode(window) && window->wide_w>viewer_hud::screen_w &&
                         window->hud.page==viewer_hud::Page::battle,viewer_roster::placing(phase_word,window->hud.deploy));
    {int w=0,h=0;output_size(window,w,h);const viewer_layout::Rect box=layout_box(window,w,h);
     const viewer_hud::Plan whole_plan = whole_hud_plan(window, box.w, box.h);
     window->law_place.step(window->law_slide, whole_plan.law_drop);
     window->make_way.step(viewer_make_way::places_of_ours(whole_plan),
                           viewer_make_way::find_windows({window->guest_ram}, window->ui, whole_plan));}
    if(window->wide_mode && window->law_assets.ok() && window->guest_ram && window->hud.page==viewer_hud::Page::battle){
        const viewer_shop::Ram r{window->guest_ram};
        if(!viewer_shop::charset_ok(r,window->law_charset))window->law_charset=viewer_shop::find_charset(r);
        if(window->hud.battle_began)window->law_line.reset();
        window->law_line.update(window->pixels.data(),window->law_assets.font);
        window->law=viewer_law::read(r,window->law_charset,window->law_assets,window->law_line.text);
        const bool broken=window->law_cards.shown;
        window->hud.law_w=broken?viewer_broken::card_width(window->law_line.text.c_str(),window->law_assets.font,viewer_hud::law_card_w):
                                 viewer_law::card_width(window->law,window->law_assets,viewer_hud::law_card_w);
        window->hud.law_h=broken?viewer_broken::card_h:viewer_hud::law_card_h;
        if(window->law.ok!=window->law_logged){
            window->law_logged=window->law.ok;
            std::fprintf(stderr,"DEV_WINDOW_LAW ok=%d forbidden=%d privilege=%d frame=%llu\n",window->law.ok?1:0,
                         window->law.forbidden,window->law.privilege,static_cast<unsigned long long>(frame));
        }
    }else window->law.ok=false;
    {   // Weak / Half Damage / Immune / Absorb beside the attack preview: into the widened picture itself (dev_window_weak.hpp).
        const bool battle=window->wide_mode && hud_mode(window) && window->wide_w>viewer_hud::screen_w && !window->layout.info &&
                          window->hud.page==viewer_hud::Page::battle && !screens_white(window);
        if(battle){
            const int before=window->weak.level();
            window->weak.update(window->pixels.data(),window->hud.preview);
            const int level=window->weak.level();
            if((level>0)!=(before>0) || (level==viewer_weak::fade_steps)!=(before==viewer_weak::fade_steps)) // diagnostic: begins, whole, fades, gone
                std::fprintf(stderr,"DEV_WINDOW_WEAK level=%d lines=%d dx=%d frame=%llu\n",level,window->weak.shown().lines(),
                             window->hud.preview_dx,static_cast<unsigned long long>(frame));
            window->weak.paint(window->wide.data(),static_cast<int>(window->wide_w),1,window->picture_light);
            if(window->fine_w)window->weak.paint(window->fine_pixels.data(),static_cast<int>(window->wide_w),static_cast<int>(window->fine_h)/192,window->picture_light);
        }else window->weak.reset();
    }
    if(screens_white(window))forget_restarted(window); // last, so nothing read in this picture stays
    update_messages(window, frame);
    watch_last_step(window,frame);
}
// Judge panel names and the Clan quest catalog: IVALICE_DEV_WIDE_ASSETS, else wide-assets.ivwa beside the game.
void load_wide_assets(DevWindow* window){
    auto load_assets=[&](const std::string& path){
        if(!window->law_assets.load(path.c_str()))return false;
        if(window->clan_menu_prototype){
            const auto catalog=std::filesystem::path(path).parent_path()/"clan-quests.bin"; // Linux paths are UTF-8 bytes
            window->clan_catalog.load(catalog.string().c_str());
        }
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
    window->clan_menu_prototype=enabled("IVALICE_DEV_CLAN_MENU");
    {const char* bidding=std::getenv("IVALICE_DEV_AUCTION_BIDDING");window->auction_bidding_enabled=!(bidding && bidding[0]=='0' && !bidding[1]);}
    window->shop_panel=enabled("IVALICE_DEV_SHOP_PANEL");
    // Standard: both screens at twice their size under the key help, or as large as this display allows.
    int width=512,height=768+viewer_place::stacked_band(96);
    if(SDL_Rect usable{};!single_screen(window) && SDL_GetDisplayUsableBounds(0,&usable)==0 && usable.h>0 && usable.h<height)
        viewer_place::largest_client(usable.w,usable.h,0,0,viewer_place::stacked_shape(viewer_place::stacked_band(96)),100,width,height);
    if(single_screen(window)) {
        window->wide_mode=true; // parse: the single-screen layout is always the widescreen one
        window->hud.clan_side=window->wide_mode;
        if(window->wide_mode)load_wide_assets(window);
        SDL_Rect usable{0,0,1280,880};
        if(SDL_GetDisplayUsableBounds(0,&usable)!=0)usable={0,0,1280,880};
        viewer_layout::initial_size(usable.w,usable.h,width,height);
        std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=single info=%d client=%dx%d wide=%d\n",
                     window->layout.info?1:0,width,height,window->wide_mode?1:0);
    }
    {
        window->controls=viewer_controls::load_from_environment();
        window->keys=window->controls.sdl_table();window->pad_map=window->controls.pad;window->actions=window->controls.sdl_actions();
    }
    // SDL has no text drawing here; the single-screen hint goes in the title.
    window->title=single_screen(window)?"Project Ivalice - I / R3: DS screens   J / L3: Judge   F11: full screen   Hold Esc: quit"
        :"Project Ivalice - Native development";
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
    if(window->map_dial.present(window->incoming_dial,window->layout.info)){
        std::memcpy(window->pixels.data(),upper,256*192*sizeof(uint32_t));
        std::memcpy(window->pixels.data()+256*192,lower,256*192*sizeof(uint32_t));
        if(single_screen(window))observe_frame(window,upper,lower,lower_wide,lower_width,ui_groups,ui_count,frame);
    }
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
    if(hold || (!window->fast_paint.due(window->pacing.mode==Pacing::Mode::fast_forward,Clock::now()) && !window->captures.wants(frame))) {
        dev_perf_add(DEV_PERF_WINDOW,measured);
        if(window->audio.enabled())window->audio.present(audio_audible(window));
        if(!window->present_on_time)pace();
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
        if(!window->present_on_time)pace();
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
    SDL_RenderPresent(window->renderer);
    window->presented_single=single_screen(window);
    dev_perf_add(DEV_PERF_PAINT,painted);dev_perf_painted(frame);
    dev_perf_add(DEV_PERF_WINDOW,measured);
    if(window->audio.enabled())window->audio.present(audio_audible(window));
    if(!window->present_on_time)pace();
    return 1;
}
// 1 while the viewer shows a widescreen battle (the runtime then moves the battle HUD pieces to the
// widened edges); never in the classic view or while the Clan Trials card shows the game's 4:3 screen.
int dev_window_wide_hud(const DevWindow* window) {
    if(window && window->map_dial.returning && window->wide_mode && window->wide_w>256u)return 1;
    return window && !window->map_dial.pending && hud_mode(window) && !shows_both_screens(window) && !trials_view(window) && !house_view(window) &&
           !window->pub_cards.bare && viewer_hud::moves_edge_cards(window->hud,window->layout.info,static_cast<int>(window->wide_w),page_needs_ds_places(window) || new_item_page(window));
}
// v0.4.3 B + rework: the 16:9 picture without the game's windows while a Unit Info card replaces them (as Windows).
int dev_window_presented_ui(const DevWindow* window) {
    if(window && cards_on(window) && window->dispatch.wants_board)return 3;
    if(window && (bazaar_sliding(window) || new_item_page(window)))return 5; // dev_bare_scene_mode: the shop without the game's list and words
    if(window && window->pub_cards.bare && window->wide_w>256u)return 5; // the Pub without the game's quest list, notice and footers (dev_pub_cards.hpp)
    if(!window)return 0;
    const bool cards=cards_on(window) && !shows_both_screens(window) && !trials_view(window) && window->wide_w>256u;
    // Both DS screens are up inside these two. Our page follows them at once, so its rows are asked for all the time: a
    // request takes two pictures, and those would show the hall with no page at all.
    const bool has_page_afterwards = window->ability_cards.native_page ||
                                     viewer_selected_unit::is_inside_recruit({window->guest_ram});
    const int rows=viewer_unit_info::rows_wanted((cards_on(window) && has_page_afterwards) ||
           (cards && (window->jobs_cards.visible || window->ability_cards.visible || window->party_equipment.visible ||
           window->selected_unit.visible || window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
           window->selected_unit.holding_parent || window->selected_unit.preparing || window->unit_view.bridge ||
           (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id))),
           cards && window->roster_items,window->plain_roster.visible,cards && window->roster_sliding);
    return scene_room::pack(rows,rows==1?window->selected_unit.room():scene_room::Room{});
}
int dev_window_full_pictures(const DevWindow* window){ // as Windows
    return window && window->wide_mode && hud_mode(window) && !shows_both_screens(window) && !trials_view(window) &&
           !house_view(window) && !window->title_crest.loaded();
}
int dev_window_shows_scenes(const DevWindow* window) {
    return window && window->wide_mode && hud_mode(window) && !classic_view(window);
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
void dev_window_snapshot_loaded(DevWindow* window){
    if(!window)return;
    window->pacing.snapshot_loaded();
    window->map_dial={};window->incoming_dial=0;window->restart={};
    forget_pages(window);window->law_cards.page.reset();window->law_cards.popup.reset(); // who is behind bars in that save is not new
    window->presented_single=false;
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
    window->audio.close();window->sound_device.shutdown();
    for(const auto& controller:window->controllers)if(controller.handle)SDL_GameControllerClose(controller.handle);
    window->painter.release();
    if(window->texture)SDL_DestroyTexture(window->texture);
    if(window->renderer)SDL_DestroyRenderer(window->renderer);
    if(window->handle)SDL_DestroyWindow(window->handle);
    if(window->initialized)SDL_QuitSubSystem(subsystems);
    delete window;
}
