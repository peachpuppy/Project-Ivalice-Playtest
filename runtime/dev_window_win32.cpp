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
#include "dev_window_slow_screen.hpp"
#include "dev_window_wait_win32.hpp"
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
#include "dev_window_capture_win32.hpp"
#include "dev_window_shop.hpp"
#include "dev_window_notice.hpp"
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
#include "dev_window_bands.hpp"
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
#include "dev_window_controls_win32.hpp"
#include "dev_window_dpi_win32.hpp"
#include "dev_window_placement.hpp"
#include "dev_window_gpu_win32.hpp"
#include "dev_input.h"
#include "dev_perf.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Real-time pacing that drops (never catches up) debt after slow stretches;
// only held Tab or an unmapped R2 runs faster than real time.
using ViewerPacing=viewer_pacing::Pacer<>;

// Where the time of one painted frame goes (only while IVALICE_DEV_PERF=1; printed as
// DEV_PRESENT_SPLIT every 60 paints). GDI: enlarging on the CPU, SetDIBitsToDevice into the
// backing bitmap, shrinking (StretchDIBits), the final copy to the window. Direct3D: recording
// and uploading the pictures, then drawing on the graphics card and Present.
struct PresentSplit {
    uint64_t paints=0,total=0,enlarge=0,setdib=0,shrink=0,blit=0,record=0,present=0,islands=0;
    void report(uint64_t frame,const char* path){
        if(!paints)return;
        const double n=static_cast<double>(paints);
        std::fprintf(stderr,"DEV_PRESENT_SPLIT path=%s frame=%llu paints=%llu total_ms=%.3f enlarge_ms=%.3f setdib_ms=%.3f "
                     "shrink_ms=%.3f blit_ms=%.3f record_ms=%.3f present_ms=%.3f islands_ms=%.3f\n",path,
                     static_cast<unsigned long long>(frame),static_cast<unsigned long long>(paints),
                     total/n/1e6,enlarge/n/1e6,setdib/n/1e6,shrink/n/1e6,blit/n/1e6,record/n/1e6,present/n/1e6,islands/n/1e6);
        *this={};
    }
};
static PresentSplit* active_split=nullptr; // set only while a frame is painted
static void split_add(uint64_t PresentSplit::*field,uint64_t begin){
    if(active_split && begin)active_split->*field+=dev_perf_clock()-begin;
}

using namespace viewer_shown_page;
using namespace viewer_menu_cards;
using namespace viewer_merchant_cards;
using namespace viewer_view_plan;

struct DevWindow {
    HWND handle=nullptr;
    viewer_capture::ClientFrames captures;
    TitleCrest title_crest;
    int crest_logged=0;
    HDC backing_dc=nullptr;
    HBITMAP backing_bitmap=nullptr;
    HGDIOBJ original_bitmap=nullptr;
    int backing_width=0,backing_height=0;
    viewer_layout::Rect last_single_box{};
    bool has_last_picture() const { return last_single_box.w > 0; }
    void forget_page_picture() { last_single_box = {}; }
    bool closing=false;
    uint32_t held=0,pad_buttons=0; // held = keyboard | gamepads
    std::array<uint8_t, 512> key_at_place{}; // the held key at each place of the keyboard (remember_key)
    static constexpr uint32_t stick_clicks = viewer_pad::VIEWER_HOST_INFO | viewer_pad::VIEWER_HOST_LAW;
    uint32_t stick_clicks_until_release = 0; // clicks held across focus changes or in Controls
    bool down[256]{};
    uint64_t frames=0,latch_until[12]{};
    ViewerTouch touch;
    std::vector<uint32_t> pixels=std::vector<uint32_t>(256u*384u,0);
    ViewerPacing pacing;
    viewer_pacing::FastPaint<> fast_paint; // fast-forward draws ~60 pictures a second, not every frame
    // Present order (viewer_pacing::present_on_time): wait for the frame's slot first,
    // then paint (default); IVALICE_DEV_PRESENT_ON_TIME=0 paints first, then waits.
    bool present_on_time=true;
    viewer_pacing::SlowScreen<> slow_screen; // below 60 Hz pictures are left out, so the game keeps its speed
    viewer_wait::HighResolutionWait wait; // precise pacing wake, released with the window
    viewer_audio::WasapiOutput sound_device;
    viewer_audio::Playback<viewer_audio::WasapiOutput> audio{sound_device};
    viewer_pad::Win32Gamepads pads;
    viewer_pad::StayAwake stay_awake;
    viewer_speed::Meter<> speed;
    std::chrono::steady_clock::time_point next_pump{};
    // Presentation only (IVALICE_DEV_LAYOUT). Stacked keeps the original window.
    viewer_layout::Options layout{};
    bool fullscreen=false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    std::chrono::steady_clock::time_point hint_until{}; // startup "I / R3 - DS screens" hint
    viewer_hud::Tracker hud; // battle HUD page detection (single-hud only)
    viewer_hud::Restart restart; // a soft reset: nothing of ours until the game draws again
    viewer_page_memory::Reader pages; // v0.4.3: the page from game memory (dev_window_page_memory.hpp)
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
    bool law_open=false;     // objective/law panel (L3 / J / helm click)
    // Widescreen battle prototype (IVALICE_DEV_WIDE): the lower screen widened
    // by the 2D engine's adaptive compositor; wide_w==256 when not wide.
    std::vector<uint32_t> wide=std::vector<uint32_t>(448u*192u,0);
    unsigned wide_w=256;
    DevWindowScaledSource scaled_source=nullptr;
    std::vector<uint32_t> fine_pixels;
    unsigned fine_w=0,fine_h=0;
    menu_sprite::Pack menu_pack;
    std::array<menu_sprite::Match,viewer_hud::queue_slots> menu_match{};
    uint64_t menu_queue_key=0;
    bool menu_seen=false;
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
    // GPU mode: the same once-per-size helm picture as pixels (kept exactly like helm_dc, see compose_single).
    std::vector<uint32_t> helm_px;int helm_px_w=0,helm_px_h=0;
    bool shop_logged=false;const uint8_t* guest_ram=nullptr;
    viewer_shop::Tracker shop;
    // v0.4.3 (dev_window_card_owner.hpp): the last Shop / Fitting Room card picture, kept while
    // guest memory says that visit is still open.
    std::vector<uint32_t> held_card;viewer_card_owner::Family held_family=viewer_card_owner::Family::none;
    bool fitting_room_owner=false; // guest memory: the shop's Fitting Room owns the menu (this frame)
    viewer_card_owner::Show logged_show=viewer_card_owner::Show::normal; // diagnostic, one line per change
    viewer_card_owner::Family logged_held=viewer_card_owner::Family::none;uint64_t hold_since=0;
    viewer_card_owner::Drops card_drops;bool card_drop_now=false; // QA only: IVALICE_DEV_CARD_DROP
    viewer_card_owner::Drops doubts; // QA only: IVALICE_DEV_PAGE_DOUBT=from-to[,from-to], a page asks for both DS screens
    bool has_doubt = false;
    viewer_shop_list_page::State shop_cards;
    viewer_item_cards::State item_cards;
    viewer_fitting_cards::State fitting_cards;
    viewer_jobs_cards::State jobs_cards;
    bool roster_sliding=false,roster_items=false; // viewer_unit_info::rows_wanted
    viewer_jobs_cards::PlainRoster plain_roster; // v0.4.3 B + rework: the roster with no Unit Info card, at the cards' place
    // v0.4.3 B + rework: the presentation this frame's 16:9 rows were rendered for (dev_window_presented_frame), and the
    // Unit Info picture chosen to match it, with the panel dissolve between layouts (dev_unit_info_view.hpp).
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
    int logged_equipment=-1,logged_unit_card=-1;
    // Widescreen Pub quest list and its quest notices (owner Proposal A "just wide", Dec 6): an
    // overlay on the live room; pub_logged = the last logged page (diagnostic, one line per change).
    viewer_dispatch::View dispatch;
    viewer_pub_cards::State pub_cards;int pub_logged=-1;
    // The clan page on the area map: the DS clan sheet as strip, button and slide-in page (dev_window_clan_page.hpp).
    viewer_clan_page::State clan_page;viewer_clan_page::KeyGuard clan_keys;int clan_page_logged=0;
    bool clan_follows=false; // viewer_clan_spots::read
    bool clan_layer=false; // the last composed picture had the clan page's layer in it (draw_clan_layer)
    int panel_top=-1,picture_light=viewer_clan_page::light_full,upper_light=viewer_clan_page::light_full; // this frame's picture (dev_window_area_panel)
    viewer_bazaar::State bazaar_cards;
    viewer_new_item::State new_item;
    // v0.4.3 gap 7 (owner choice B): Pub > Clan Trials as a 16:9 card, the game's page in a 4:3 frame
    // beside the clan sheet's talents and CP (dev_pub_trials.hpp). Shown while game memory says a
    // Clan Trials list or trial notice is open; trials_logged = the last logged page (diagnostic).
    viewer_pub_trials::Card trials_card;viewer_pub_trials::MovingPage trials_movement;bool trials_visible=false,trial_slides_in=false;viewer_pub_change::PageChange pub_change;int trials_logged=-1;
    // v0.4.3 (owner, Dec 12): the Auction House card (dev_auction_house.hpp); house_logged = last logged state (diagnostic).
    viewer_auction_house::Card house_card;int house_logged=-1;
    viewer_ability_cards::State ability_cards;
    bool auction_trace=false;
    bool last_input_pad=false; // the Auction House shows its buttons for the pad or for the keyboard
    viewer_auction_bidding::State bidding_state;
    viewer_auction_bidding::Presentation bidding_page=viewer_auction_bidding::Presentation::native;
    viewer_auction_bidding::Card bidding_card;
    std::vector<uint32_t> bidding_fade;
    bool bidding_has_picture=false;
    bool bidding_current=false;
    bool auction_preview_logged=false; // DEV_AUCTION_PREVIEW: one line per change (diagnostic)
    viewer_shop::IconMemory icon_memory; // each item's icon palette, learned from the game's own list (v0.4)
    // Widescreen Judge panel (dev_window_law.hpp): the law names come from the private asset file.
    viewer_law::Assets law_assets;viewer_law::State law;uint32_t law_charset=0;bool law_logged=false;
    viewer_law::ScreenLine law_line; // the objective as the DS upper screen shows it
    viewer_broken::Cards law_cards;  // after a broken law: the DS page with the compartments, as a card of its own
    viewer_roster::Card place_card; // the placement card (dev_window_roster.hpp)
    viewer_names::Names names;      // level, job and status under the turn queue (dev_window_names.hpp)
    viewer_make_way::MakeWay make_way; // ours goes while a window of the game is there (dev_make_way.hpp)
    viewer_battle_affinity::Box affinity_box; // the same words at the right edge (dev_window_battle_affinity.hpp)
    viewer_weak::Band weak;         // Weak / Half Damage / Immune / Absorb beside the attack preview (dev_window_weak.hpp)
    viewer_hud::CardPlace law_place; // where it stands while it is open
    unsigned law_slide=0;std::vector<uint32_t> law_card_px,law_span_px; // v0.4 Judge card: slide step (0 = away), pixels
    viewer_battle_unit::View battle_unit; // Unit Info in a battle
    // Fitting room (ws6): the same merchant layout, with the unit / try-on panel
    // in place of the upper screen beside the play view (dev_window_fitting.hpp).
    viewer_fitting_room::Tracker fitting;int fitting_logged=-1;
    int page_logged=-1; // the last page in the log (dev_window_new_picture.hpp)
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
    // v0.4.3 Direct3D 11 presentation (dev_window_gpu_win32.hpp); null = GDI. gpu_dc measures text
    // and draws text into small bitmaps in that mode. IVALICE_DEV_PRESENT=gdi keeps GDI.
    std::unique_ptr<viewer_gpu::Presenter> gpu;
    HDC gpu_dc=nullptr;
    PresentSplit split;

