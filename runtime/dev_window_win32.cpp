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
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Real-time pacing that drops (never catches up) debt after slow stretches;
// only held Tab runs faster than real time.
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
    bool closing=false;
    uint32_t held=0,pad_buttons=0; // held = keyboard | gamepads
    bool down[256]{};
    uint64_t frames=0,latch_until[12]{};
    ViewerTouch touch;
    std::vector<uint32_t> pixels=std::vector<uint32_t>(256u*384u,0);
    ViewerPacing pacing;
    viewer_pacing::FastPaint<> fast_paint; // fast-forward draws ~60 pictures a second, not every frame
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
    viewer_hud::Restart restart; // a soft reset: nothing of ours until the game draws again
    viewer_page_memory::Reader pages; // v0.4.3: the page from game memory (dev_window_page_memory.hpp)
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
    bool law_open=false;     // objective/law panel (J / L3 / helm click)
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
    // GPU mode: the same once-per-size helm picture as pixels (kept exactly like helm_dc, see compose_single).
    std::vector<uint32_t> helm_px;int helm_px_w=0,helm_px_h=0;
    // Pass 5 (opt-in IVALICE_DEV_SHOP_PANEL=1): Shop Buy detail panel, drawn
    // from read-only game values (dev_window_shop.hpp).
    bool shop_panel=false,shop_logged=false;const uint8_t* guest_ram=nullptr;
    viewer_shop::Tracker shop;
    // v0.4.3 (dev_window_card_owner.hpp): the last Shop / Fitting Room card picture, kept while
    // guest memory says that visit is still open; the older draft panels never draw in widescreen.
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
    viewer_pub_trials::Card trials_card;viewer_pub_trials::MovingPage trials_movement;bool trials_visible=false;int trials_logged=-1;
    // v0.4.3 (owner, Dec 12): the Auction House card (dev_auction_house.hpp); house_logged = last logged state (diagnostic).
    viewer_auction_house::Card house_card;int house_logged=-1;
    viewer_ability_cards::State ability_cards;
    bool auction_bidding_enabled=true;
    bool auction_trace=false;
    bool last_input_pad=false;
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
    viewer_weak::Band weak;         // Weak / Half Damage / Immune / Absorb beside the attack preview (dev_window_weak.hpp)
    viewer_hud::CardPlace law_place; // where it stands while it is open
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
    // v0.4.3 Direct3D 11 presentation (dev_window_gpu_win32.hpp); null = GDI. gpu_dc measures text
    // and draws text into small bitmaps in that mode. IVALICE_DEV_PRESENT=gdi keeps GDI.
    std::unique_ptr<viewer_gpu::Presenter> gpu;
    HDC gpu_dc=nullptr;
    PresentSplit split;
};
static bool single_screen(const DevWindow* window){return window->layout.mode==viewer_layout::Mode::single;}
// v0.4.3 (owner, decision 3 "Delete"): the widescreen HUD layout is the only single-screen layout.
static bool hud_mode(const DevWindow* window){return single_screen(window);}
static bool bidding_view(const DevWindow* window){
    return window->bidding_page!=viewer_auction_bidding::Presentation::native && window->bidding_page!=viewer_auction_bidding::Presentation::both && window->wide_mode && hud_mode(window);
}
static bool clan_prototype(const DevWindow* window){
    return window->clan_menu_prototype && hud_mode(window) && window->clan_transition.visible && !window->layout.info;
}
static bool system_panel(const DevWindow* window){
    return window->system_page!=DevWindow::SystemPage::none && viewer_clan::is_drawn(window->system_canvas) &&
           window->wide_mode && hud_mode(window) && !window->layout.info;
}
// Save, Load, Config: a page for the whole window. The popups of the System menu leave the map around them.
static bool has_whole_system_page(const DevWindow* window) {
    return system_panel(window) && window->system_page != DevWindow::SystemPage::menu &&
           window->system_page != DevWindow::SystemPage::overlay;
}
static bool shop_card(const DevWindow* window){
    return window->shop_cards.visible && !window->layout.info && hud_mode(window);
}
static bool trials_view(const DevWindow* window){
    return window->trials_visible && window->wide_mode && hud_mode(window) && !window->layout.info;
}
static bool is_trials_page_moving(const DevWindow* window){
    return window->trials_movement.movement.is_moving() && window->wide_mode && hud_mode(window) && !window->layout.info;
}
static bool house_view(const DevWindow* window){
    return window->house_card.visible && window->wide_mode && hud_mode(window) && !window->layout.info;
}
static bool pub_view(const DevWindow* window){
    return window->pub_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info;
}
struct MenuView {
    const std::vector<uint32_t>* canvas=nullptr;
    const viewer_clan::Layout* hits=nullptr;
};
static bool holding_menu_parent(const DevWindow* window){
    if(!window->wide_mode || !hud_mode(window) || window->layout.info)return false;
    if(bidding_view(window))return window->bidding_page==viewer_auction_bidding::Presentation::hold && !window->bidding_has_picture;
    if(window->fitting_cards.visible)return window->fitting_cards.page==viewer_fitting_cards::Page::opening;
    if(window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
       window->selected_unit.holding_parent)return true;
    return window->item_cards.hold_previous_parent;
}
// A soft reset has begun and the game has not drawn a picture since (viewer_hud::Restart): no page of ours, no held picture.
static bool screens_white(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && window->restart.on;
}
// A page is unsure for a moment: the last finished picture stays and takes no click (dev_page_guard.hpp).
static bool is_page_held(const DevWindow* window) {
    return window->page_guard.is_holding() && !window->layout.info && !screens_white(window);
}
// A page of ours asks for the last finished picture while it opens or leaves.
static bool page_keeps_picture(const DevWindow* window){
    return viewer_unit_info::still_picture(holding_menu_parent(window),
        window->selected_unit.entering || window->selected_unit.leaving ||
        (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id),window->unit_view) && !screens_white(window);
}
// The last finished picture stays on screen: nothing is drawn this frame.
static bool still_picture(const DevWindow* window) {
    return page_keeps_picture(window) || is_page_held(window);
}
// The Bazaar's card on its way over the live shop or off it (viewer_bazaar::State::above).
static bool bazaar_sliding(const DevWindow* window){
    return window->bazaar_cards.visible && window->bazaar_cards.above && window->wide_mode && hud_mode(window) &&
           !window->layout.info;
}
// The Bazaar's "A new item is available" page: its cards lie over the shop drawn without the game's own windows, so
// they show from the first picture that was drawn so.
static bool new_item_page(const DevWindow* window){
    return window->new_item.page && window->wide_mode && hud_mode(window) && !window->layout.info;
}
static bool new_item_view(const DevWindow* window){return new_item_page(window) && window->new_item.visible && window->frame_presented==5;}
// The cards that are ready this frame (no held picture; see menu_view).
static MenuView open_menu_view(const DevWindow* window){
    if(window->bazaar_cards.visible && !window->bazaar_cards.above && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->bazaar_cards.canvas,&window->bazaar_cards.hits};
    if(window->dispatch.visible)return {&window->dispatch.canvas,&window->dispatch.hits};
    if(bidding_view(window) && !window->layout.info){
        using Page=viewer_auction_bidding::Presentation;
        const auto& card=window->bidding_card;
        if(window->bidding_page==Page::live || window->bidding_current)return {&card.canvas,&card.hits};
        return {holding_menu_parent(window)?nullptr:&window->bidding_fade,&card.hits};
    }
    if(holding_menu_parent(window)){
        static const viewer_clan::Layout no_targets{};
        return {window->fitting_cards.visible && window->last_single_box.w<=0?&window->fitting_cards.canvas:nullptr,&no_targets};
    }
    if(window->fitting_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->fitting_cards.canvas,&window->fitting_cards.hits};
    if(window->jobs_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->jobs_cards.canvas,&window->jobs_cards.hits};
    if(window->ability_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->ability_cards.picture(),&window->ability_cards.hits};
    if(window->party_equipment.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->party_equipment.canvas,&window->party_equipment.hits};
    if(clan_prototype(window))return {&window->clan_transition.canvas,&window->clan_transition.hits};
    if(shop_card(window))return {&window->shop_cards.canvas,&window->shop_cards.hits};
    if(window->item_cards.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->item_cards.canvas,&window->item_cards.hits};
    if(window->selected_unit.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->selected_unit.canvas,&window->selected_unit.hits};
    if(trials_view(window))return {&window->trials_card.canvas,&window->trials_card.hits};
    if(house_view(window))return {&window->house_card.canvas,&window->house_card.hits};
    if(window->plain_roster.visible && window->wide_mode && hud_mode(window) && !window->layout.info)
        return {&window->plain_roster.canvas,&window->plain_roster.hits};
    return {};
}
// The open card, once it has a picture. Until then the game's own screens are shown.
static MenuView ready_menu_view(const DevWindow* window){
    const MenuView card=open_menu_view(window);
    return card.canvas && !viewer_clan::is_drawn(*card.canvas)?MenuView{}:card;
}
// QA only (IVALICE_DEV_CARD_DROP): inside a chosen frame range a ready Shop / Fitting Room card
// counts as not ready, so a test run can show what the window does when such a card drops out.
static MenuView live_menu_view(const DevWindow* window){
    const MenuView ready=ready_menu_view(window);
    if(window->card_drop_now && (ready.canvas==&window->shop_cards.canvas || ready.canvas==&window->fitting_cards.canvas))
        return {};
    return ready;
}
// Shop Buy/Sell and the fitting room: list or scene at the left, a drawn panel at the right.
// v0.4.1: the 16:9 box the single-screen layouts use (the whole client area otherwise).
static viewer_layout::Rect layout_box(const DevWindow* window,RECT area){
    if(!hud_mode(window))return {0,0,static_cast<int>(area.right),static_cast<int>(area.bottom)};
    return viewer_hud::layout_box(static_cast<int>(area.right),static_cast<int>(area.bottom));
}
static bool merchant_layout(const DevWindow* window){
    return window->shop_panel && (window->shop.reserve_layout() || window->fitting.active);
}
// v0.4.3: this frame's inputs to the one presentation rule (dev_window_card_owner.hpp). Game state
// only: the merchant visit and the Fitting Room owner come from guest memory.
static viewer_card_owner::Frame merchant_frame(const DevWindow* window){
    using viewer_card_owner::Family;
    viewer_card_owner::Frame f;
    f.hud=hud_mode(window);
    f.classic=window->wide_mode && f.hud && window->layout.info;
    const MenuView live=live_menu_view(window);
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
static viewer_card_owner::Show merchant_show(const DevWindow* window){
    return viewer_card_owner::decide(merchant_frame(window),window->held_family);
}
// The card on screen: a ready card, else the held Shop / Fitting Room picture (no touch targets).
static MenuView page_view(const DevWindow* window){
    const MenuView live=live_menu_view(window);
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
static MenuView menu_view(const DevWindow* window) {
    const MenuView page = page_view(window);
    if (page.canvas && window->messages.picture()) {
        return {window->messages.picture(), &window->messages.hits()};
    }
    return page;
}
// With everything of ours, also what makes way for a window of the game at the moment.
static viewer_hud::Plan whole_hud_plan(const DevWindow* window,RECT area){
    viewer_hud::Plan p=viewer_hud::plan(area.right,area.bottom,window->hud,window->layout.info,window->law_open,static_cast<int>(window->wide_w),&window->ui);
    // v0.4.3: the drawn page's geometry only where it is still the design (battle Unit Info; no longer party
    // Unit Info, and the non-widescreen layouts with their list-left geometry are gone); a carded menu or the
    // game's own screen keeps the normal 16:9 plan (dev_window_card_owner.hpp).
    if(merchant_layout(window) && viewer_card_owner::legacy_geometry(merchant_show(window))){
        const viewer_shop::Layout L=viewer_shop::layout(area.right,area.bottom);
        // v0.4 (owner): inside a battle (battle Unit Info) the 16:9 battlefield stays put and the
        // drawn page lies over it.
        if(L.ok() && p.wide.w>0 && viewer_hud::battle_view(window->hud,static_cast<int>(window->wide_w))){
            // Battle Unit Info (owner): one wide panel over the field's bottom-left, at the roster page's
            // scale; the game's description box and UNIT MENU stay visible, its nameplate behind it.
            if (window->fitting.active) p.cover = viewer_fitting_room::battle_page_rect(p.wide,L.pw,L.panel.h,L.ph);
        }
    }
    p.panels=window->place_card.cover(area.right,area.bottom);
    const int first=p.law_home.y;
    if(p.queue && window->names.visible()){p.panels[0]=window->names.cover(area.right,area.bottom);viewer_names::Names::make_room(p);}
    window->law_place.hold(p,first);
    return p;
}
static viewer_hud::Plan hud_plan(const DevWindow* window, RECT area) {
    viewer_hud::Plan plan = whole_hud_plan(window, area);
    window->make_way.leave_out_what_is_gone(plan);
    return plan;
}
// Pointer -> stacked lower-screen coordinates for the current single-screen plan.
static viewer_layout::Point single_touch(const DevWindow* window,RECT area,int x,int y){
    // Auction actions have explicit button targets. The inspection view and
    // transition frames never forward a pointer to the old token controls.
    // The lot preview (gap 8) maps its arena to the game's lower screen (menu_view below).
    if(bidding_view(window) && window->bidding_page!=viewer_auction_bidding::Presentation::preview && window->bidding_page!=viewer_auction_bidding::Presentation::watch){
        if(!window->layout.info && window->bidding_page==viewer_auction_bidding::Presentation::modal &&
           area.right>0 && area.bottom>0){
            const int sx=int(int64_t(x)*viewer_clan::width/area.right)-(viewer_clan::width-256)/2;
            const int sy=int(int64_t(y)*viewer_clan::height/area.bottom)-(viewer_clan::height-192)/2;
            if(window->bidding_state.retire_area.contains(sx,sy))return {sx,sy+192};
        }
        return {};
    }
    if (has_whole_system_page(window) && window->messages.picture()) {
        return viewer_clan::touch(window->messages.hits(), area.right, area.bottom, x, y);
    }
    if(system_panel(window)){
        if(window->system_page==DevWindow::SystemPage::cover || window->system_page==DevWindow::SystemPage::overlay)
            return {};
        if(window->system_page!=DevWindow::SystemPage::menu || area.right<=0 || area.bottom<=0 ||
           viewer_system_menu::bounds.contains(int(int64_t(x)*viewer_clan::width/area.right),
                                               int(int64_t(y)*viewer_clan::height/area.bottom)))
            return viewer_clan::touch(window->system_hits,area.right,area.bottom,x,y);
        // The System popup leaves the rest of the map and its native input in place.
        return viewer_hud::to_stacked(hud_plan(window,area),x,y,&window->ui);
    }
    if(const auto card=menu_view(window);card.hits)
        return viewer_clan::touch(*card.hits,area.right,area.bottom,x,y);
    if(window->wide_mode && !window->layout.info && window->title_crest.shown && window->title_crest.wide.valid()){
        // Widescreen title (v3): the game's menu sits at its own place in the 16:9 picture.
        const TitleWide& t=window->title_crest.wide;
        const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
        if(r.w<=0 || !r.contains(x,y))return {};
        int dx=0,dy=0;
        if(!t.to_ds(static_cast<int>(static_cast<int64_t>(x-r.x)*t.w/r.w),static_cast<int>(static_cast<int64_t>(y-r.y)*t.h/r.h),dx,dy))return {};
        return {dx,viewer_layout::screen_h+dy};
    }
    if(pub_view(window)){
        // Only the card's own places: the game's tab bar and footers are not in the picture, so the room beside the
        // card must not answer for them.
        bool covered=false;
        if(window->messages.picture())return viewer_clan::touch(window->messages.hits(),area.right,area.bottom,x,y);
        return window->pub_cards.touch(area.right,area.bottom,x,y,covered);
    }
    if(new_item_view(window)){
        bool covered=false;
        const viewer_layout::Point p=window->new_item.touch(area.right,area.bottom,x,y,covered);
        if(covered)return p;
    }
    return viewer_hud::to_stacked(hud_plan(window,area),x,y,&window->ui);
}
// Resolve only actions on the painted card. Everything else follows its stylus map.
static uint32_t menu_button_at(const DevWindow* window,RECT area,int x,int y){
    if(area.right<=0 || area.bottom<=0 || x<0 || x>=area.right || y<0 || y>=area.bottom ||
       system_panel(window))return 0;
    const auto* canvas=page_view(window).canvas;
    if(canvas && canvas==&window->unit_view.out)canvas=window->unit_view.live_card?live_menu_view(window).canvas:nullptr;
    if(!canvas)return 0;
    const int cx=int(int64_t(x)*viewer_clan::width/area.right);
    const int cy=int(int64_t(y)*viewer_clan::height/area.bottom);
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
        const auto box=layout_box(window,client);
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
// Save-state answer ("State saved", "State loaded", or why not) at the top of the
// play view for about 2.5 s; same box style as the Esc hint.
static void draw_notice(const DevWindow* window,Canvas& dc,int x,int y,int w,int h){
    if(window->notice.empty() || std::chrono::steady_clock::now()>=window->notice_until || w<=0 || h<=0)return;
    const int size=viewer_notice::letter_size(h);
    HFONT font=CreateFontW(-size,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    HGDIOBJ previous=font?SelectObject(dc,font):nullptr;
    RECT measure{0,0,viewer_notice::text_room(w,size),0};
    DrawTextW(dc,window->notice.c_str(),-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_CENTER);
    const auto colour=[](uint32_t rgb){return RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255);};
    const viewer_layout::Rect at=viewer_notice::box({x,y,w,h},size,static_cast<int>(measure.right-measure.left),
                                                    static_cast<int>(measure.bottom-measure.top));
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
// Owner decision (2026-12-06): in widescreen, R3 / I shows a clean "classic" view of the
// game's two original screens side by side, with no widescreen panels or older drafts.
static bool classic_view(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && (window->layout.info || window->party_equipment.native_pair || window->dispatch.native_pair || window->pub_cards.native_pair ||
           window->ability_cards.native_page || window->new_item.native_pair || window->item_cards.native_pair ||
           viewer_selected_unit::is_inside_recruit({window->guest_ram}) ||
           window->clan_transition.native_pair || window->messages.has_unreadable_message() || window->bidding_page==viewer_auction_bidding::Presentation::both || window->has_doubt);
}
// Both DS screens are really on the window, not only wanted by a page that is unsure for a moment. The runtime asks this
// one: while the last picture stays, it goes on drawing for 16:9, so nothing starts from a wrong place afterwards.
static bool shows_both_screens(const DevWindow* window) {
    return classic_view(window) && !is_page_held(window);
}
// The two 256x192 screens side by side, as large as fits the client area (whole window).
static void classic_rects(RECT area,viewer_layout::Rect& top,viewer_layout::Rect& bottom){
    const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,area.right,area.bottom,512,192);
    top={r.x,r.y,r.w/2,r.h};
    bottom={r.x+r.w/2,r.y,r.w-r.w/2,r.h};
}
// The painter receives the fitted 16:9 box. Pointer messages use client
// coordinates, which also include the margin on 16:10 and ultrawide screens.
static viewer_layout::Rect classic_touch_rect(const DevWindow* window,RECT client){
    const auto box=layout_box(window,client);
    viewer_layout::Rect top,bottom;
    classic_rects(RECT{0,0,box.w,box.h},top,bottom);
    bottom.x+=box.x;bottom.y+=box.y;
    return bottom;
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
static void compose_single(DevWindow* window,Canvas& dc,RECT area){
    window->clan_layer=false;
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=window->pixels.data()+256u*192u;
    if(classic_view(window)){
        fill_black(dc,area);
        viewer_layout::Rect top,bottom;classic_rects(area,top,bottom);
        stretch_crisp(dc,top.x,top.y,top.w,top.h,upper,256,0,0,256,192);
        stretch_crisp(dc,bottom.x,bottom.y,bottom.w,bottom.h,lower,256,0,0,256,192);
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    if (window->scene.is_shown()) {
        const viewer_scene::View& scene = window->scene;
        fill_black(dc, area);
        dc.set_stretch_mode(HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        draw_picture(dc, scene.pixels(), scene.place(area.right, area.bottom), scene.width(), scene.height());
        draw_clan_layer(window, dc, area);
        draw_notice(window, dc, 0, 0, area.right, area.bottom);
        draw_quit_hold(window, dc, 0, 0, area.right, area.bottom);
        return;
    }
    if(screens_white(window)){
        fill(dc,{0,0,static_cast<int>(area.right),static_cast<int>(area.bottom)},RGB((lower[0]>>16)&255,(lower[0]>>8)&255,lower[0]&255));
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    const viewer_hud::Plan hud=hud_plan(window,area);
    const viewer_layout::Plan plan=hud.base;
    // v0.4.1 (owner: "keep it all relative", crisp, no jumps): every scaled element, the game picture
    // included, goes through one area-averaging stretch (HALFTONE), so no element gets uneven
    // 2/3-pixel rows at a fractional scale and nothing looks sharper at one window size than another.
    dc.set_stretch_mode(HALFTONE);SetBrushOrgEx(dc,0,0,nullptr);
    if (has_whole_system_page(window)) {
        const auto* with_messages = window->messages.picture();
        stretch_crisp(dc,0,0,area.right,area.bottom,(with_messages ? *with_messages : window->system_canvas).data(),
                      viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height);
        draw_clan_layer(window,dc,area);
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    if(is_trials_page_moving(window) && hud.wide.w>0){
        draw_moving_trials_page(window,dc,area,hud.wide);
        draw_clan_layer(window,dc,area);
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    // A ready card, or the held picture of a Shop / Fitting Room visit the game still has open
    // (menu_view; dev_window_card_owner.hpp). No time limit: the hold ends when game memory says
    // the visit closed, and nothing older is ever drawn underneath.
    if(const auto card=menu_view(window);card.canvas){
        stretch_crisp(dc,0,0,area.right,area.bottom,card.canvas->data(),
                      viewer_clan::width,0,0,viewer_clan::width,viewer_clan::height);
        draw_clan_layer(window,dc,area);
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    const viewer_card_owner::Show show=merchant_show(window);
    if(window->wide_mode && !window->layout.info && window->title_crest.shown){
        auto& crest=window->title_crest;
        if(crest.wide.valid()){
            // v3: background + crest art, the game's shimmer and lettering, composed once per game frame.
            const viewer_layout::Rect r=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
            BITMAPINFO image{};
            image.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            image.bmiHeader.biWidth=crest.wide.w;image.bmiHeader.biHeight=-crest.wide.h;
            image.bmiHeader.biPlanes=1;image.bmiHeader.biBitCount=32;image.bmiHeader.biCompression=BI_RGB;
            (void)image;stretch_crisp(dc,r.x,r.y,r.w,r.h,crest.wide.frame.data(),crest.wide.w,0,0,crest.wide.w,crest.wide.h);
            draw_notice(window,dc,0,0,area.right,area.bottom);
            draw_quit_hold(window,dc,0,0,area.right,area.bottom);
            return;
        }
        crest.update(lower);
        const int width=plan.main.w*4/3;
        BITMAPINFO image{};
        image.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        image.bmiHeader.biWidth=crest.width;image.bmiHeader.biHeight=-crest.height;
        image.bmiHeader.biPlanes=1;image.bmiHeader.biBitCount=32;image.bmiHeader.biCompression=BI_RGB;
        (void)image;stretch_crisp(dc,plan.main.x+(plan.main.w-width)/2,plan.main.y,width,plan.main.h,crest.frame.data(),crest.width,0,0,crest.width,crest.height);
        draw_notice(window,dc,0,0,area.right,area.bottom);
        draw_quit_hold(window,dc,0,0,area.right,area.bottom);
        return;
    }
    const auto draw_field=[&](){
        if(hud.wide.w>0){
            // Widescreen battle: the adaptive composite at the native pixel scale.
            if(window->fine_w)draw_picture(dc,window->fine_pixels.data(),hud.wide,window->fine_w,window->fine_h);
            else draw_picture(dc,window->wide.data(),hud.wide,window->wide_w,192);
        }else if(window->fine_w){
            const int n=window->fine_h/192;
            const int inset=(static_cast<int>(window->wide_w)-256)/2*n;
            stretch_crisp(dc,plan.main.x,plan.main.y,plan.main.w,plan.main.h,window->fine_pixels.data(),
                          window->fine_w,inset,0,256*n,192*n);
        }else draw_screen(dc,lower,plan.main);
    };
    draw_field();
    // Battle HUD: lip, gold marker and helm plate (new art on the DS grid),
    // then the queue sprites standing on the lip, then the law panel.
    // The helm plate (many small cells) comes from a bitmap drawn once per size.
    const viewer_layout::Rect& helm=hud.helm;
    // GPU mode: the same cache as helm_dc, as pixels. Like the GDI bitmap it is drawn only when the plate's
    // size changes (black, then the fills that start inside it, clipped), and then copied 1:1. Note: that
    // cache keeps the first drawing for the size; spare captures show the plate's art up to 2 px off its
    // current fills later in a battle. Kept identical here on purpose; see DEV_LOG_V043_GPU_PRESENT.
    if(dc.gpu && helm.w>0 && (window->helm_px.empty() || window->helm_px_w!=helm.w || window->helm_px_h!=helm.h)){
        window->helm_px.assign(static_cast<size_t>(helm.w)*helm.h,0);window->helm_px_w=helm.w;window->helm_px_h=helm.h;
        viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){
            if(!helm.contains(r.x,r.y))return;
            const int x0=r.x-helm.x,y0=r.y-helm.y,x1=std::min(x0+r.w,helm.w),y1=std::min(y0+r.h,helm.h);
            for(int y=y0;y<y1;++y)std::fill(window->helm_px.begin()+static_cast<size_t>(y)*helm.w+x0,
                                             window->helm_px.begin()+static_cast<size_t>(y)*helm.w+x1,rgb&0xffffffu);});
    }
    auto draw_helm=[&](){
        if(helm.w<=0)return;
        if(!dc.gpu && dc.light!=viewer_clan_page::light_full){ // the cached plate has the full colours
            viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){if(helm.contains(r.x,r.y))fill(dc,r,RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255));});
            return;
        }
        if(!dc.gpu){if(window->helm_dc)BitBlt(dc,helm.x,helm.y,helm.w,helm.h,window->helm_dc,0,0,SRCCOPY);return;}
        stretch_crisp(dc,helm.x,helm.y,helm.w,helm.h,window->helm_px.data(),helm.w,0,0,helm.w,helm.h);
    };
    if(helm.w>0 && !dc.gpu && (!window->helm_dc || window->helm_w!=helm.w || window->helm_h!=helm.h)){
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
    // From here to the Judge card: what the DS shows on its upper screen fades with that screen (viewer_clan_page::panel_fade).
    const viewer_clan_page::PanelFade fade=viewer_clan_page::panel_fade(window->upper_light,window->picture_light,window->hud.own_opacity());
    dc.light=fade.light;
    const bool helm_ready=dc.gpu?helm.w>0:window->helm_dc!=nullptr;
    viewer_hud::each_fill(hud,[&](const viewer_layout::Rect& r,uint32_t rgb){
        if(!(helm_ready && helm.contains(r.x,r.y)))fill(dc,r,RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255));});
    draw_helm();
    if(hud.queue)draw_queue(window,dc,hud);
    if(hud.queue && window->names.visible() && !window->make_way.is_gone(viewer_make_way::unit_label)){
        const viewer_layout::Rect box=viewer_layout::fit_aspect(0,0,area.right,area.bottom,16,9);
        const uint32_t* px=window->names.draw(((hud.browse_cx>=0?hud.browse_cx:hud.marker_cx)-box.x)*viewer_roster::grid_w/std::max(1,box.w)).px.data();
        draw_keyed(window,dc,area,px,viewer_roster::grid_w,viewer_roster::grid_h,viewer_names::label_part,viewer_roster::clear);
    }
    // v0.4 (owner: "very ugly"): a refused click (outside the game's touch screen in a 16:9 battle)
    // draws nothing; it is ignored, and the pointer there is the system's no-entry cursor (WM_SETCURSOR).
    if(hud.law_tab.w>0 && window->law.ok && window->law_assets.font.ok() && window->law_slide==0){
        // v0.4.3 gap 6 (owner choice B): the objective and law as a narrow tab beside the game's
        // "Select a clan privilege." list (battle phase from game memory), at 85 % of the field's scale.
        static_assert(viewer_law::tab_w==viewer_hud::law_tab_w,"law tab width");
        const int tw=viewer_law::tab_w,th=viewer_law::tab_height(window->law,window->law_assets);
        const viewer_layout::Rect& to=hud.law_tab;
        const int dh=to.w*th/tw;
        window->law_card_px.assign(static_cast<size_t>(tw)*th,0);
        viewer_law::render_tab(window->law,window->law_assets,window->law_card_px.data(),tw,th);
        for(int r=0;r<th;){
            // Rows with the same drawn span go in one copy; the cleared corners show the field.
            auto span=[&](int row,int& a,int& b){a=0;b=tw;const uint32_t* q=window->law_card_px.data()+static_cast<size_t>(row)*tw;
                while(a<tw && q[a]==viewer_law::card_clear)++a;while(b>a && q[b-1]==viewer_law::card_clear)--b;};
            int a0,b0;span(r,a0,b0);int r1=r+1;
            for(int a1,b1;r1<th;++r1){span(r1,a1,b1);if(a1!=a0 || b1!=b0)break;}
            const int dy0=to.y+r*dh/th,dy1=to.y+r1*dh/th;
            if(b0>a0 && dy1>dy0){
                const int w=b0-a0,n=r1-r;
                window->law_span_px.resize(static_cast<size_t>(w)*n);
                for(int j=0;j<n;++j)std::memcpy(window->law_span_px.data()+static_cast<size_t>(j)*w,
                                                window->law_card_px.data()+static_cast<size_t>(r+j)*tw+a0,static_cast<size_t>(w)*4);
                stretch_crisp(dc,to.x+a0*to.w/tw,dy0,b0*to.w/tw-a0*to.w/tw,dy1-dy0,window->law_span_px.data(),w,0,0,w,n);
            }
            r=r1;
        }
    }
    const bool broken_law=window->law_cards.shown;
    const bool law_card=(broken_law?!window->law_line.text.empty():window->law.ok) && window->law_assets.font.ok() && hud.law_home.w>0;
    const auto draw_law_card=[&](){
        if(!law_card || window->law_slide<=0)return;
        // v0.4 (owner: option 2, "slide from top as a card"): the Judge card at the battlefield's own
        // scale, sliding down from the battlefield's top edge into place under the Judge button (and
        // back up when closed), eased like the game's menus; the rounded corners show the field.
        const int cw=hud.law_w,ch=hud.law_h;
        window->law_card_px.assign(static_cast<size_t>(cw)*ch,0);
        if(broken_law)viewer_broken::render(window->law_cards.page,window->law_line.text.c_str(),window->law_assets.font,window->law_card_px.data(),cw,ch);
        else viewer_law::render_card(window->law,window->law_assets,window->law_card_px.data(),cw,ch);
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
                stretch_crisp(dc,home.x+a0*home.w/cw,sy,(b0-a0)*home.w/cw,dy1-sy,window->law_span_px.data(),w,0,0,w,n);
            }
            r=r1;
        }
        // The Judge button stays on top: the card slides out from behind it.
        draw_helm();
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
        draw_keyed(window,dc,area,px,viewer_roster::grid_w,viewer_roster::grid_h,viewer_roster::card_part,viewer_roster::clear);
        draw_keyed(window,dc,area,px,viewer_roster::grid_w,viewer_roster::grid_h,viewer_roster::box_part,viewer_roster::clear);
    }
    if(fade.opacity==255){dc.light=fade.light;draw_law_card();}
    dc.light=viewer_clan_page::light_full;
    window->make_way.fade(hud, [&](const viewer_layout::Rect& place, int opacity) {
        draw_inside(dc, place, [&] {
            dc.opacity = opacity;
            draw_field();
            dc.opacity = 255;
        });
    });
    // Battle Unit Info only. Every other page is a card of its own.
    if(merchant_layout(window) && hud_mode(window) && viewer_card_owner::legacy_geometry(show)){
        const viewer_shop::Layout L=viewer_shop::layout(area.right,area.bottom);
        const bool battle_page=L.ok() && hud.cover.w>0 && window->fitting.active;
        if(battle_page && window->bpage.redraw){
            // Battle Unit Info: the wide panel (the page's own blocks), remembered so it can slide out.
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
                stretch_crisp(dc,dx0,dy0,dx1-dx0,dy1-dy0,window->law_span_px.data(),w,0,0,w,n);
            }
            row=row1;
        }
    }
    // v0.4.3 (decision 3): no info pop-up is drawn here: with I / R3 on, widescreen shows the classic view (above).
    if (pub_view(window)) {
        const auto* with_messages = window->messages.picture();
        draw_overlay(dc, area, with_messages ? *with_messages : window->pub_cards.canvas, viewer_pub_cards::clear);
    }
    if(bazaar_sliding(window))draw_overlay(dc,area,window->bazaar_cards.overlay,viewer_bazaar::State::clear);
    if(new_item_view(window))draw_overlay(dc,area,window->new_item.overlay,viewer_new_item::clear);
    if(system_panel(window) && (window->system_page==DevWindow::SystemPage::menu ||
                               window->system_page==DevWindow::SystemPage::overlay) && !window->system_transition.main_shown)
        draw_system_popup(window,dc,area);
    draw_clan_layer(window,dc,area);
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
    // Brief startup hint over the play view (owner request): how to see the
    // info screen. Shown for a few seconds after the window opens.
    // Both original screens can be deliberately black between scenes. Keep
    // the game's fade clean without hiding hints on an ordinary dark picture.
    const bool show_hints=!viewer_fitting_cards::screen_black(upper) || !viewer_fitting_cards::screen_black(lower);
    if(show_hints && std::chrono::steady_clock::now()<window->hint_until && plan.main.w>0){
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
        draw_text(dc,{bx,by,bw,bh},RGB(20,24,36),hint,box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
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
    // A temporary 4:3 frame in Widescreen is still part of the same presentation.
    // Don't flash the old top-screen help in the margins during a fade or warning.
    // The startup hint and the classic-view control are independent of this text.
    if(show_hints && !window->wide_mode && margin>=text_size*6){
        const wchar_t* text=viewer_hud::context_hint(window->hud);
        RECT help{text_size/2,plan.main.y,margin-text_size/2,area.bottom-text_size/2};
        RECT measure=help;DrawTextW(dc,text,-1,&measure,DT_WORDBREAK|DT_CALCRECT);
        help.top=std::max(help.top,help.bottom-(measure.bottom-measure.top));
        SetTextColor(dc,RGB(185,185,185));
        // Over the black margin.
        draw_text(dc,{help.left,help.top,help.right-help.left,help.bottom-help.top},RGB(0,0,0),text,help,DT_WORDBREAK);
    }
    if(previous_font)SelectObject(dc,previous_font);
    if(text_font)DeleteObject(text_font);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
    draw_notice(window,dc,plan.main.x,plan.main.y,plan.main.w,plan.main.h);
    draw_quit_hold(window,dc,plan.main.x,plan.main.y,plan.main.w,plan.main.h);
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
        const viewer_layout::Rect box=layout_box(window,area);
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
    ok=ok && gpu.present();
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
        const viewer_layout::Rect box=layout_box(window,area);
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
    BitBlt(visible,0,0,area.right,area.bottom,dc,0,0,SRCCOPY);
    split_add(&PresentSplit::blit,blitting);
    window->captures.after_present(window->frames,dc,visible,window->backing_bitmap,window->original_bitmap,area.right,area.bottom);
    count_paint(window,measured);
    return true;
}
static uint32_t key_button(const DevWindow* window,WPARAM key){return key<256?window->keys[key]:0u;}
// Keyboard and gamepads merge into one held mask. A newly pressed button is
// latched for three frames so a short tap is never missed by the guest.
static void toggle_law(DevWindow* window){
    window->law_open=!window->law_open;window->hud.law_auto=0;window->law_cards.popup.left=0;
    InvalidateRect(window->handle,nullptr,FALSE);
}
// The open clan page is in the picture on screen (window->clan_layer): not in the two-screen view, not where nothing drew it.
static bool clan_page_blocks(const DevWindow* window){
    return window->clan_layer && window->clan_page.blocks() && window->wide_mode && hud_mode(window) && !window->layout.info && !classic_view(window);
}
static void cancel_pointer(DevWindow* window);
// J / L3: the law card in a battle, the clan page on the area map, nothing elsewhere.
static void card_key(DevWindow* window){
    if(!hud_mode(window))return;
    switch(viewer_clan_page::key_target(window->hud.page==viewer_hud::Page::battle,window->clan_layer && window->clan_page.visible())){
        case viewer_clan_page::Key::law:toggle_law(window);break;
        case viewer_clan_page::Key::clan:if(window->clan_page.toggle() && window->clan_page.open)cancel_pointer(window);break;
        case viewer_clan_page::Key::none:break;
    }
}
static void cancel_pointer(DevWindow* window){
    window->touch.cancel();
    if(GetCapture()==window->handle)ReleaseCapture();
}
static void toggle_info(DevWindow* window){
    if(bidding_view(window))cancel_pointer(window);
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
static void latch_game_buttons(DevWindow* window,uint32_t mask){
    for(unsigned bit=0;bit<12;++bit)if(mask&(1u<<bit))window->latch_until[bit]=window->frames+3;
}
static void update_buttons(DevWindow* window){
    uint32_t held=window->pad_buttons;for(unsigned code=0;code<256;++code)if(window->down[code])held|=key_button(window,code);
    uint32_t pressed=held&~window->held,released=window->held&~held;window->held=held;
    // Host-only R2 hold: the same fast-forward as holding Tab.
    if(pressed&viewer_pad::VIEWER_HOST_FAST){window->audio.suspend();window->pacing.press();}
    if(released&viewer_pad::VIEWER_HOST_FAST)window->pacing.release();
    // Host-only pad button (R3). It never reaches the game: see dev_window_poll.
    if((pressed&viewer_pad::VIEWER_HOST_INFO) && single_screen(window))toggle_info(window);
    if(pressed&viewer_pad::VIEWER_HOST_LAW)card_key(window);
    const uint32_t game_buttons=pressed&viewer_pad::DS_BUTTON_MASK;
    if(game_buttons)window->law_cards.popup.player_input=true;
    latch_game_buttons(window,game_buttons);
}
static void record_key(DevWindow* window,WPARAM key,bool down){
    if(key>=256)return;
    if(down && !window->down[key])window->last_input_pad=false;
    window->down[key]=down;update_buttons(window);
}
static bool viewer_focused(const DevWindow* window){
    return GetFocus()==window->handle && !IsIconic(window->handle);
}
static void poll_gamepads(DevWindow* window){
    const uint32_t pad=window->pads.poll(viewer_focused(window));
    if(pad&~window->pad_buttons)window->last_input_pad=true;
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
    cancel_pointer(window);
    window->pacing.release();
    window->quit_hold.release();
    window->held=0;window->pad_buttons=0;for(auto& down:window->down)down=false;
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
    AppendMenuW(view,MF_STRING,MENU_INFO,L"Show &DS screens\tI");
    AppendMenuW(view,MF_STRING,MENU_LAW,L"&Objective panel / Clan page\tJ");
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
    const auto card=!hud_mode(window)?viewer_clan_page::Key::none:
        viewer_clan_page::key_target(window->hud.page==viewer_hud::Page::battle,window->clan_layer && window->clan_page.visible());
    enable(MENU_LAW,hud_mode(window));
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
    text+=L"\nHold Esc: quit    Hold Tab or R2: fast-forward    F11: full screen\n"
          L"I / R3: DS screens    J / L3: objective panel, clan page    Mouse: touch screen\n\n"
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
            if(message==WM_LBUTTONDOWN)window->law_cards.popup.player_input=true;
            RECT area{};GetClientRect(handle,&area);
            int mouse_x=static_cast<short>(LOWORD(value)),mouse_y=static_cast<short>(HIWORD(value));
            POINT point=display_point(area,viewer_place::stacked_band(window->dpi),mouse_x,mouse_y);
            if(classic_view(window)){
                // Classic view: the right-hand (lower) screen is the stylus, as on the DS.
                const auto bottom=classic_touch_rect(window,area);
                point=bottom.contains(mouse_x,mouse_y) && !is_page_held(window)?
                    POINT{static_cast<LONG>((mouse_x-bottom.x)*256/std::max(1,bottom.w)),
                          static_cast<LONG>(192+(mouse_y-bottom.y)*192/std::max(1,bottom.h))}:POINT{-1,-1};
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
            if(single_screen(window)){ // v0.4.1: the layouts live in the 16:9 box
                const viewer_layout::Rect box=layout_box(window,area);
                mouse_x-=box.x;mouse_y-=box.y;area=RECT{0,0,box.w,box.h};
            }
            const bool card=system_panel(window) || bidding_view(window) || menu_view(window).hits;
            if(message==WM_LBUTTONDOWN && window->clan_layer){ // the clan button and its page: the top layer, never a stylus tap
                const auto hit=window->clan_page.hit(area.right,area.bottom,mouse_x,mouse_y);
                if(hit==viewer_clan_page::Hit::toggle && window->clan_page.toggle() && window->clan_page.open)cancel_pointer(window);
                if(hit!=viewer_clan_page::Hit::none)return 0;
            }
            if(message==WM_LBUTTONDOWN){
                if(const uint32_t button=menu_button_at(window,area,mouse_x,mouse_y)){
                    if(window->auction_trace && bidding_view(window))
                        std::fprintf(stderr,"DEV_AUCTION_CLICK frame=%llu mask=%u\n",static_cast<unsigned long long>(window->frames),static_cast<unsigned>(button));
                    latch_game_buttons(window,button);
                    return 0;
                }
            }
            if(message==WM_LBUTTONDOWN && !card && hud_mode(window) && hud_plan(window,area).helm.contains(mouse_x,mouse_y)){
                toggle_law(window);return 0; // the helm plate is a HUD button, not a stylus tap
            }
            if(single_screen(window)){
                const viewer_layout::Point mapped=single_touch(window,area,mouse_x,mouse_y);
                point={mapped.x,mapped.y};
            }
            if(message==WM_LBUTTONDOWN && single_screen(window)){
                const bool refused=card?point.x<0:hud_mode(window) && viewer_hud::refused_point(hud_plan(window,area),mouse_x,mouse_y,&window->ui);
                // v0.4: an edge tap moves the game's cursor (and camera) there; a second one right after
                // could confirm that edge tile instead of the tile under the pointer, so it is ignored.
                const bool edge=!card && !refused && hud_mode(window) && viewer_hud::edge_point(hud_plan(window,area),mouse_x,mouse_y,&window->ui);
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
                if(classic_view(window)){
                    const auto bottom=classic_touch_rect(window,area);
                    if(!bottom.contains(at.x,at.y) || is_page_held(window)){SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32648)));return TRUE;}
                    break;
                }
                {const viewer_layout::Rect box=layout_box(window,area);at.x-=box.x;at.y-=box.y;area=RECT{0,0,box.w,box.h};}
                if(window->clan_layer && window->clan_page.hit(area.right,area.bottom,at.x,at.y)!=viewer_clan_page::Hit::none)break;
                if(menu_button_at(window,area,at.x,at.y))break;
                if((system_panel(window) || bidding_view(window) || menu_view(window).hits)?single_touch(window,area,at.x,at.y).x<0:
                   viewer_hud::refused_point(hud_plan(window,area),at.x,at.y,&window->ui)){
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
            if(single_screen(window) && key=='I'){
                if((value & (1L<<30))==0)toggle_info(window);
                return 0; // Held inspection keys must not fall through to mapped game buttons.
            }
            if(single_screen(window) && (value & (1L<<30))==0){
                if(key=='J'){card_key(window);return 0;}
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
                cancel_pointer(window);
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
     window->clan_menu_prototype=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_CLAN_MENU") && length==2 && value[0]=='1';
     window->auction_bidding_enabled=getenv_s(&length,value,sizeof(value),"IVALICE_DEV_AUCTION_BIDDING") || length!=2 || value[0]!='0';
     window->auction_trace=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_AUCTION_TRACE") && length==2 && value[0]=='1';
     window->shop_panel=!getenv_s(&length,value,sizeof(value),"IVALICE_DEV_SHOP_PANEL") && length==2 && value[0]=='1';}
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
        window->wide_mode=true; // parse: the single-screen layout is always the widescreen one
        window->hud.clan_side=window->wide_mode; // widescreen menus: the Clan Menu's clan page beside the play view
        if(window->wide_mode){ // Judge panel names: IVALICE_DEV_WIDE_ASSETS, else wide-assets.ivwa beside the game's folder
            char path[1024]{};size_t length=0;
            auto load_assets=[&](const char* file){
                if(!window->law_assets.load(file))return false;
                if(window->clan_menu_prototype){
                    const auto catalog=std::filesystem::u8path(file).parent_path()/"clan-quests.bin";
                    window->clan_catalog.load(catalog.string().c_str());
                }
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
// Every page of ours is shut and forgets its pictures, as if it had never been open.
static void forget_pages(DevWindow* window){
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
    window->last_single_box={};
    window->system_transition={};
    window->system_slots={};window->quick_save={};window->ledger_exit.reset();window->name_prompt.reset();
    window->system_page=DevWindow::SystemPage::none;
}
// The same after a soft reset, where the game too starts from nothing.
static void forget_restarted(DevWindow* window){
    forget_pages(window);
    window->shop.leave();window->fitting.leave();window->unit_view.reset();
    // The story turns both screens white too (128 and 176 pictures in one chapter). A battle and its law card end only
    // when the game has really left: by the black part of a reset its memory names no scene any more.
    if(window->guest_ram && viewer_page_memory::Mem{window->guest_ram}.u32(viewer_page_memory::scene_addr)!=0)return;
    window->hud.end_page();window->hud.law_auto=0;window->law_open=false;window->law_slide=0;
    window->place_card.reset();window->bpage={};
}
void dev_window_snapshot_loaded(DevWindow* window){
    window->pacing.snapshot_loaded();
    window->map_dial={};window->incoming_dial=0;window->restart={};
    forget_pages(window);window->law_cards.page.reset();window->law_cards.popup.reset(); // who is behind bars in that save is not new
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
static bool page_needs_ds_places(const DevWindow* window) {
    viewer_hud::PageState page;
    page.is_reserved = merchant_layout(window);
    const bool has_page = menu_view(window).canvas != nullptr && !window->shop_cards.is_room_only;
    page.is_on_screen = has_page || is_page_held(window);
    page.has_player_left = window->shop.player_left;
    return viewer_hud::page_needs_ds_places(page);
}
// Owner (2026-12-06): in battles the R3 / I classic view shows the TRUE DS lower screen. The
// widescreen HUD shift moves the game's edge cards outward by the side width, so the 256-wide
// lower buffer showed them cut at its edges ("3/5 Unit(s)", HP panels). While classic view is on
// the runtime leaves every card at its DS place (presentation only: the game never reads it).
// v0.4.3 gap 7: the same while the Clan Trials card shows the game's lower screen in its 4:3 frame
// (the B pill and the notice's PAGE strip stay at their DS places inside the frame), and while the Auction House card
// shows it in its arena.
int dev_window_wide_hud(const DevWindow* window){
    if(window && window->map_dial.returning && window->wide_mode && window->wide_w>256u)return 1;
    return window && !window->map_dial.pending && hud_mode(window) && !shows_both_screens(window) && !trials_view(window) && !house_view(window) &&
           !window->pub_cards.bare && viewer_hud::moves_edge_cards(window->hud,window->layout.info,static_cast<int>(window->wide_w),page_needs_ds_places(window) || new_item_page(window));
}
// v0.4.3 B + rework (owner, Dec 12): while a Unit Info card replaces the game's windows, the 16:9 picture is rendered
// without them; the guest's own render (and the DS screens the cards read) keeps them.
// While a card holds its parent page (the next one has not drawn yet) the rows stay without the windows, so the card that
// follows never starts with them (dev_unit_info_view.hpp).
int dev_window_presented_ui(const DevWindow* window){
    if(window && window->wide_mode && hud_mode(window) && !window->layout.info &&
       window->dispatch.wants_board)return 3;
    if(window && (bazaar_sliding(window) || new_item_page(window)))return 5; // dev_bare_scene_mode: the shop without the game's list and words
    if(window && window->pub_cards.bare && window->wide_w>256u)return 5; // the Pub without the game's quest list, notice and footers (dev_pub_cards.hpp)
    if(!window)return 0;
    const bool cards=window->wide_mode && hud_mode(window) && !window->layout.info && !shows_both_screens(window) && !trials_view(window) &&
           window->wide_w>256u;
    // Both DS screens are up inside these two. Our page follows them at once, so its rows are asked for all the time: a
    // request takes two pictures, and those would show the hall with no page at all.
    const bool has_page_afterwards = window->ability_cards.native_page ||
                                     viewer_selected_unit::is_inside_recruit({window->guest_ram});
    const int rows=viewer_unit_info::rows_wanted((window->wide_mode && hud_mode(window) && !window->layout.info && has_page_afterwards) ||
           (cards && (window->jobs_cards.visible || window->ability_cards.visible || window->party_equipment.visible ||
           window->selected_unit.visible || window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
           window->selected_unit.holding_parent || window->selected_unit.preparing || window->unit_view.bridge ||
           (window->item_cards.hold_previous_parent && window->unit_view.last_id>viewer_unit_info::plain_id))),
           cards && window->roster_items,window->plain_roster.visible,cards && window->roster_sliding);
    return scene_room::pack(rows,rows==1?window->selected_unit.room():scene_room::Room{});
}
int dev_window_full_pictures(const DevWindow* window){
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
// Which Unit Info picture the window wants this frame, and the presenter's choice for this frame's rows.
static void update_unit_view(DevWindow* window,const uint32_t* wide,uint64_t frame){
    int want=0;const std::vector<uint32_t>* card=nullptr;uint64_t id=0;bool between=false;
    if(window->wide_mode && hud_mode(window) && !window->layout.info && !classic_view(window) && !trials_view(window)){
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
    if(window->unit_view.use!=was || window->unit_view.game!=game)   // diagnostic: one line per change
        std::fprintf(stderr,"DEV_WINDOW_UNIT_VIEW use=%d game=%d want=%d rows=%d id=%llu lag=%d frame=%llu\n",window->unit_view.use?1:0,
                     window->unit_view.game?1:0,want,window->frame_presented,static_cast<unsigned long long>(id),window->unit_view.lag,
                     static_cast<unsigned long long>(frame));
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
// Called after the native merchant and unit trackers have observed this frame.
static void update_merchant_cards(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                                  const uint32_t* wide,uint64_t frame){
    const bool rewind=frame<window->frames;
    if(rewind){
        window->shop_cards.reset();window->fitting_cards.reset();window->jobs_cards.reset();
        window->party_equipment.reset();
        window->selected_unit.reset();
        window->ability_cards.reset();
        window->item_cards.reset();window->last_single_box={};
    }
    window->fitting_room_owner=false;
    const uint32_t* paper=window->system_paper.empty()?nullptr:window->system_paper.data();
    const int stride=static_cast<int>(window->wide_w);
    const bool fitting=viewer_fitting_cards::guest_owner(window->guest_ram,window->fitting_cards.visible,upper,lower);
    window->fitting_room_owner=fitting;
    window->fitting_cards.update(upper,lower,wide,stride,window->fitting,window->law_assets,
                                 window->icon_memory,fitting,window->guest_ram,paper);
    if(fitting){
        window->selected_unit.reset();
        window->party_equipment.reset();
        window->ability_cards.reset();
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
        window->party_equipment.reset();
        window->selected_unit.reset();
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
        window->selected_unit.reset();
        window->shop_cards.reset();window->item_cards.reset();
        return;
    }
    if(window->fitting.tracking)window->shop_cards.reset();
    else window->shop_cards.update(upper,lower,wide,stride,window->shop,window->law_assets,window->guest_ram);
    const bool roster=window->fitting.active && window->fitting.unit_menu && window->fitting.unit.ok &&
                      window->fitting.step==viewer_fitting_room::Step::choose_unit;
    window->item_cards.update(upper,lower,window->shop,&window->law_assets,paper,roster,window->guest_ram);
    const bool other=window->shop_cards.visible || window->item_cards.visible || window->item_cards.native_pair || window->item_cards.hold_previous_parent;
    if(other)window->selected_unit.reset();
    else
        window->selected_unit.update(upper,lower,wide,stride,window->fitting,window->law_assets,
                                     window->icon_memory,window->guest_ram);
    {   // Diagnostic: one line per change of why the Unit Menu / roster card is (not) shown.
        const auto& u=window->selected_unit;const auto& t=window->fitting;
        const int why=other?13:u.why;
        const int now=why*4+(u.visible?2:0)+(t.fade>=256?1:0);
        if(now!=window->logged_unit_card){
            window->logged_unit_card=now;
            std::fprintf(stderr,"DEV_WINDOW_UNIT_CARD why=%d visible=%d fade=%d active=%d unit_menu=%d step=%d frame=%llu\n",
                         why,u.visible?1:0,t.fade,t.active?1:0,t.unit_menu?1:0,int(t.step),
                         static_cast<unsigned long long>(frame));
        }
    }
}
// The Pub quest list and its notices (viewer_pub_cards): widescreen only, never while another
// card or the classic view owns the screen.
// v0.4.3 gap 7: Pub > Clan Trials (dev_pub_trials.hpp). Game memory decides the page (no pixel
// matching, no frame counts); the card replaces the widened room while it is up and the Pub's
// quest-list card (viewer_pub_cards) stands aside. Widescreen only, never in the classic view.
static void update_trials_card(DevWindow* window,uint64_t frame){
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=upper+256*192;
    const bool other=window->dispatch.visible || window->dispatch.native_pair || window->bazaar_cards.visible ||
                     window->hud.clan_open || window->shop_cards.visible || window->item_cards.visible ||
                     window->fitting_cards.visible || window->jobs_cards.visible || window->ability_cards.visible ||
                     window->ability_cards.holding_parent || window->selected_unit.visible || window->selected_unit.holding_parent ||
                     window->party_equipment.visible || window->party_equipment.holding_parent ||
                     clan_prototype(window) || system_panel(window) || bidding_view(window);
    const bool usable=window->wide_mode && hud_mode(window) && !window->layout.info && !other && frame>=window->frames;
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
// v0.4.3 (owner, Dec 12: "You redesign it"): the Auction House card (dev_auction_house.hpp) while the window's page is the
// Auction House (game memory: the Auction Menu, its Records page, or the Areas map it opened; viewer_auction_house::shows
// keeps it through the page fades). The lot preview and the
// bidding keep their own card (bidding_view comes first); widescreen only, never in the classic view.
static void update_house_card(DevWindow* window,uint64_t frame){
    const uint32_t* upper=window->pixels.data();
    const uint32_t* lower=upper+256*192;
    const bool other=window->dispatch.visible || window->dispatch.native_pair || window->bazaar_cards.visible ||
                     window->hud.clan_open || window->shop_cards.visible || window->item_cards.visible ||
                     window->fitting_cards.visible || window->jobs_cards.visible || window->ability_cards.visible ||
                     window->ability_cards.holding_parent || window->selected_unit.visible || window->selected_unit.holding_parent ||
                     window->party_equipment.visible || window->party_equipment.holding_parent ||
                     clan_prototype(window) || system_panel(window) || bidding_view(window) || window->trials_visible;
    if(window->wide_mode && hud_mode(window) && !window->layout.info && !other && frame>=window->frames &&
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
static void update_pub_card(DevWindow* window,uint64_t frame){
    const uint32_t* lower=window->pixels.data()+256*192;
    const bool other=window->dispatch.visible || window->dispatch.native_pair || window->hud.clan_open || window->shop_cards.visible || window->item_cards.visible ||
                     window->fitting_cards.visible || window->jobs_cards.visible || window->ability_cards.visible ||
                     window->ability_cards.holding_parent || window->selected_unit.visible || window->selected_unit.holding_parent ||
                     window->party_equipment.visible || window->party_equipment.holding_parent ||
                     clan_prototype(window) || system_panel(window) || bidding_view(window);
    // In the two-screen view (I) the card is not shown, but it follows on, so the 16:9 picture is right at once on the way back.
    if(!window->wide_mode || !hud_mode(window) || other || frame<window->frames || window->trials_visible)
        window->pub_cards.reset();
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
static bool clan_page_allowed(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && !window->layout.info && !system_panel(window) && !bidding_view(window) &&
           !pub_view(window) && !menu_view(window).hits && !menu_view(window).canvas && !holding_menu_parent(window);
}
// On the other pages with the clan sheet it lies over the page's own card.
static bool clan_layer_allowed(const DevWindow* window){
    return window->wide_mode && hud_mode(window) && !classic_view(window) && !bidding_view(window);
}
static void update_clan_page(DevWindow* window,uint64_t frame){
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
// Advance menu presentation once per game frame, independently of Windows repaint events.
static bool update_bidding_card(DevWindow* window,const uint32_t* upper,const uint32_t* lower,uint64_t frame){
    using Page=viewer_auction_bidding::Presentation;
    if(frame<window->frames || !window->wide_mode || !hud_mode(window) || !window->auction_bidding_enabled){
        if(window->bidding_page==Page::modal)cancel_pointer(window);
        window->bidding_state={};
        window->bidding_page=Page::native;
        window->bidding_has_picture=false;
    }
    if(!window->wide_mode || !hud_mode(window) || !window->auction_bidding_enabled)return false;
    const auto previous=window->bidding_page;
    const bool was_ready=window->bidding_state.input_ready;
    const int previous_upper=window->bidding_state.upper_light,previous_lower=window->bidding_state.lower_light;
    window->bidding_page=window->bidding_state.update(upper,lower,window->guest_ram);
    // v0.4.3 gap 8: the lot preview, from game memory (dev_auction_preview.hpp).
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
    if(window->auction_trace && (previous!=window->bidding_page || (window->bidding_page!=Page::native &&
       (was_ready!=state.input_ready || previous_upper!=state.upper_light || previous_lower!=state.lower_light)))){
        const char* page=window->bidding_page==Page::native?"native":window->bidding_page==Page::modal?"modal":
                         window->bidding_page==Page::closing_modal?"closing-modal":window->bidding_page==Page::live?"live":
                         window->bidding_page==Page::hold?"hold":window->bidding_page==Page::preview?"preview":
                         window->bidding_page==Page::watch?"watch":window->bidding_page==Page::both?"both":"black";
        std::fprintf(stderr,"DEV_AUCTION_VIEW frame=%llu page=%s input=%u upper=%d lower=%d\n",
                     static_cast<unsigned long long>(frame),page,static_cast<unsigned>(state.input_ready),state.upper_light,state.lower_light);
    }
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
            window->bidding_current=true;
            window->bidding_has_picture=true;
            break;
        case Page::preview:
            window->bidding_card.draw_preview(lower,upper,preview_light,positions(),window->last_input_pad);
            window->bidding_current=true;
            window->bidding_has_picture=true;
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
                window->bidding_current=true;
                window->bidding_has_picture=true;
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
static void update_menu_cards(DevWindow* window,bool wide,uint64_t frame){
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
    // Shared DS artwork must never claim another menu during a real fitting visit.
    if(window->fitting_cards.visible || unit_card || bidding)return;
    if(!window->hud.clan_open){
        if(!window->clan_paper.empty()){
            window->system_paper.swap(window->clan_paper);
            window->clan_paper.clear();
        }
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
            viewer_system_slots::compose(window->system_slots,upper,lower,canvas,paper,data,hits,
                                         wide?window->wide.data():nullptr,window->wide_w);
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
// v0.4.3 (dev_window_card_owner.hpp): once per game frame, after every card has updated. Keeps the
// picture of the Shop / Fitting Room card shown this frame, drops it when guest memory says that
// visit closed, and logs each change of what the window presents (DEV_WINDOW_SHOW, diagnostic).
static void update_card_hold(DevWindow* window,uint64_t frame){
    using namespace viewer_card_owner;
    if(frame<window->frames){window->held_card.clear();window->held_family=Family::none;}
    const Frame f=merchant_frame(window);
    const Family next=next_held(f,window->held_family);
    if(f.card && next!=Family::none){
        const MenuView live=live_menu_view(window);
        if(live.canvas)window->held_card=*live.canvas;
    }
    if(next==Family::none)window->held_card.clear();
    window->held_family=window->held_card.empty()?Family::none:next;
    if(!window->wide_mode)return;
    const Show show=decide(f,window->held_family);
    window->hud.card_frame(show==Show::card || show==Show::held); // memory pages: a dropped card ends its page now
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
// What this picture is drawn from, in the order compose_single asks, and one line for each wrong moment (dev_last_step.hpp).
static viewer_last_step::View shown_view(const DevWindow* window){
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
static MenuView page_under_messages(const DevWindow* window) {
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
static void update_messages(DevWindow* window, uint64_t frame) {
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
static void watch_last_step(DevWindow* window,uint64_t frame){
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
    const int n=window->last_step.see(frame,shown_view(window),page_keeps_picture(window) && window->last_single_box.w>0,window->last_screens.blank,found);
    for(int i=0;i<n;++i)viewer_last_step::print(stderr,found[i],frame,window->last_screens.changed);

    const viewer_last_step::View view = shown_view(window);
    const bool has_last_picture = window->last_single_box.w > 0;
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
static void observe_frame(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame){
    std::memcpy(window->pixels.data(),upper,256u*192u*sizeof(uint32_t));
    std::memcpy(window->pixels.data()+256u*192u,lower,256u*192u*sizeof(uint32_t));
    window->restart.update(upper,lower);
    if(window->wide_mode && window->title_crest.loaded()){ // title crest on/off, one line per change (diagnostic)
        const int shown=window->title_crest.present(upper,lower)?window->title_crest.fade:0;
        if((shown>0)!=(window->crest_logged>0))std::fprintf(stderr,"DEV_TITLE_CREST shown=%d fade=%d frame=%llu\n",shown>0?1:0,shown,static_cast<unsigned long long>(frame));
        window->crest_logged=shown;
    }
    // Widescreen prototype: only the battle HUD layout presents the wide frame.
    const bool wide=hud_mode(window) && lower_wide && lower_width>256u && lower_width<=448u;
    window->wide_w=wide?lower_width:256u;
    if(wide)std::memcpy(window->wide.data(),lower_wide,static_cast<size_t>(lower_width)*192u*sizeof(uint32_t));
    window->fine_w=0;
    if(window->scaled_source){
        unsigned width=0,height=0;
        const uint32_t* fine=window->scaled_source(wide?lower_wide:lower,window->wide_w,&width,&height);
        const unsigned scale=height/192u;
        if(fine && scale>=2u && scale<=4u && height==192u*scale && width==window->wide_w*scale){
            // WM_PAINT can be called between game frames (resize, exposure or a modal menu).
            window->fine_pixels.assign(fine,fine+static_cast<size_t>(width)*height);
            window->fine_w=width;window->fine_h=height;
        }
    }
    // Moved HUD pieces (runtime): click mapping, and the formation badge is
    // looked for at its moved place (the wide frame's left edge).
    window->law_assets.follow({window->guest_ram}); // before any page of ours draws its fixed words
    viewer_hud::set_groups(window->ui,ui_groups,ui_count,wide?static_cast<int>(lower_width):256);
    if(window->wide_mode && hud_mode(window) && !window->layout.info)
        window->dispatch.update(upper,lower,window->guest_ram,&window->law_assets.jobs_portraits);
    else window->dispatch.reset();
    window->fitting_room_owner=false; // read again by update_merchant_cards (guest memory)
    window->has_doubt = window->doubts.has(frame);
    {const bool drop=window->card_drops.has(frame); // QA only (IVALICE_DEV_CARD_DROP)
     if(drop!=window->card_drop_now)
        std::fprintf(stderr,"DEV_WINDOW_CARD_DROP %s frame=%llu\n",drop?"on":"off",static_cast<unsigned long long>(frame));
     window->card_drop_now=drop;}
    if(window->shop_panel && hud_mode(window)){
        window->shop.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,window->wide_mode,
                            viewer_unit_pages::items(viewer_shop::Ram{window->guest_ram}).list);
        if(window->shop.active && window->shop.item.ok && !window->icon_memory.known(window->shop.item.id) &&
           window->icon_memory.learn(window->pixels.data()+256u*192u,window->law_assets.icons,window->shop.item.id))
            std::fprintf(stderr,"DEV_WINDOW_ICON item=%d palette=%d frame=%llu\n",window->shop.item.id,
                         window->icon_memory.get(window->shop.item.id),static_cast<unsigned long long>(frame));
        if(window->shop.active!=window->shop_logged){ // one line per Buy visit (diagnostic)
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
        if(fit!=window->fitting_logged){ // one line per fitting-room step change (diagnostic)
            window->fitting_logged=fit;
            std::fprintf(stderr,"DEV_WINDOW_FITTING active=%d step=%d unit=%d names=%d frame=%llu\n",fit>=0?1:0,fit,
                         window->fitting.unit.ok?window->fitting.unit.name_id:0,window->fitting.unit_names?1:0,static_cast<unsigned long long>(frame));
        }
    }
    // v0.4.3: the battle's phase from game memory decides when the Judge card shows by itself.
    const uint32_t phase_word=window->guest_ram?viewer_shop::Ram{window->guest_ram}.u32(viewer_hud::battle_phase_addr):0u;
    window->hud.phase=window->guest_ram?viewer_hud::battle_phase(phase_word):viewer_hud::BattlePhase{};
    window->hud.phase_memory=window->guest_ram!=nullptr;
    {   // v0.4.3 memory pages: the page (battle / Unit Info / Clan / Bazaar / Auction House) from game memory, not colours.
        const viewer_page_memory::Reading page=window->pages.read(window->guest_ram);
        if(window->wide_mode && hud_mode(window)){
            window->bazaar_cards.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,&window->law_assets);
            window->new_item.update(window->pixels.data(),window->pixels.data()+256u*192u,window->guest_ram,window->fitting,&window->law_assets);
        }else{window->bazaar_cards.reset();window->new_item.reset();}
        window->hud.memory={page.known,page.page,page.privilege_menu,page.known && (page.scene>>24)!=0x01u};
        static int page_logged=-1;const int state=page.known?static_cast<int>(page.page):-1;
        if(state!=page_logged){page_logged=state; // diagnostic: one line whenever the memory page changes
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
    if((window->hud.law_auto>0)!=law_auto_before) // diagnostic: one line when the Judge card opens or closes by itself
        std::fprintf(stderr,"DEV_WINDOW_LAW_AUTO open=%d word=%08x frame=%llu\n",window->hud.law_auto>0?1:0,
                     static_cast<unsigned>(phase_word),static_cast<unsigned long long>(frame));
    if(window->hud.battle_began)window->law_open=false; // each battle starts with the card closed (it opens by itself at COMMENCE)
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
                std::fprintf(stderr,"DEV_MENU_SPRITE_FIRST frame=%llu slot=%d pose=%d\n",
                             static_cast<unsigned long long>(frame),i,match.frame);
                window->menu_seen=true;
            }
        }
    }
    {   // v0.4 Judge card: one slide step per game frame toward open or away (never moves the battlefield).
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
        // v0.4 battle Unit Info panel: slides in from the left (and back out); the field stays put.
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
    RECT client{};
    GetClientRect(window->handle, &client);
    const viewer_hud::Plan whole_plan = whole_hud_plan(window, client);
    window->law_place.step(window->law_slide, whole_plan.law_drop);
    window->make_way.step(viewer_make_way::places_of_ours(whole_plan),
                          viewer_make_way::find_windows({window->guest_ram}, window->ui, whole_plan));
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
        if(window->law.ok!=window->law_logged){ // one line when the panel's content becomes readable (diagnostic)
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
int dev_window_present_wide(DevWindow* window,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame){
    if(!window || !upper || !lower)return 0;
    uint64_t measured=dev_perf_clock();pump(window);check_quit_hold(window);
    if(window->closing){dev_perf_add(DEV_PERF_WINDOW,measured);return 0;}
    if(window->map_dial.present(window->incoming_dial,window->layout.info))
        observe_frame(window,upper,lower,lower_wide,lower_width,ui_groups,ui_count,frame);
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
    // Fast-forward: draw about 60 pictures a second instead of every frame, so a screen that
    // waits for its refresh cannot hold the game at normal speed. QA capture frames always draw.
    const bool draw=window->fast_paint.due(window->pacing.mode==ViewerPacing::Mode::fast_forward,std::chrono::steady_clock::now()) ||
                    window->captures.wants(frame);
    if(window->present_on_time){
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
    save_placement(window);
    window->gpu.reset();if(window->gpu_dc){DeleteDC(window->gpu_dc);window->gpu_dc=nullptr;}
    if(IsWindow(window->handle))DestroyWindow(window->handle);release_backing(window);delete window;
}