    // Asked for by dev_menu_cards.hpp.
    void cancel_pointer() {
        touch.cancel();
        if (GetCapture() == handle) {
            ReleaseCapture();
        }
    }
    void toggle_law() {
        law_open = !law_open;
        hud.law_auto = 0;
        law_cards.popup.left = 0;
        InvalidateRect(handle, nullptr, FALSE);
    }

    // Asked for by dev_window_whole_page.hpp.
    bool can_draw_card(const std::vector<uint32_t>&) const { return true; }

    // Asked for by dev_window_new_picture.hpp: the switches for tests, once for each picture.
    void read_test_switches(uint64_t frame) {
        has_doubt = doubts.has(frame);
        const bool drops = card_drops.has(frame);
        if (drops != card_drop_now) {
            std::fprintf(stderr, "DEV_WINDOW_CARD_DROP %s frame=%llu\n", drops ? "on" : "off",
                         static_cast<unsigned long long>(frame));
        }
        card_drop_now = drops;
    }

    // Asked for by dev_window_battle_update.hpp: everything of ours in the whole client area.
    viewer_hud::Plan whole_plan() const;

    // Asked for by dev_merchant_cards.hpp: one line for each change of why the Unit Menu's card is shown or not.
    void log_unit_card(bool has_other_card, uint64_t frame) {
        const int why = has_other_card ? 13 : selected_unit.why;
        const int state = why * 4 + (selected_unit.visible ? 2 : 0) + (fitting.fade >= 256 ? 1 : 0);
        if (state == logged_unit_card) {
            return;
        }
        logged_unit_card = state;
        std::fprintf(stderr, "DEV_WINDOW_UNIT_CARD why=%d visible=%d fade=%d active=%d unit_menu=%d step=%d frame=%llu\n",
                     why, selected_unit.visible ? 1 : 0, fitting.fade, fitting.active ? 1 : 0,
                     fitting.unit_menu ? 1 : 0, static_cast<int>(fitting.step),
                     static_cast<unsigned long long>(frame));
    }
};
viewer_hud::Plan DevWindow::whole_plan() const {
    RECT client{};
    GetClientRect(handle, &client);
    return whole_hud_plan(this, client.right, client.bottom);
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
    window->last_single_box={};
}
static bool size_backing(DevWindow* window,HDC visible,int width,int height,bool preserve){
    if(width<=0 || height<=0)return false;
    if(window->backing_bitmap && window->backing_width==width && window->backing_height==height)return true;
    if(!window->backing_dc)window->backing_dc=CreateCompatibleDC(visible);
    if(!window->backing_dc)return false;
    HBITMAP bitmap=CreateCompatibleBitmap(visible,width,height);if(!bitmap)return false;
    HGDIOBJ previous=SelectObject(window->backing_dc,bitmap);
    if(!previous || previous==HGDI_ERROR){DeleteObject(bitmap);return false;}
    if(preserve && window->backing_bitmap){
        // Resize during entry: map the previously presented game picture into the new 16:9 box.
        const auto old=window->last_single_box;
        const RECT client{0,0,width,height};
        const auto box=layout_box(window,client.right,client.bottom);
        HDC source=CreateCompatibleDC(visible);
        const HGDIOBJ original=source?SelectObject(source,previous):nullptr;
        bool copied=false;
        if(original && original!=HGDI_ERROR){
            FillRect(window->backing_dc,&client,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            SetStretchBltMode(window->backing_dc,HALFTONE);
            SetBrushOrgEx(window->backing_dc,0,0,nullptr);
            copied=StretchBlt(window->backing_dc,box.x,box.y,box.w,box.h,
                              source,old.x,old.y,old.w,old.h,SRCCOPY)!=FALSE;
            SelectObject(source,original);
        }
        if(source)DeleteDC(source);
        if(!copied)window->last_single_box={};
    }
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
struct PixelCoverage { int first; unsigned next_weight; };

// When enlarging, one display pixel spans at most two source pixels per axis.
// Only blend across their shared edge. Integral enlargements copy every pixel exactly.
static void pixel_coverage(std::vector<PixelCoverage>& coverage,int source,int target){
    coverage.resize(target);
    for(int i=0;i<target;++i){
        const int64_t begin=static_cast<int64_t>(i)*source;
        const int first=static_cast<int>(begin/target);
        const int64_t overlap=std::max<int64_t>(0,begin+source-static_cast<int64_t>(first+1)*target);
        coverage[i]={first,static_cast<unsigned>((overlap*256+source/2)/source)};
    }
}

static uint32_t blend_rgb(uint32_t a,uint32_t b,unsigned weight){
    const unsigned other=256-weight;
    // The empty byte between red and blue holds the intermediate carries.
    const uint32_t rb=(((a&0xff00ff)*other+(b&0xff00ff)*weight+0x800080)>>8)&0xff00ff;
    const uint32_t g=(((a&0xff00)*other+(b&0xff00)*weight+0x8000)>>8)&0xff00;
    return rb|g;
}

struct EnlargedPixels {
    std::vector<PixelCoverage> horizontal,vertical;
    std::vector<uint32_t> rows,output;
    void render(const uint32_t* src,int stride,int sw,int sh,int dw,int dh){
        pixel_coverage(horizontal,sw,dw);
        pixel_coverage(vertical,sh,dh);
        const size_t row_pixels=static_cast<size_t>(dw)*sh;
        const size_t out_pixels=static_cast<size_t>(dw)*dh;
        if(rows.size()<row_pixels)rows.resize(row_pixels);
        if(output.size()<out_pixels)output.resize(out_pixels);
        for(int y=0;y<sh;++y){
            const uint32_t* from=src+static_cast<size_t>(y)*stride;
            uint32_t* to=rows.data()+static_cast<size_t>(y)*dw;
            for(int x=0;x<dw;++x){
                const auto sample=horizontal[x];
                const uint32_t color=from[sample.first];
                to[x]=sample.next_weight?blend_rgb(color,from[sample.first+1],sample.next_weight):color;
            }
        }
        for(int y=0;y<dh;++y){
            const auto sample=vertical[y];
            const uint32_t* from=rows.data()+static_cast<size_t>(sample.first)*dw;
            uint32_t* to=output.data()+static_cast<size_t>(y)*dw;
            if(!sample.next_weight){std::memcpy(to,from,static_cast<size_t>(dw)*sizeof(*to));continue;}
            for(int x=0;x<dw;++x)to[x]=blend_rgb(from[x],from[dw+x],sample.next_weight);
        }
    }
};

// Where one frame is drawn. GDI: `dc` is the backing bitmap. Direct3D (gpu set): every picture
// and fill is recorded for the graphics card, and `dc` is a memory DC that only measures text and
// carries the selected font/text colour into small GDI bitmaps ("islands") for text and the rare
// shrinking stretch, which are then uploaded 1:1. Converts to HDC for SelectObject/SetTextColor/
// measuring; anything that writes pixels must go through the functions below.
struct Canvas {
    HDC dc=nullptr;
    viewer_gpu::Presenter* gpu=nullptr;
    int stretch_mode=HALFTONE;  // as SetStretchBltMode on the backing DC (shrinking only)
    bool failed=false;          // a GPU upload failed: present this frame with GDI instead
    int light=viewer_clan_page::light_full; // fills and pictures get the game's own fade (viewer_clan_page::lit)
    int opacity=255;            // below 255 fills and pictures are laid see-through over what is there
    operator HDC()const{return dc;}
    void set_stretch_mode(int mode){stretch_mode=mode;SetStretchBltMode(dc,mode);}
};
// A top-down 32-bit DIB used for one island at a time (GPU mode only).
struct Island {
    HDC dc=nullptr;HBITMAP bitmap=nullptr;HGDIOBJ original=nullptr;uint32_t* bits=nullptr;int w=0,h=0;
    bool fit(HDC like,int need_w,int need_h){
        if(bits && need_w<=w && need_h<=h)return true;
        clear();
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=std::max(need_w,w);info.bmiHeader.biHeight=-std::max(need_h,h);
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        void* memory=nullptr;
        dc=CreateCompatibleDC(like);if(!dc)return false;
        bitmap=CreateDIBSection(like,&info,DIB_RGB_COLORS,&memory,nullptr,0);
        if(!bitmap || !memory){clear();return false;}
        original=SelectObject(dc,bitmap);bits=static_cast<uint32_t*>(memory);
        w=info.bmiHeader.biWidth;h=-info.bmiHeader.biHeight;
        return true;
    }
    void clear(){
        if(dc){if(original)SelectObject(dc,original);DeleteDC(dc);}
        if(bitmap)DeleteObject(bitmap);
        dc=nullptr;bitmap=nullptr;original=nullptr;bits=nullptr;w=h=0;
    }
    ~Island(){clear();}
};
static thread_local Island island;
// Run a GDI drawing step that writes pixels into the rectangle r. GDI mode: straight onto the
// backing bitmap. GPU mode: into the island, first filled with `ground` (the solid colour the step
// draws over), with the same font, text colour and background mode, then uploaded at r.
template<class Draw> static void gdi_island(Canvas& c,const viewer_layout::Rect& r,COLORREF ground,Draw draw){
    if(!c.gpu){draw(c.dc);return;}
    if(r.w<=0 || r.h<=0 || c.failed)return;
    const uint64_t started=dev_perf_clock();
    if(!island.fit(c.dc,r.w,r.h)){c.failed=true;return;}
    HDC dc=island.dc;
    const RECT all{0,0,r.w,r.h};
    SetDCBrushColor(dc,ground);FillRect(dc,&all,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const HGDIOBJ font=SelectObject(dc,GetCurrentObject(c.dc,OBJ_FONT));
    SetTextColor(dc,GetTextColor(c.dc));SetBkMode(dc,GetBkMode(c.dc));SetBkColor(dc,GetBkColor(c.dc));
    SetStretchBltMode(dc,c.stretch_mode);
    POINT previous{};SetViewportOrgEx(dc,-r.x,-r.y,&previous);
    SetBrushOrgEx(dc,0,0,nullptr);
    draw(dc);
    SetViewportOrgEx(dc,previous.x,previous.y,nullptr);
    SelectObject(dc,font);
    GdiFlush();
    if(!c.gpu->image(r.x,r.y,r.w,r.h,island.bits,island.w,0,0,r.w,r.h,viewer_gpu::crisp,c.opacity))c.failed=true;
    split_add(&PresentSplit::islands,started);
}
// GDI mode: run a solid drawing step inside r, then lay it over what was there before with the canvas's opacity.
template<class Draw> static void see_through(Canvas& c,const viewer_layout::Rect& r,Draw draw){
    static thread_local Island before;
    const int opacity=std::exchange(c.opacity,255);
    if(r.w>0 && r.h>0 && before.fit(c.dc,r.w,r.h) && island.fit(c.dc,r.w,r.h)){
        BitBlt(before.dc,0,0,r.w,r.h,c.dc,r.x,r.y,SRCCOPY);
        draw();
        BitBlt(island.dc,0,0,r.w,r.h,c.dc,r.x,r.y,SRCCOPY);
        GdiFlush();
        for(int y=0;y<r.h;++y){
            const uint32_t* under=before.bits+static_cast<size_t>(y)*before.w;
            uint32_t* row=island.bits+static_cast<size_t>(y)*island.w;
            for(int x=0;x<r.w;++x)if((row[x]^under[x])&0xffffffu)row[x]=viewer_hud::faded(row[x]&0xffffffu,under[x]&0xffffffu,opacity);
        }
        BitBlt(c.dc,r.x,r.y,r.w,r.h,island.dc,0,0,SRCCOPY);
    }
    c.opacity=opacity;
}
// Whatever `draw` does, only `place` changes.
template <class Draw> static void draw_inside(Canvas& canvas, const viewer_layout::Rect& place, Draw draw) {
    if (canvas.gpu) {
        const RECT before = canvas.gpu->clipped_to();
        canvas.gpu->clip_further(place.x, place.y, place.x + place.w, place.y + place.h);
        draw();
        canvas.gpu->clip(before.left, before.top, before.right, before.bottom);
        return;
    }
    const int saved = SaveDC(canvas.dc);
    IntersectClipRect(canvas.dc, place.x, place.y, place.x + place.w, place.y + place.h);
    draw();
    RestoreDC(canvas.dc, saved);
}
// The shrinking/mixed stretch: k-times copy, then one GDI filter (HALFTONE in the single layouts).
static void stretch_gdi(HDC dc,int dx,int dy,int dw,int dh,const uint32_t* src,int stride,int sx,int sy,int sw,int sh){
    const int k=std::max({1,(dw+sw-1)/sw,(dh+sh-1)/sh});
    static thread_local std::vector<uint32_t> big;
    const int bw=sw*k,bh=sh*k;
    big.resize(static_cast<size_t>(bw)*static_cast<size_t>(bh));
    for(int y=0;y<sh;++y){
        const uint32_t* row=src+static_cast<size_t>(sy+y)*static_cast<size_t>(stride)+static_cast<size_t>(sx);
        uint32_t* out=big.data()+static_cast<size_t>(y)*k*bw;
        if(k==1){std::memcpy(out,row,static_cast<size_t>(sw)*4);continue;}
        for(int x=0;x<sw;++x){const uint32_t v=row[x];for(int j=0;j<k;++j)out[x*k+j]=v;}
        for(int j=1;j<k;++j)std::memcpy(out+static_cast<size_t>(j)*bw,out,static_cast<size_t>(bw)*4);
    }
    BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=bw;bitmap.bmiHeader.biHeight=-bh;
    bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
    StretchDIBits(dc,dx,dy,dw,dh,0,0,bw,bh,big.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
}
// Draw a cropped top-down source into the existing layout. Send enlarged pixels
// to Windows at 1:1; shrinking or mixed-direction transforms keep the GDI filter.
// GPU mode: the graphics card enlarges with the same integer rules (dev_window_gpu_win32.hpp).
static void stretch_crisp(Canvas& dc,int dx,int dy,int dw,int dh,const uint32_t* src,int stride,int sx,int sy,int sw,int sh){
    if(dw<=0 || dh<=0 || sw<=0 || sh<=0 || !src)return;
    if(dc.opacity<255 && !dc.gpu){
        see_through(dc,{dx,dy,dw,dh},[&]{stretch_crisp(dc,dx,dy,dw,dh,src,stride,sx,sy,sw,sh);});return;
    }
    if(dc.light!=viewer_clan_page::light_full){
        static thread_local std::vector<uint32_t> faded;
        faded.resize(static_cast<size_t>(sw)*sh);
        for(int y=0;y<sh;++y)for(int x=0;x<sw;++x)
            faded[static_cast<size_t>(y)*sw+x]=viewer_clan_page::lit(src[static_cast<size_t>(sy+y)*stride+sx+x],dc.light);
        const int light=std::exchange(dc.light,viewer_clan_page::light_full);
        stretch_crisp(dc,dx,dy,dw,dh,faded.data(),sw,0,0,sw,sh);
        dc.light=light;return;
    }
    if(dw>=sw && dh>=sh){
        if(dc.gpu){
            if(!dc.failed && !dc.gpu->image(dx,dy,dw,dh,src,stride,sx,sy,sw,sh,viewer_gpu::crisp,dc.opacity))dc.failed=true;
            return;
        }
        static thread_local EnlargedPixels scaled;
        uint64_t started=dev_perf_clock();
        scaled.render(src+static_cast<size_t>(sy)*stride+sx,stride,sw,sh,dw,dh);
        split_add(&PresentSplit::enlarge,started);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=dw;info.bmiHeader.biHeight=-dh;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        started=dev_perf_clock();
        SetDIBitsToDevice(dc,dx,dy,dw,dh,0,0,0,dh,scaled.output.data(),&info,DIB_RGB_COLORS);
        split_add(&PresentSplit::setdib,started);
        return;
    }
    const uint64_t started=dev_perf_clock();
    gdi_island(dc,{dx,dy,dw,dh},RGB(0,0,0),[&](HDC target){stretch_gdi(target,dx,dy,dw,dh,src,stride,sx,sy,sw,sh);});
    split_add(&PresentSplit::shrink,started);
}
static void draw_picture(Canvas& dc,const uint32_t* pixels,const viewer_layout::Rect& to,int width,int height){
    if(to.w<=0 || to.h<=0)return;
    stretch_crisp(dc,to.x,to.y,to.w,to.h,pixels,width,0,0,width,height);
}
// Draw one DS screen (256x192, top-down) scaled into `to`.
static void draw_screen(Canvas& dc,const uint32_t* pixels,const viewer_layout::Rect& to){
    if(to.w<=0 || to.h<=0)return;
    stretch_crisp(dc,to.x,to.y,to.w,to.h,pixels,256,0,0,256,192);
}
static void fill(HDC dc,const viewer_layout::Rect& r,COLORREF color){
    if(r.w<=0 || r.h<=0)return;
    const RECT box{r.x,r.y,r.x+r.w,r.y+r.h};
    SetDCBrushColor(dc,color);FillRect(dc,&box,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
static void fill(Canvas& dc,const viewer_layout::Rect& r,COLORREF color){
    if(dc.light!=viewer_clan_page::light_full)color=viewer_clan_page::lit(color,dc.light); // the same for every channel, so their order does not matter
    if(!dc.gpu){if(dc.opacity<255)see_through(dc,r,[&]{fill(dc.dc,r,color);});else fill(dc.dc,r,color);return;}
    dc.gpu->fill(r.x,r.y,r.w,r.h,static_cast<uint32_t>(GetRValue(color))<<16|static_cast<uint32_t>(GetGValue(color))<<8|GetBValue(color),dc.opacity);
}
static void fill_black(Canvas& dc,RECT r){fill(dc,{r.left,r.top,r.right-r.left,r.bottom-r.top},RGB(0,0,0));}
// DrawTextW that writes pixels, over the solid colour `ground` inside `under` (see gdi_island).
static void draw_text(Canvas& dc,const viewer_layout::Rect& under,COLORREF ground,const wchar_t* text,RECT box,UINT format){
    gdi_island(dc,under,ground,[&](HDC target){DrawTextW(target,text,-1,&box,format);});
}
// Queue sprites (transparent pixels) over what is already drawn in `dc`.
static void draw_queue(DevWindow* window,Canvas& dc,const viewer_hud::Plan& hud){
    const viewer_layout::Rect& a=hud.queue_area;
    if(a.w<=0 || a.h<=0)return;
    if(dc.gpu){
        // Same sprite pixels as below, uploaded with a "drawn" marker; unmarked pixels keep the field.
        static thread_local std::vector<uint32_t> keyed;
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
                    if(v)row[tx]=viewer_hud::laid(viewer_clan_page::lit(v&0xffffffu,dc.light),row[tx],s.alpha);
                }
            }
        });
        for(uint32_t& v:keyed)if(const uint32_t seen=v>>24)v=(v&0xffffffu)|(seen==255u?viewer_gpu::key_marker:std::max(2u,seen)<<24); // 1 = solid there
        if(!dc.failed && !dc.gpu->image(a.x,a.y,a.w,a.h,keyed.data(),a.w,0,0,a.w,a.h,viewer_gpu::keyed))dc.failed=true;
        return;
    }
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
    viewer_hud::each_figure(window->hud.queue,[&](int i){
        const viewer_hud::Sprite& s=window->hud.queue.slot[static_cast<size_t>(i)];
        const int ox=hud.place[static_cast<size_t>(i)].x-a.x,oy=hud.place[static_cast<size_t>(i)].y-a.y;
        for(int y=0;y<s.h*m;++y){
            const int ty=oy+y;if(ty<0 || ty>=a.h)continue;
            uint32_t* row=window->queue_bits+static_cast<size_t>(ty)*window->queue_w;
            for(int x=0;x<s.w*m;++x){
                const int tx=ox+x;if(tx<0 || tx>=a.w)continue;
                const auto& custom=window->menu_match[static_cast<size_t>(i)];
                const uint32_t v=custom.frame>=0?window->menu_pack.sample(custom,x,y,m):s.get(x/m,y/m);
                if(!v)continue;
                const uint32_t c=viewer_clan_page::lit(v&0xffffffu,dc.light);
                row[tx]=s.alpha<255?viewer_hud::faded(c,row[tx],s.alpha):c;
            }
        }
    });
    BitBlt(dc,a.x,a.y,a.w,a.h,window->queue_dc,0,0,SRCCOPY);
}
// Single-screen composition: the DS lower screen is the main play view, the
// upper screen is the info panel (the battle HUD's pages, or both screens in the R3 / I classic view).
// "Keep holding Esc to quit" with a filling bar, over the play view while
// Esc is held (same box style as the startup hint).
static void draw_quit_hold(const DevWindow* window,Canvas& dc,int x,int y,int w,int h){
    if(!window->quit_hold.held || w<=0 || h<=0)return;
    const int size=viewer_notice::quit_letter_size(h);
    HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
    const std::wstring text=viewer_controls::widen(viewer_controls::quit_hold_text());
    RECT measure{0,0,0,0};DrawTextW(dc,text.c_str(),-1,&measure,DT_SINGLELINE|DT_CALCRECT);
    const viewer_notice::QuitBox at=viewer_notice::quit_box({x,y,w,h},size,static_cast<int>(measure.right-measure.left),
        static_cast<int>(measure.bottom-measure.top),window->quit_hold.progress(std::chrono::steady_clock::now()));
    const auto rgb=[](uint32_t c){return RGB((c>>16)&255,(c>>8)&255,c&255);};
    const COLORREF gold=rgb(viewer_notice::frame_rgb),paper=rgb(viewer_notice::paper_rgb);
    fill(dc,{at.box.x-2,at.box.y-2,at.box.w+4,at.box.h+4},gold);
    fill(dc,at.box,paper);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,rgb(viewer_notice::ink_rgb));
    RECT line{at.text.x,at.text.y,at.text.x+at.text.w,at.text.y+at.text.h};
    draw_text(dc,at.box,paper,text.c_str(),line,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    fill(dc,at.track,rgb(viewer_notice::track_rgb));
    fill(dc,at.done,gold);
    if(previous)SelectObject(dc,previous);
    if(font)DeleteObject(font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
}
// Save-state answers use the same box style as the Esc hint.
static void draw_notice(const DevWindow* window, Canvas& dc, int x, int y, int w, int h,
                        bool equipment_slots = false) {
    if(window->notice.empty() || std::chrono::steady_clock::now()>=window->notice_until || w<=0 || h<=0)return;
    const int size=viewer_notice::letter_size(h);
    HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
    RECT measure{0,0,viewer_notice::text_room(w,size),0};
    DrawTextW(dc,window->notice.c_str(),-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_CENTER);
    const auto colour=[](uint32_t rgb){return RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255);};
    const auto at = viewer_notice::notice_box({x,y,w,h}, size, static_cast<int>(measure.right - measure.left),
                                            static_cast<int>(measure.bottom - measure.top),
                                            equipment_slots, window->notice);
    fill(dc,{at.x-2,at.y-2,at.w+4,at.h+4},colour(viewer_notice::frame_rgb));
    fill(dc,at,colour(viewer_notice::paper_rgb));
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,colour(viewer_notice::ink_rgb));
    RECT box{at.x+size,at.y+size/2,at.x+at.w-size,at.y+at.h-size/2};
    draw_text(dc,at,colour(viewer_notice::paper_rgb),window->notice.c_str(),box,DT_CENTER|DT_WORDBREAK);
    if(previous)SelectObject(dc,previous);
    if(font)DeleteObject(font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
}
static void draw_overlay(Canvas& dc,RECT area,const std::vector<uint32_t>& pixels,uint32_t clear);
static void draw_system_popup(const DevWindow* window,Canvas& dc,RECT area){
    using namespace viewer_system_menu;
    const auto& pixels=window->system_canvas;
    if (window->system_transition.config_shown) {
        draw_overlay(dc, area, pixels, transparent);
        return;
    }
    const bool transition=window->system_page==DevWindow::SystemPage::overlay;
    const int start=viewer_system_transition::popup_start(pixels,transition?viewer_system_transition::corner_left:bounds.x);
    // Paint only solid spans so the moving map remains visible around the rounded corners.
    auto span=[&](int row){
        int left=start;
        int right=transition?width:bounds.x+bounds.w;
        while(left<right && pixels[row*width+left]==transparent)++left;
        while(right>left && pixels[row*width+right-1]==transparent)--right;
        return std::make_pair(left,right);
    };
    for(int y=bounds.y;y<bounds.y+bounds.h;){
        const auto edges=span(y);
        int next=y+1;
        while(next<bounds.y+bounds.h && span(next)==edges)++next;
        const int x=edges.first*area.right/width,end=edges.second*area.right/width;
        const int top=y*area.bottom/height,bottom=next*area.bottom/height;
        if(end>x)stretch_crisp(dc,x,top,end-x,bottom-top,pixels.data(),width,edges.first,y,edges.second-edges.first,next-y);
        y=next;
    }
}
// A 384x216 card with see-through pixels (`clear`) over the picture already drawn: each run of
// drawn pixels is copied; rows with the same runs go in one copy.
static void draw_overlay(Canvas& dc,RECT area,const std::vector<uint32_t>& pixels,uint32_t clear){
    using viewer_clan::width;using viewer_clan::height;
    if(pixels.size()!=static_cast<size_t>(width)*height || area.right<=0 || area.bottom<=0)return;
    std::vector<std::pair<int,int>> runs,next;
    auto row_runs=[&](int y,std::vector<std::pair<int,int>>& out){
        out.clear();
        const uint32_t* row=pixels.data()+static_cast<size_t>(y)*width;
        for(int x=0;x<width;){
            while(x<width && row[x]==clear)++x;
            const int start=x;
            while(x<width && row[x]!=clear)++x;
            if(x>start)out.emplace_back(start,x);
        }
    };
    for(int y=0;y<height;){
        row_runs(y,runs);
        int last=y+1;
        while(last<height){row_runs(last,next);if(next!=runs)break;++last;}
        const int top=y*area.bottom/height,bottom=last*area.bottom/height;
        for(const auto& r:runs){
            const int x=r.first*area.right/width,end=r.second*area.right/width;
            if(end>x && bottom>top)stretch_crisp(dc,x,top,end-x,bottom-top,pixels.data(),width,r.first,y,r.second-r.first,last-y);
        }
        y=last;
    }
}
// Clan Trials coming or going (dev_pub_trials_movement.hpp): `field` is where the Pub draws its room.
static void draw_moving_trials_page(DevWindow* window,Canvas& dc,RECT area,const viewer_layout::Rect& field){
    const viewer_pub_trials::MovingPage& page=window->trials_movement;
    const viewer_layout::Rect room=viewer_pub_trials::room_place(page.movement.step,field,area.right,area.bottom,
                                                                 static_cast<int>(window->wide_w));
    fill_black(dc,area);
    if(window->fine_w){
        draw_picture(dc,window->fine_pixels.data(),room,static_cast<int>(window->fine_w),static_cast<int>(window->fine_h));
    }else{
        draw_picture(dc,window->wide.data(),room,static_cast<int>(window->wide_w),192);
    }
    draw_overlay(dc,area,page.canvas,viewer_pub_trials::opening_colour);
}
// One part of a 16:9 canvas over the picture, without its `clear` pixels. Rows drawn in the same columns go in
// one copy.
static void draw_keyed(DevWindow* window,Canvas& dc,RECT area,const uint32_t* px,int gw,int gh,const viewer_layout::Rect& part,uint32_t clear){
    const viewer_layout::Rect box=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
    std::vector<int> runs,next; // first and last+1 column of every drawn stretch of a row
    auto stretches=[&](int row,std::vector<int>& out){out.clear();const uint32_t* q=px+static_cast<size_t>(row)*gw;
        for(int x=part.x;x<part.x+part.w;++x)if((q[x]!=clear)!=(out.size()%2==1))out.push_back(x);
        if(out.size()%2==1)out.push_back(part.x+part.w);};
    for(int r=part.y;r<part.y+part.h;){
        stretches(r,runs);int r1=r+1;
        for(;r1<part.y+part.h;++r1){stretches(r1,next);if(next!=runs)break;}
        for(size_t k=0;k+1<runs.size();k+=2){
            const int a0=runs[k],b0=runs[k+1];
            const int x0=box.x+a0*box.w/gw,x1=box.x+b0*box.w/gw,y0=box.y+r*box.h/gh,y1=box.y+r1*box.h/gh,w=b0-a0,n=r1-r;
            window->law_span_px.resize(static_cast<size_t>(w)*n);
            for(int j=0;j<n;++j)std::memcpy(window->law_span_px.data()+static_cast<size_t>(j)*w,px+static_cast<size_t>(r+j)*gw+a0,static_cast<size_t>(w)*4);
            stretch_crisp(dc,x0,y0,x1-x0,y1-y0,window->law_span_px.data(),w,0,0,w,n);
        }
        r=r1;
    }
}
// The clan page is the top layer of every page it opens on; only the window's own notices lie over it. A page that is not
// drawn here takes no button and no click (clan_page_blocks).
static void draw_clan_layer(DevWindow* window,Canvas& dc,RECT area){
    if(!window->clan_page.visible() || !hud_mode(window))return;
    draw_overlay(dc,area,window->clan_page.canvas,viewer_clan_page::clear);window->clan_layer=true;
}
// Our pictures have red in the upper bits, Windows wants it in the lower ones.
static COLORREF system_colour(uint32_t rgb) {
    return RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
}
// Every scaled picture is averaged over areas, so no row or column is wider than its neighbour.
static void use_even_scaling(Canvas& dc) {
    dc.set_stretch_mode(HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
}
// A finished 384x216 picture over the whole view.
static void draw_view_canvas(Canvas& dc, RECT area, const std::vector<uint32_t>& pixels) {
    stretch_crisp(dc, 0, 0, area.right, area.bottom, pixels.data(), viewer_clan::width, 0, 0, viewer_clan::width,
                  viewer_clan::height);
}
static void draw_both_screens(DevWindow* window, Canvas& dc, RECT area) {
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256u * 192u;
    viewer_layout::Rect left;
    viewer_layout::Rect right;
    viewer_layout::classic_rects(area.right, area.bottom, left, right);
    fill_black(dc, area);
    stretch_crisp(dc, left.x, left.y, left.w, left.h, upper, 256, 0, 0, 256, 192);
    stretch_crisp(dc, right.x, right.y, right.w, right.h, lower, 256, 0, 0, 256, 192);
}
static void draw_summon(DevWindow* window, Canvas& dc, RECT area) {
    const viewer_scene::View& scene = window->scene;
    fill_black(dc, area);
    use_even_scaling(dc);
    draw_picture(dc, scene.pixels(), scene.place(area.right, area.bottom), scene.width(), scene.height());
}
// Our crest with the game's shimmer and lettering, put together once for each picture of the game.
static void draw_title(DevWindow* window, Canvas& dc, RECT area) {
    const TitleWide& title = window->title_crest.wide;
    const viewer_layout::Rect place = viewer_layout::fit_aspect(0, 0, area.right, area.bottom, 16, 9);
    stretch_crisp(dc, place.x, place.y, place.w, place.h, title.frame.data(), title.w, 0, 0, title.w, title.h);
}
// Draws the page that fills the view, with the notices over all of it. False: no such page is up.
static bool draw_whole_page(DevWindow* window, Canvas& dc, RECT area, const viewer_hud::Plan& hud) {
    using viewer_whole_page::WholePage;
    const WholePage page = viewer_whole_page::whole_page(window, hud);
    bool is_equipment_slots = false;
    switch (page) {
    case WholePage::none:
        return false;
    case WholePage::both_screens:
        draw_both_screens(window, dc, area);
        break;
    case WholePage::summon:
        draw_summon(window, dc, area);
        break;
    case WholePage::white: {
        const uint32_t colour = window->pixels[256u * 192u];
        fill(dc, {0, 0, static_cast<int>(area.right), static_cast<int>(area.bottom)}, system_colour(colour));
        break;
    }
    case WholePage::system: {
        const auto* with_messages = window->messages.picture();
        use_even_scaling(dc);
        draw_view_canvas(dc, area, with_messages ? *with_messages : window->system_canvas);
        break;
    }
    case WholePage::moving_trials:
        use_even_scaling(dc);
        draw_moving_trials_page(window, dc, area, hud.wide);
        break;
    case WholePage::card: {
        const auto card = menu_view(window);
        use_even_scaling(dc);
        draw_view_canvas(dc, area, *card.canvas);
        is_equipment_slots = viewer_notice::is_equipment_slots(*window, card);
        break;
    }
    case WholePage::title:
        use_even_scaling(dc);
        draw_title(window, dc, area);
        break;
    }
    if (viewer_whole_page::can_have_clan_page(page)) {
        draw_clan_layer(window, dc, area);
    }
    draw_notice(window, dc, 0, 0, area.right, area.bottom, is_equipment_slots);
    draw_quit_hold(window, dc, 0, 0, area.right, area.bottom);
    return true;
}
// The plate of the Judge button is many small cells, so it is drawn once for each size and then copied. The copy keeps
// the first drawing of that size: later in a battle the plate's art can stand up to 2 pixels off its present cells.
// Both ways of drawing do that on purpose, see DEV_LOG_V043_GPU_PRESENT.
static void remember_helm_pixels(DevWindow* window, const viewer_hud::Plan& hud) {
    const viewer_layout::Rect& helm = hud.helm;
    const bool has_size = window->helm_px_w == helm.w && window->helm_px_h == helm.h;
    if (!window->helm_px.empty() && has_size) {
        return;
    }
    window->helm_px.assign(static_cast<size_t>(helm.w) * helm.h, 0);
    window->helm_px_w = helm.w;
    window->helm_px_h = helm.h;
    viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& cell, uint32_t rgb) {
        if (!helm.contains(cell.x, cell.y)) {
            return;
        }
        const int left = cell.x - helm.x;
        const int top = cell.y - helm.y;
        const int right = std::min(left + cell.w, helm.w);
        const int bottom = std::min(top + cell.h, helm.h);
        for (int y = top; y < bottom; ++y) {
            const auto row = window->helm_px.begin() + static_cast<size_t>(y) * helm.w;
            std::fill(row + left, row + right, rgb & 0xffffffu);
        }
    });
}
static void remember_helm_bitmap(DevWindow* window, Canvas& dc, const viewer_hud::Plan& hud) {
    const viewer_layout::Rect& helm = hud.helm;
    if (window->helm_dc && window->helm_w == helm.w && window->helm_h == helm.h) {
        return;
    }
    release_helm(window);
    window->helm_dc = CreateCompatibleDC(dc);
    window->helm_bitmap = window->helm_dc ? CreateCompatibleBitmap(dc, helm.w, helm.h) : nullptr;
    if (!window->helm_bitmap) {
        release_helm(window);
        return;
    }
    window->helm_original = SelectObject(window->helm_dc, window->helm_bitmap);
    window->helm_w = helm.w;
    window->helm_h = helm.h;
    viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& cell, uint32_t rgb) {
        if (helm.contains(cell.x, cell.y)) {
            fill(window->helm_dc, {cell.x - helm.x, cell.y - helm.y, cell.w, cell.h}, system_colour(rgb));
        }
    });
}

// How this window draws each layer of the live scene. dev_window_layers.hpp says what each one is, and their order.
struct SceneLayers {
    DevWindow* window;
    Canvas& canvas;
    RECT area;
    const viewer_hud::Plan& hud;

    void field() {
        const viewer_layout::Rect& main = hud.base.main;
        if (hud.wide.w > 0) {
            if (window->fine_w) {
                draw_picture(canvas, window->fine_pixels.data(), hud.wide, window->fine_w, window->fine_h);
            } else {
                draw_picture(canvas, window->wide.data(), hud.wide, window->wide_w, 192);
            }
        } else if (window->fine_w) {
            const int scale = window->fine_h / 192;
            const int side_columns = (static_cast<int>(window->wide_w) - 256) / 2 * scale;
            stretch_crisp(canvas, main.x, main.y, main.w, main.h, window->fine_pixels.data(), window->fine_w,
                          side_columns, 0, 256 * scale, 192 * scale);
        } else {
            draw_screen(canvas, window->pixels.data() + 256u * 192u, main);
        }
    }

    void plates() {
        const viewer_layout::Rect& place = hud.helm;
        if (place.w > 0 && canvas.gpu) {
            remember_helm_pixels(window, hud);
        } else if (place.w > 0) {
            remember_helm_bitmap(window, canvas, hud);
        }
        const bool has_helm_copy = canvas.gpu ? place.w > 0 : window->helm_dc != nullptr;
        viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& cell, uint32_t rgb) {
            if (!has_helm_copy || !place.contains(cell.x, cell.y)) {
                fill(canvas, cell, system_colour(rgb));
            }
        });
        helm();
    }

    void helm() {
        const viewer_layout::Rect& place = hud.helm;
        if (place.w <= 0) {
            return;
        }
        if (canvas.gpu) {
            stretch_crisp(canvas, place.x, place.y, place.w, place.h, window->helm_px.data(), place.w, 0, 0, place.w,
                          place.h);
        } else if (canvas.light != viewer_clan_page::light_full) { // the copy has the full colours
            viewer_hud::each_fill(hud, [&](const viewer_layout::Rect& cell, uint32_t rgb) {
                if (place.contains(cell.x, cell.y)) {
                    fill(canvas, cell, system_colour(rgb));
                }
            });
        } else if (window->helm_dc) {
            BitBlt(canvas, place.x, place.y, place.w, place.h, window->helm_dc, 0, 0, SRCCOPY);
        }
    }

    void queue() { draw_queue(window, canvas, hud); }

    void part(const uint32_t* pixels, const viewer_layout::Rect& piece) {
        draw_keyed(window, canvas, area, pixels, viewer_roster::grid_w, viewer_roster::grid_h, piece,
                   viewer_roster::clear);
    }

    void band(const viewer_bands::Picture& picture, const viewer_bands::Band& band, const viewer_layout::Rect& to) {
        const int width = band.right - band.left;
        viewer_bands::copy_band(picture, band, window->law_span_px);
        stretch_crisp(canvas, to.x, to.y, to.w, to.h, window->law_span_px.data(), width, 0, 0, width,
                      band.bottom - band.top);
    }

    void law_tab(const viewer_layout::Rect& place, int width, int height) {
        const int drawn_height = place.w * height / width;
        const viewer_bands::Picture picture{window->law_card_px.data(), width, height, viewer_law::card_clear};
        viewer_bands::each_band(picture, 0, [&](const viewer_bands::Band& rows) {
            const int left = rows.left * place.w / width;
            const int right = rows.right * place.w / width;
            const int top = rows.top * drawn_height / height;
            const int bottom = rows.bottom * drawn_height / height;
            if (bottom > top) {
                band(picture, rows, {place.x + left, place.y + top, right - left, bottom - top});
            }
        });
    }

    void judge_card(int y) {
        const viewer_layout::Rect& home = hud.law_home;
        const int field_top = hud.anchor.y;
        const int width = hud.law_w;
        const int height = hud.law_h;
        const viewer_bands::Picture picture{window->law_card_px.data(), width, height, viewer_law::card_clear};
        viewer_bands::each_band(picture, 0, [&](viewer_bands::Band rows) {
            const int bottom = y + rows.bottom * home.h / height;
            if (bottom <= field_top) {
                return;
            }
            const int hidden = field_top - (y + rows.top * home.h / height);
            if (hidden > 0) {
                rows.top += std::min(hidden * height / home.h, rows.bottom - rows.top - 1);
            }
            const int top = std::max(field_top, y + rows.top * home.h / height);
            const int drawn_width = (rows.right - rows.left) * home.w / width;
            band(picture, rows, {home.x + rows.left * home.w / width, top, drawn_width, bottom - top});
        });
    }

    void cell(const viewer_layout::Rect& place, uint32_t rgb) { fill(canvas, place, system_colour(rgb)); }

    template <class Draw>
    void inside(const viewer_layout::Rect& place, Draw draw) {
        draw_inside(canvas, place, draw);
    }

    void overlay(const std::vector<uint32_t>& pixels, uint32_t clear) { draw_overlay(canvas, area, pixels, clear); }

    void system_popup() { draw_system_popup(window, canvas, area); }

    void clan_page() { draw_clan_layer(window, canvas, area); }
};
// A few seconds after the window has opened: how to see the DS's upper screen. Not while both screens are black, which
// keeps the game's own fade clean; an ordinary dark picture still has the hint.
static void draw_start_hint(DevWindow* window, Canvas& dc, RECT area, const viewer_layout::Rect& main) {
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256u * 192u;
    const bool is_black = viewer_fitting_cards::screen_black(upper) && viewer_fitting_cards::screen_black(lower);
    if (is_black || std::chrono::steady_clock::now() >= window->hint_until || main.w <= 0) {
        return;
    }
    const int size = std::max(14, static_cast<int>(area.bottom) / 24);
    HFONT font = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ previous = font ? SelectObject(dc, font) : nullptr;
    const wchar_t* hint = L"I / R3 \u2014 DS screens";
    RECT measure{0, 0, 0, 0};
    DrawTextW(dc, hint, -1, &measure, DT_SINGLELINE | DT_CALCRECT);
    const int width = (measure.right - measure.left) + size * 2;
    const int height = (measure.bottom - measure.top) + size;
    const viewer_layout::Rect box{main.x + (main.w - width) / 2, main.y + main.h / 10, width, height};
    constexpr COLORREF paper = RGB(20, 24, 36);
    fill(dc, {box.x - 2, box.y - 2, box.w + 4, box.h + 4}, RGB(200, 170, 90));
    fill(dc, box, paper);
    SetTextColor(dc, RGB(240, 230, 200));
    const RECT words{box.x, box.y, box.x + box.w, box.y + box.h};
    draw_text(dc, box, paper, hint, words, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (previous) {
        SelectObject(dc, previous);
    }
    if (font) {
        DeleteObject(font);
    }
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
}
// The picture of the single-screen layouts. `area` is the 16:9 box with its corner at 0,0.
static void compose_single(DevWindow* window, Canvas& dc, RECT area) {
    window->clan_layer = false;
    const viewer_hud::Plan hud = hud_plan(window, area.right, area.bottom);
    if (draw_whole_page(window, dc, area, hud)) {
        return;
    }
    // Every scaled element, the game's picture included, is averaged over areas (HALFTONE), so no element gets uneven
    // rows at a broken scale and nothing looks sharper at one window size than at another.
    use_even_scaling(dc);
    SceneLayers layers{window, dc, area, hud};
    viewer_layers::draw_layers(window, layers, hud, area.right, area.bottom);
    const viewer_layout::Rect& main = hud.base.main;
    draw_start_hint(window, dc, area, main);
    draw_notice(window, dc, main.x, main.y, main.w, main.h);
    draw_quit_hold(window, dc, main.x, main.y, main.w, main.h);
}
// The stacked (original two-screen) window: a help band, then both screens at one even scale.
static void compose_stacked(DevWindow* window,Canvas& dc,RECT area){
    fill_black(dc,area);
    const int band=viewer_place::stacked_band(window->dpi);
    RECT help=area;help.bottom=band-2;SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(210,210,210));
    // 100% scaling keeps the original font; higher scaling gets a matching larger one.
    HFONT help_font=window->dpi>96?CreateFontW(-MulDiv(12,window->dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI"):nullptr;
    SelectObject(dc,help_font?static_cast<HGDIOBJ>(help_font):GetStockObject(DEFAULT_GUI_FONT));
    draw_text(dc,{0,0,static_cast<int>(area.right),band-2},RGB(0,0,0),
              viewer_controls::widen(viewer_notice::key_help(viewer_notice::playstation_names)).c_str(),help,DT_CENTER|DT_WORDBREAK);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));if(help_font)DeleteObject(help_font);
    const RECT display=display_rect(area,band);
    const int dw=display.right-display.left,dh=display.bottom-display.top;
    dc.set_stretch_mode(COLORONCOLOR);
    if(dc.gpu && dw>=256 && dh>=384){
        // COLORONCOLOR enlargement samples each window pixel's centre (checked against GDI in the paint test).
        if(!dc.failed && !dc.gpu->image(display.left,display.top,dw,dh,window->pixels.data(),256,0,0,256,384,viewer_gpu::nearest))dc.failed=true;
    }else gdi_island(dc,{display.left,display.top,dw,dh},RGB(0,0,0),[&](HDC target){
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth=256;bitmap.bmiHeader.biHeight=-384;
        bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
        StretchDIBits(target,display.left,display.top,dw,dh,0,0,256,384,window->pixels.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);});
    if(window->fine_w){
        const int middle=display.top+(display.bottom-display.top)/2;
        draw_picture(dc,window->fine_pixels.data(),
                     {display.left,middle,display.right-display.left,display.bottom-middle},
                     window->fine_w,window->fine_h);
    }
    draw_notice(window,dc,display.left,display.top,display.right-display.left,display.bottom-display.top);
    draw_quit_hold(window,dc,display.left,display.top,display.right-display.left,display.bottom-display.top);
}
static void count_paint(DevWindow* window,uint64_t measured){
    dev_perf_add(DEV_PERF_PAINT,measured);dev_perf_painted(window->frames);
    if(!measured)return; // IVALICE_DEV_PERF off
    window->split.total+=dev_perf_clock()-measured;
    if(++window->split.paints>=60)window->split.report(window->frames,window->gpu?"d3d11":"gdi");
}
// Direct3D path of compose_frame. False: nothing was shown (the caller paints this frame with GDI).
static bool compose_frame_gpu(DevWindow* window,HDC visible,RECT area){
    viewer_gpu::Presenter& gpu=*window->gpu;
    const bool hold=still_picture(window) && window->last_single_box.w>0;
    const uint64_t measured=dev_perf_clock();
    if(!window->gpu_dc)window->gpu_dc=CreateCompatibleDC(visible);
    if(!window->gpu_dc)return false;
    Canvas dc{window->gpu_dc,&gpu};
    struct Active{explicit Active(PresentSplit* s){active_split=s;}~Active(){active_split=nullptr;}} active(&window->split);
    bool ok=false;
    if(single_screen(window)){
        const viewer_layout::Rect box=layout_box(window,area.right,area.bottom);
        const auto& old=window->last_single_box;
        const RECT from{old.x,old.y,old.x+old.w,old.y+old.h},to{box.x,box.y,box.x+box.w,box.y+box.h};
        const bool keep=hold && old.w>0 && (area.right!=gpu.width() || area.bottom!=gpu.height());
        ok=gpu.begin(area.right,area.bottom,keep?&from:nullptr,keep?&to:nullptr);
        if(ok && (!hold || old.w<=0)){
            gpu.fill(0,0,area.right,area.bottom,0);
            gpu.origin(box.x,box.y);gpu.clip(box.x,box.y,box.x+box.w,box.y+box.h);
            compose_single(window,dc,RECT{0,0,box.w,box.h});
            gpu.origin(0,0);gpu.unclip();
        }
        if(ok)window->last_single_box=box;
    }else{
        ok=gpu.begin(area.right,area.bottom);
        if(ok){window->last_single_box={};compose_stacked(window,dc,area);}
    }
    ok=ok && !dc.failed;
    split_add(&PresentSplit::record,measured);
    if(ok && window->captures.wants(window->frames)){
        std::vector<uint32_t> pixels;
        if(gpu.read(pixels))window->captures.save(window->frames,pixels.data(),area.right,area.bottom);
        else std::fprintf(stderr,"DEV_WINDOW_CAPTURE failed frame=%llu\n",static_cast<unsigned long long>(window->frames));
    }
    const uint64_t presenting=dev_perf_clock();
    window->slow_screen.picture_given(std::chrono::steady_clock::now());
    ok=ok && gpu.present();
    window->slow_screen.picture_taken(std::chrono::steady_clock::now());
    split_add(&PresentSplit::present,presenting);
    if(!ok)return false;
    count_paint(window,measured);
    return true;
}
static bool compose_frame(DevWindow* window,HDC visible,RECT area){
    if(window->gpu){
        if(area.right<=0 || area.bottom<=0)return false;
        if(compose_frame_gpu(window,visible,area))return true;
        // Device lost, out of memory or a failed upload: GDI from now on (the swap chain is released,
        // so Windows shows the window's GDI picture again).
        std::fprintf(stderr,"DEV_WINDOW_PRESENT fallback=gdi reason=\"%s\" frame=%llu\n",window->gpu->why.empty()?"drawing failed":window->gpu->why.c_str(),
                     static_cast<unsigned long long>(window->frames));
        window->gpu.reset();
        if(window->gpu_dc){DeleteDC(window->gpu_dc);window->gpu_dc=nullptr;}
        window->last_single_box={};
    }
    // Item List and Fitting Room can own the screen before their first readable page.
    // Keep the previous finished picture with all pointer actions disabled during entry.
    const bool hold=still_picture(window) && window->last_single_box.w>0;
    if(!size_backing(window,visible,area.right,area.bottom,hold))return false;
    uint64_t measured=dev_perf_clock();
    Canvas dc{window->backing_dc,nullptr};
    struct Active{explicit Active(PresentSplit* s){active_split=s;}~Active(){active_split=nullptr;}} active(&window->split);
    if(single_screen(window)){
        // v0.4.1: everything is laid out and drawn in the 16:9 box (the viewport origin moves every
        // drawing call there; bars outside it stay black).
        const viewer_layout::Rect box=layout_box(window,area.right,area.bottom);
        if(!hold || window->last_single_box.w<=0){
            FillRect(dc,&area,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            POINT origin{};SetViewportOrgEx(dc,box.x,box.y,&origin);
            IntersectClipRect(dc,0,0,box.w,box.h);
            compose_single(window,dc,RECT{0,0,box.w,box.h});
            SelectClipRgn(dc,nullptr);SetViewportOrgEx(dc,origin.x,origin.y,nullptr);
        }
        window->last_single_box=box;
    }else{
        window->last_single_box={};
        compose_stacked(window,dc,area);
    }
    const uint64_t blitting=dev_perf_clock();
    window->slow_screen.picture_given(std::chrono::steady_clock::now());
    BitBlt(visible,0,0,area.right,area.bottom,dc,0,0,SRCCOPY);
    window->slow_screen.picture_taken(std::chrono::steady_clock::now());
    split_add(&PresentSplit::blit,blitting);
    window->captures.after_present(window->frames,dc,visible,window->backing_bitmap,window->original_bitmap,area.right,area.bottom);
    count_paint(window,measured);
    return true;
}
// The window can go to another screen, and the player can change the refresh rate.
static void look_at_screen(DevWindow* window) {
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    const bool is_known = GetMonitorInfoW(MonitorFromWindow(window->handle, MONITOR_DEFAULTTONEAREST), &monitor) &&
                          EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode);
    const DWORD refresh_hz = is_known ? mode.dmDisplayFrequency : 0;
    window->slow_screen.screen_is(refresh_hz > 1 ? refresh_hz : 0); // 0 and 1 stand for "as the hardware likes"
}
static uint32_t key_button(const DevWindow* window,WPARAM key){return key<256?window->keys[key]:0u;}
static void toggle_info(DevWindow* window){
    window->cancel_pointer(); // the same place of the window is another place of the game in the other view
    window->map_dial.toggle(window->layout.info);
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
// The keyboard and all gamepads together.
static void update_buttons(DevWindow* window){
    uint32_t held = window->pad_buttons;
    for(unsigned code=0;code<256;++code)if(window->down[code])held|=key_button(window,code);
    viewer_buttons::change_held_buttons(window, held, toggle_info);
}
static void record_key(DevWindow* window,WPARAM key,bool down){
    if(key>=256)return;
    if(down && !window->down[key])window->last_input_pad=false;
    window->down[key]=down;update_buttons(window);
}
// With Shift or Num Lock a key of the number pad changes its name while it is held: Num8 goes down, Up comes back. So
// the place on the keyboard (scan code and the "extended" bit) remembers under which name the key went down.
static unsigned key_place(LPARAM value) { return (static_cast<unsigned>(value) >> 16) & 0x1FF; }
static void remember_key(DevWindow* window, WPARAM key, LPARAM value) {
    uint8_t& known = window->key_at_place[key_place(value)];
    if (known && known != key) {
        record_key(window, known, false); // the repeats of a held key can already have the other name
    }
    known = key_place(value) ? static_cast<uint8_t>(key) : 0;
}
static WPARAM forget_key(DevWindow* window, WPARAM key, LPARAM value) {
    const uint8_t known = std::exchange(window->key_at_place[key_place(value)], uint8_t{0});
    return known ? known : key;
}
static bool viewer_focused(const DevWindow* window){
    return GetFocus()==window->handle && !IsIconic(window->handle);
}
template <class Reader>
static uint32_t poll_gamepad_input(DevWindow* window, Reader& reader, bool focused) {
    const uint32_t buttons = reader.poll(focused);
    const uint32_t physical = reader.physical();
    // The game sees zero in the background. A click pressed in another window
    // or rejected by Controls must also be released before it can toggle a view.
    if (!focused) {
        window->stick_clicks_until_release = window->controls.pad.apply(physical) & DevWindow::stick_clicks;
    } else {
        window->stick_clicks_until_release &= buttons;
    }
    const uint32_t pad = buttons & ~window->stick_clicks_until_release;
    if (pad) { // always 0 in the background
        window->stay_awake.pad_is_used(std::chrono::steady_clock::now());
    }
    if (pad & ~window->pad_buttons) {
        window->last_input_pad = true;
    }
    if (pad != window->pad_buttons) {
        window->pad_buttons = pad;
        update_buttons(window);
    }
    return physical;
}
static void poll_gamepads(DevWindow* window) {
    poll_gamepad_input(window, window->pads, viewer_focused(window));
}
static uint32_t poll_controls_pad(void* context) {
    auto* window = static_cast<DevWindow*>(context);
    return poll_gamepad_input(window, window->pads, false);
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
    window->cancel_pointer();
    window->pacing.clear_holds();
    window->quit_hold.release();
    // A click may start while a menu is blocking the poll loop. Use the first
    // report as the baseline for both clicks. Movement still resumes immediately.
    window->stick_clicks_until_release = DevWindow::stick_clicks;
    window->held=0;window->pad_buttons=0;for(auto& down:window->down)down=false;
    window->key_at_place.fill(0);
    for(auto& until:window->latch_until)until=0;
}
// ---- Menu bar (Windows only for v0.2.0; the SDL window has no native menu).
enum : UINT {MENU_QUIT=101,MENU_CONTROLS=201,MENU_FULLSCREEN=301,MENU_INFO=302,MENU_LAW=303,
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
    AppendMenuW(view,MF_STRING,MENU_INFO,L"Show &DS screens\tR3 / I");
    AppendMenuW(view,MF_STRING,MENU_LAW,L"&Objective panel / Clan page\tL3 / J");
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
    const auto card=card_key_target(window);
    enable(MENU_LAW,card!=viewer_clan_page::Key::none);
    check(MENU_LAW,card==viewer_clan_page::Key::law?window->law_open:card==viewer_clan_page::Key::clan && window->clan_page.open);
    // Save-state items show their current keys (Settings > Controls can change them).
    for(unsigned row:{viewer_controls::ROW_SAVE_STATE,viewer_controls::ROW_LOAD_STATE}){
        const std::string keys=window->controls.describe_keys(row);
        const std::wstring text=std::wstring(row==viewer_controls::ROW_SAVE_STATE?L"&Save state":L"&Load state")+
                                (keys=="none"?std::wstring():L"\t"+viewer_controls::widen(keys));
        const UINT id=row==viewer_controls::ROW_SAVE_STATE?MENU_SAVE_STATE:MENU_LOAD_STATE;
        ModifyMenuW(m,id,MF_BYCOMMAND|MF_STRING,id,text.c_str());
    }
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
    host.map = &window->controls;
    host.poll_pad = poll_controls_pad;
    host.path = window->controls_path;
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
    text += L"\nHold Esc: quit    " + viewer_controls::widen(window->controls.fast_forward_hint()) +
            L"    Mouse: touch screen\n";
    if(single_screen(window)){
        text+=L"F11: full screen    R3 / I: DS screens    L3 / J: Objective panel / Clan page\n";
    }
    text+=L"\nChange DS buttons and save-state keys in Settings > Controls...";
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
    case MENU_LAW:card_key(window);break;
    case MENU_HELP_CONTROLS:
        window->audio.suspend();
        MessageBoxW(handle,controls_text(window).c_str(),L"Controls",MB_OK|MB_ICONINFORMATION);
        clear_input(window);break;
    case MENU_ABOUT:
        window->audio.suspend();
        MessageBoxW(handle,viewer_controls::widen(viewer_notice::about_text()).c_str(),L"About Project Ivalice",
                    MB_OK|MB_ICONINFORMATION);
        clear_input(window);break;
    default:break;
    }
}
// ---------------------------------------------------------------- placement
// The picture's shape in this presentation at `dpi` (dev_window_placement.hpp).
static viewer_place::Shape client_shape(const DevWindow* window,int dpi){
    if(!single_screen(window))return viewer_place::stacked_shape(viewer_place::stacked_band(dpi));
    return viewer_place::wide_shape();
}
// window.ini section: each presentation remembers its own size.
static const char* place_section(const DevWindow* window){
    return single_screen(window)?"widescreen":"standard";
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
// One step of the mouse with its left button. A press on the game's touch screen keeps the mouse until it is let go.
static void follow_mouse(DevWindow* window, HWND handle, UINT message, LPARAM value) {
    using viewer_pointer::Step;
    const Step step = message == WM_LBUTTONDOWN ? Step::press : message == WM_MOUSEMOVE ? Step::move : Step::release;
    if (step == Step::press) {
        window->law_cards.popup.player_input = true;
    }
    RECT area{};
    GetClientRect(handle, &area);
    const int x = static_cast<short>(LOWORD(value));
    const int y = static_cast<short>(HIWORD(value));
    viewer_layout::Point touch;
    if (single_screen(window)) {
        const auto point = viewer_pointer::point_of_step(window, step, area.right, area.bottom, x, y);
        if (!point) {
            return;
        }
        touch = *point;
    } else {
        const POINT point = display_point(area, viewer_place::stacked_band(window->dpi), x, y);
        touch = {static_cast<int>(point.x), static_cast<int>(point.y)};
    }
    if (step == Step::press) {
        window->touch.press(touch.x, touch.y, window->frames);
        if (window->touch.held) {
            SetCapture(handle);
        }
    } else {
        window->touch.move(touch.x, touch.y);
        if (step == Step::release) {
            window->touch.release();
        }
    }
    if (!window->touch.held && GetCapture() == handle) {
        ReleaseCapture();
    }
}
// True: the mouse is over a place that takes no click, and has the system's no-entry cursor now.
static bool show_dead_place(const DevWindow* window, HWND handle) {
    if (!hud_mode(window)) {
        return false;
    }
    POINT mouse{};
    RECT area{};
    GetCursorPos(&mouse);
    ScreenToClient(handle, &mouse);
    GetClientRect(handle, &area);
    if (!viewer_pointer::is_dead_place(window, area.right, area.bottom, mouse.x, mouse.y)) {
        return false;
    }
    const LPCWSTR no_entry = MAKEINTRESOURCEW(32648); // IDC_NO
    SetCursor(LoadCursorW(nullptr, no_entry));
    return true;
}
// ---------------------------------------------------------------- keyboard
// The keys of the single-screen layouts. None of them is a key of the game.
static bool press_view_key(DevWindow* window, WPARAM key, bool is_repeat) {
    if (key == 'I') {
        if (!is_repeat) {
            toggle_info(window);
        }
        return true; // held, it must not become a button of the game either
    }
    if (is_repeat) {
        return false;
    }
    if (key == 'J') {
        card_key(window);
        return true;
    }
    if (key == VK_F11) {
        toggle_fullscreen(window);
        return true;
    }
    return false;
}
// These functions say whether the key was for us. Windows gets the other ones.
static bool press_key(DevWindow* window, HWND handle, WPARAM key, LPARAM value) {
    const bool is_repeat = (value & (1L << 30)) != 0; // of a key that is held
    if (key == VK_TAB) {
        // Ignore repeats, including ones arriving after focus returns.
        if (GetFocus() == handle && !is_repeat) {
            window->audio.suspend();
            window->pacing.press();
        }
        return true;
    }
    if (key == VK_ESCAPE) { // it must be held (QuitHold, about 1.5 s); a short press does nothing
        if (!is_repeat) {
            window->quit_hold.press(std::chrono::steady_clock::now());
            InvalidateRect(handle, nullptr, FALSE);
        }
        return true;
    }
    if (single_screen(window) && press_view_key(window, key, is_repeat)) {
        return true;
    }
    // Save and load state (F5 and F8 unless changed in the controls): one request for each press.
    if (key < window->actions.size() && window->actions[key]) {
        if (!is_repeat) {
            window->state_request = window->actions[key];
        }
        return true;
    }
    if (!key_button(window, key)) {
        return false;
    }
    remember_key(window, key, value);
    record_key(window, key, true);
    return true;
}
static bool release_key(DevWindow* window, HWND handle, WPARAM key) {
    if (key == VK_TAB) {
        window->pacing.release();
        return true;
    }
    if (key == VK_ESCAPE) {
        window->quit_hold.release();
        InvalidateRect(handle, nullptr, FALSE);
        return true;
    }
    if (!key_button(window, key)) {
        return false;
    }
    record_key(window, key, false);
    return true;
}
// With Alt down, a key that is let go sends another message. Our key ends here; Alt and F4 stay with Windows.
static void release_key_with_alt(DevWindow* window, WPARAM key) {
    if (key == VK_TAB) {
        window->pacing.release();
    }
    if (key == VK_ESCAPE) {
        window->quit_hold.release();
    }
    if (key_button(window, key)) {
        record_key(window, key, false);
    }
}
// ---------------------------------------------------------------- messages
// Moved to a monitor with another scaling, or the scaling was changed: the picture keeps its size relative to the
// screen, and an exact 16:9 (or stacked) picture stays exact. `suggested`: where Windows would put the window.
static void change_dpi(DevWindow* window, HWND handle, int new_dpi, const RECT* suggested) {
    const int old_dpi = window->dpi;
    if (new_dpi > 0) {
        window->dpi = new_dpi;
    }
    if (window->fullscreen) { // it goes on covering its monitor
        InvalidateRect(handle, nullptr, FALSE);
        return;
    }
    RECT client{};
    GetClientRect(handle, &client);
    int width = client.right;
    int height = client.bottom;
    viewer_place::scale_client(client.right, client.bottom, old_dpi, window->dpi, client_shape(window, old_dpi),
                               client_shape(window, window->dpi), width, height);
    window->placing = true;
    if (suggested) {
        SetWindowPos(handle, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if (!IsZoomed(handle) && !IsIconic(handle)) {
        fit_client(handle, width, height);
    }
    window->placing = false;
    record_normal(window, false);
    GetClientRect(handle, &client);
    std::fprintf(stderr, "DEV_WINDOW_LAYOUT dpi_changed=%d from=%d client=%ldx%ld\n", window->dpi, old_dpi,
                 client.right, client.bottom);
    InvalidateRect(handle, nullptr, FALSE);
}
static void change_size(DevWindow* window, HWND handle, WPARAM what) {
    if (!window->fullscreen && !window->placing) {
        if (what == SIZE_MAXIMIZED) {
            window->maximized = true;
        } else if (what == SIZE_RESTORED) {
            window->maximized = false;
        }
    }
    if (what == SIZE_MINIMIZED) {
        window->cancel_pointer();
        window->audio.suspend();
    }
    InvalidateRect(handle, nullptr, FALSE);
}
static void paint(DevWindow* window, HWND handle) {
    PAINTSTRUCT painting{};
    HDC visible = BeginPaint(handle, &painting);
    RECT area{};
    GetClientRect(handle, &area);
    compose_frame(window, visible, area);
    EndPaint(handle, &painting);
}
// The keyboard, the mouse and the menu bar. Nothing: Windows does the rest (DefWindowProc).
static std::optional<LRESULT> handle_input(DevWindow* window, HWND handle, UINT message, WPARAM key, LPARAM value) {
    switch (message) {
    case WM_KEYDOWN:
        return press_key(window, handle, key, value) ? std::optional<LRESULT>(0) : std::nullopt;
    case WM_KEYUP:
        return release_key(window, handle, forget_key(window, key, value)) ? std::optional<LRESULT>(0) : std::nullopt;
    case WM_SYSKEYUP:
        release_key_with_alt(window, forget_key(window, key, value));
        break;
    case WM_LBUTTONDOWN:
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        follow_mouse(window, handle, message, value);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(value) == HTCLIENT && show_dead_place(window, handle)) {
            return TRUE;
        }
        break;
    case WM_CANCELMODE:
        window->touch.cancel(); // Windows then lets go of the mouse
        break;
    case WM_CAPTURECHANGED:
        if (window->touch.held) {
            window->touch.cancel();
        }
        return 0;
    case WM_DEVICECHANGE:
        window->pads.device_change();
        break;
    case WM_INITMENUPOPUP:
        update_menu(window);
        break;
    case WM_COMMAND:
        if (HIWORD(key) == 0 && value == 0) {
            menu_command(window, LOWORD(key));
            return 0;
        }
        break;
    }
    return std::nullopt;
}
// The window itself: its place, its size, its picture and its end.
static std::optional<LRESULT> handle_window(DevWindow* window, HWND handle, UINT message, WPARAM key, LPARAM value) {
    switch (message) {
    case WM_CLOSE:
        window->audio.suspend();
        window->closing = true;
        ShowWindow(handle, SW_HIDE);
        return 0;
    case WM_DESTROY:
        window->audio.close();
        window->closing = true;
        release_backing(window);
        if (window->menu && GetMenu(handle) != window->menu) {
            DestroyMenu(window->menu); // detached in full screen
        }
        window->menu = nullptr;
        return 0;
    case WM_ERASEBKGND:
        return 1; // the whole picture is ready before it is shown: never an empty window in between
    case WM_ENTERMENULOOP: // the game waits while the menu bar is open, so nothing may stay held
        window->audio.suspend();
        clear_input(window);
        break;
    case WM_EXITMENULOOP:
        clear_input(window);
        break;
    case WM_ENTERSIZEMOVE:
        window->audio.suspend();
        break;
    case WM_KILLFOCUS:
        window->audio.suspend();
        clear_input(window);
        return 0;
    case WM_DPICHANGED:
        change_dpi(window, handle, static_cast<int>(HIWORD(key)), reinterpret_cast<const RECT*>(value));
        return 0;
    case WM_WINDOWPOSCHANGED:
        record_normal(window, false);
        break; // Windows still sends WM_SIZE and WM_MOVE
    case WM_SIZE:
        change_size(window, handle, key);
        return 0;
    case WM_PAINT:
        paint(window, handle);
        return 0;
    }
    return std::nullopt;
}
static LRESULT CALLBACK window_proc(HWND handle, UINT message, WPARAM key, LPARAM value) {
    auto* window = reinterpret_cast<DevWindow*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        window = static_cast<DevWindow*>(reinterpret_cast<CREATESTRUCTW*>(value)->lpCreateParams);
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    }
    if (window) {
        if (const auto result = handle_input(window, handle, message, key, value)) {
            return *result;
        }
        if (const auto result = handle_window(window, handle, message, key, value)) {
            return *result;
        }
    }
    return DefWindowProcW(handle, message, key, value);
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
// v0.4.3: Direct3D 11 presentation by default (dev_window_gpu_win32.hpp); GDI when asked
// (IVALICE_DEV_PRESENT=gdi), in a Remote Desktop session, or when the PC has no usable Direct3D 11.
static void start_presenter(DevWindow* window){
    char value[16]{};size_t length=0;
    const bool set=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_PRESENT") && length>1;
    const std::string choice=set?value:"auto";
    if(choice=="gdi"){std::fprintf(stderr,"DEV_WINDOW_PRESENT path=gdi reason=requested\n");return;}
    if(choice!="auto" && choice!="d3d11")std::fprintf(stderr,"DEV_WINDOW_PRESENT unknown=\"%s\" (gdi or d3d11)\n",choice.c_str());
    if(GetSystemMetrics(SM_REMOTESESSION)){std::fprintf(stderr,"DEV_WINDOW_PRESENT path=gdi reason=remote-desktop\n");return;}
    auto gpu=std::make_unique<viewer_gpu::Presenter>();
    // Measurement knobs (spare A/B): IVALICE_DEV_PRESENT_LATENCY=1..3, IVALICE_DEV_PRESENT_TEARING=1.
    if(!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_PRESENT_LATENCY") && length==2 && value[0]>='1' && value[0]<='3')
        gpu->latency=static_cast<unsigned>(value[0]-'0');
    gpu->tearing=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_PRESENT_TEARING") && length==2 && value[0]=='1';
    if(!gpu->create(window->handle)){
        std::fprintf(stderr,"DEV_WINDOW_PRESENT path=gdi reason=\"%s\"\n",gpu->why.c_str());return;
    }
    const unsigned level=static_cast<unsigned>(gpu->feature_level());
    std::fprintf(stderr,"DEV_WINDOW_PRESENT path=d3d11 level=%u.%u swap=%s latency=%u tearing=%d\n",(level>>12)&15u,(level>>8)&15u,
                 gpu->swap_name(),gpu->latency,gpu->tearing_on()?1:0);
    window->gpu=std::move(gpu);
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
        // v0.4.3 (decision 3): only single-hud with IVALICE_DEV_WIDE opens the single-screen (Widescreen)
        // layout; any other value keeps the standard window, with a one-line note.
        char layout[32]{};size_t length=0;
        size_t wide_size=0;const bool wide=!getenv_s(&wide_size,nullptr,0,"IVALICE_DEV_WIDE") && wide_size>1;
        const errno_t read=getenv_s(&length,layout,sizeof(layout),"IVALICE_DEV_LAYOUT");
        if(read==0 && length>0){
            const char* note=nullptr;
            window->layout=viewer_layout::parse(layout,wide,&note);
            if(note)std::fprintf(stderr,"DEV_WINDOW_LAYOUT value=%s: %s\n",layout,note);
        }else if(length>0)
            std::fprintf(stderr,"DEV_WINDOW_LAYOUT value too long: unknown or removed layout; using the standard two-screen window\n");
    }
    {size_t length=0;char value[2]{};
     window->captures.configure();
     window->auction_trace=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_AUCTION_TRACE") && length==2 && value[0]=='1';}
    {size_t length=0;char value[96]{};
     if(!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_CARD_DROP") && length>1){
        window->card_drops=viewer_card_owner::parse_drops(value);
        std::fprintf(stderr,"DEV_WINDOW_CARD_DROP qa ranges=%d text=%s\n",window->card_drops.count,value);
     }
     if (!getenv_s(&length, value, sizeof(value), "IVALICE_DEV_PAGE_DOUBT") && length > 1) {
         window->doubts = viewer_card_owner::parse_drops(value);
         std::fprintf(stderr, "DEV_PAGE_DOUBT qa ranges=%d text=%s\n", window->doubts.count, value);
     }}
    {size_t length=0;char value[8]{};
     const bool set=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_PRESENT_ON_TIME") && length>0;
     window->present_on_time=viewer_pacing::present_on_time(set?value:nullptr);
     std::fprintf(stderr,"DEV_WINDOW_PRESENT_ON_TIME %s\n",window->present_on_time?"on":"off");}
    // Real screen pixels from here on: no bitmap stretching at 125%/150%
    // Windows scaling (dev_window_dpi_win32.hpp). Must precede the window.
    const char* awareness=viewer_dpi::make_aware();
    if(single_screen(window)){
        { // Judge panel names: IVALICE_DEV_WIDE_ASSETS, else wide-assets.ivwa beside the game's folder
            char path[1024]{};size_t length=0;
            auto load_assets=[&](const char* file){
                if(!window->law_assets.load(file))return false;
                const auto catalog=std::filesystem::u8path(file).parent_path()/"clan-quests.bin";
                window->clan_catalog.load(catalog.string().c_str());
                return true;
            };
            if(!getenv_s(&length,path,sizeof(path),"IVALICE_DEV_WIDE_ASSETS") && length>1)load_assets(path);
            if(!window->law_assets.ok()){
                wchar_t exe[1024]{};const DWORD n=GetModuleFileNameW(nullptr,exe,1024);
                std::wstring dir(exe,n<1024?n:0);dir=dir.substr(0,dir.find_last_of(L"/\\")+1);
                for(const wchar_t* rel:{L"wide-assets.ivwa",L"../wide-assets.ivwa"}){
                    const std::wstring w=dir+rel;char narrow[1024]{};
                    if(WideCharToMultiByte(CP_UTF8,0,w.c_str(),-1,narrow,sizeof(narrow),nullptr,nullptr)>0 && load_assets(narrow))break;
                }
            }
            std::fprintf(stderr,"DEV_WINDOW_LAW assets=%d icons=%d\n",window->law_assets.ok()?1:0,window->law_assets.icons.ok()?1:0);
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
    window->handle=CreateWindowExW(0,type.lpszClassName,L"Project Ivalice",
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
            std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=single info=%d client=%ldx%ld dpi=%d\n",
                         window->layout.info?1:0,client.right,client.bottom,window->dpi);
        else std::fprintf(stderr,"DEV_WINDOW_LAYOUT mode=stacked client=%ldx%ld dpi=%d\n",client.right,client.bottom,window->dpi);
    }
    start_presenter(window);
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
    bool close=false;*buttons=window->clan_keys.pass(*buttons,clan_page_blocks(window),close);
    if(close)window->clan_page.toggle();
    if(system_panel(window) && window->system_page==DevWindow::SystemPage::slots)
        *buttons=viewer_system_slots::directions(window->system_slots,*buttons);
    dev_perf_add(DEV_PERF_WINDOW,measured);return 1;
}
unsigned dev_window_take_state_request(DevWindow* window){
    if(!window)return 0;
    const unsigned request=window->state_request;window->state_request=0;
    if(request)std::fprintf(stderr,"DEV_WINDOW_STATE_REQUEST action=%s frame=%llu\n",request==1?"save":"load",static_cast<unsigned long long>(window->frames));
    return request;
}
void dev_window_snapshot_loaded(DevWindow* window) {
    // A restored battle can already have the Judge card or Unit Info under the startup hint.
    window->hint_until = {};
    window->audio.suspend(); // the sound from before must not run into the sound of the state
    reset_loaded_pages(window);
}
void dev_window_notice(DevWindow* window,const char* text){
    if(!window || !text)return;
    window->notice=viewer_controls::widen(text);
    // Long answers (why a state cannot load and how to continue) stay up long enough to read.
    window->notice_until=std::chrono::steady_clock::now()+std::chrono::milliseconds(viewer_notice::duration_ms(window->notice.size()));
    if(window->handle)InvalidateRect(window->handle,nullptr,FALSE);
}
int dev_window_present(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame){
    return dev_window_present_wide(window,upper,lower,lower,256,nullptr,0,frame);
}
// Owner (2026-12-06): in battles the R3 / I classic view shows the TRUE DS lower screen. The
// widescreen HUD shift moves the game's edge cards outward by the side width, so the 256-wide
// lower buffer showed them cut at its edges ("3/5 Unit(s)", HP panels). While classic view is on
// the runtime leaves every card at its DS place (presentation only: the game never reads it).
// v0.4.3 gap 7: the same while the Clan Trials card shows the game's lower screen in its 4:3 frame
// (the B pill and the notice's PAGE strip stay at their DS places inside the frame), and while the Auction House card
// shows it in its arena.
int dev_window_wide_hud(const DevWindow* window){
    const viewer_view_switch::AskedView view(window);
    return window && moves_edge_pieces(window);
}
// v0.4.3 B + rework (owner, Dec 12): while a Unit Info card replaces the game's windows, the 16:9 picture is rendered
// without them; the guest's own render (and the DS screens the cards read) keeps them.
// While a card holds its parent page (the next one has not drawn yet) the rows stay without the windows, so the card that
// follows never starts with them (dev_unit_info_view.hpp).
int dev_window_presented_ui(const DevWindow* window){
    const viewer_view_switch::AskedView view(window);
    if(window && hud_mode(window) && !window->layout.info &&
       window->dispatch.wants_board)return 3;
    if(window && window->battle_unit.is_open && shows_widescreen(window))return viewer_battle_unit::presented_mode;
    if(window && wants_bare_scene(window))return 5; // dev_bare_scene_mode: the shop without the game's list and words
    if(window && window->pub_cards.bare && window->wide_w>256u)return 5; // the Pub without the game's quest list, notice and footers (dev_pub_cards.hpp)
    if(!window)return 0;
    // The first render after loading is requested before the window has seen the Jobs page.
    if (job_resume::transition.take_request() && hud_mode(window) &&
        !window->layout.info && !shows_both_screens(window) && !trials_view(window)) {
        return 1;
    }
    const bool cards=hud_mode(window) && !window->layout.info && !shows_both_screens(window) && !trials_view(window) &&
           window->wide_w>256u;
    // Both DS screens are up inside these two. Our page follows them at once, so its rows are asked for all the time: a
    // request takes two pictures, and those would show the hall with no page at all.
    const bool has_page_afterwards = window->ability_cards.native_page ||
                                     viewer_selected_unit::is_inside_recruit({window->guest_ram});
    const int rows=viewer_unit_info::rows_wanted((hud_mode(window) && !window->layout.info && has_page_afterwards) ||
           (cards && (window->jobs_cards.visible || window->ability_cards.visible || window->party_equipment.visible ||
           window->selected_unit.visible || window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
           window->selected_unit.holding_parent || window->selected_unit.preparing || window->unit_view.bridge ||
           (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id))),
           cards && window->roster_items,window->plain_roster.visible,cards && window->roster_sliding);
    const int request = scene_room::pack(rows, rows == 1 ? window->selected_unit.room() : scene_room::Room{});
    job_resume::transition.record_request(window->frames, request);
    return request;
}
int dev_window_full_pictures(const DevWindow* window){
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
void dev_window_guest_ram(DevWindow* window,const uint8_t* main_ram){if(window)window->guest_ram=main_ram;}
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
void dev_window_scaled_source(DevWindow* window,DevWindowScaledSource source,unsigned scale){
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
static void observe_frame(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame){
    std::memcpy(window->pixels.data(),upper,256u*192u*sizeof(uint32_t));
    std::memcpy(window->pixels.data()+256u*192u,lower,256u*192u*sizeof(uint32_t));
    viewer_new_picture::observe(window, {upper, lower, lower_wide, lower_width, ui_groups, ui_count, frame});
}
int dev_window_present_wide(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame){
    if(!window || !upper || !lower)return 0;
    uint64_t measured=dev_perf_clock();pump(window);check_quit_hold(window);
    if(window->closing){dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    if(viewer_view_switch::take_picture(window))
        observe_frame(window,upper,lower,lower_wide,lower_width,ui_groups,ui_count,frame);
    // A loaded save state (F8) moves the frame number back. Short-tap latches set at
    // later frames would keep those DS buttons pressed until the count caught up again
    // (tens of seconds of A/B/X/directions held). Drop them.
    if(frame<window->frames){for(auto& until:window->latch_until)until=0;window->touch.rewind();}
    window->frames=frame;
    window->slow_screen.frame_finished(std::chrono::steady_clock::now());
    const viewer_pacing::GameGoesOn goes_on{window->slow_screen};
    if(window->slow_screen.asks_for_screen())look_at_screen(window);
    // A slow screen shows the picture as soon as it can; waiting first would only make it later.
    const bool waits_first=window->present_on_time && !window->slow_screen.found();
    // Limit only the viewer to approximately real-time; guest/device clocks
    // and headless runs retain their existing behavior.
    auto pace=[window](){
        auto before=std::chrono::steady_clock::now();
        window->pacing.max_debt=window->slow_screen.max_debt();
        auto due=window->pacing.deadline(window->frames,before);
        if(before<due){window->wait.until(due);auto after=std::chrono::steady_clock::now();
            dev_perf_pacing(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count()),
                            static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(due-before).count()));}
    };
    // Fast-forward: draw about 60 pictures a second instead of every frame, so a screen that
    // waits for its refresh cannot hold the game at normal speed. QA capture frames always draw.
    const auto now=std::chrono::steady_clock::now();
    const bool draw=!viewer_pacing::leaves_picture_out(*window,frame,now) &&
                    (window->fast_paint.due(window->pacing.mode==ViewerPacing::Mode::fast_forward,now) ||
                     window->captures.wants(frame));
    if(waits_first){
        // Same schedule (Pacer::deadline of this frame); only the order changes: the frame
        // is shown at its slot instead of as soon as emulation finished. The wait is not
        // counted as window time.
        dev_perf_add(DEV_PERF_WINDOW,measured);
        pace();
        measured=dev_perf_clock();
        if(draw){InvalidateRect(window->handle,nullptr,FALSE);UpdateWindow(window->handle);}
        dev_perf_add(DEV_PERF_WINDOW,measured);
        if(window->audio.enabled())window->audio.present(audio_audible(window));
        return 1;
    }
    if(draw){InvalidateRect(window->handle,nullptr,FALSE);UpdateWindow(window->handle);}
    dev_perf_add(DEV_PERF_WINDOW,measured);
    if(window->audio.enabled())window->audio.present(audio_audible(window));
    pace();
    return 1;
}
void dev_window_destroy(DevWindow* window){
    if(!window)return;
    std::fprintf(stderr,"DEV_WINDOW_PACING close frames=%llu dropped_debt=%llu wait=%s\n",
                 static_cast<unsigned long long>(window->frames),static_cast<unsigned long long>(window->pacing.rebases),window->wait.name());
    std::fprintf(stderr,"DEV_WINDOW_FAST_FORWARD undrawn_frames=%llu\n",static_cast<unsigned long long>(window->fast_paint.skipped));
    window->slow_screen.report();
    save_placement(window);
    window->gpu.reset();if(window->gpu_dc){DeleteDC(window->gpu_dc);window->gpu_dc=nullptr;}
    if(IsWindow(window->handle))DestroyWindow(window->handle);release_backing(window);delete window;
}
