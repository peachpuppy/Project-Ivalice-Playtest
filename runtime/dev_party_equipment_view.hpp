#pragma once
#include "dev_card_numbers.hpp"
#include "dev_equipment_info.hpp"
#include "dev_equipment_under_help.hpp"
#include "dev_message_windows.hpp"
#include "dev_optimize_resume.hpp"

namespace viewer_party_equipment {

// The game retains its slot and inventory controls after Back. Keep a picture
// only during a slide identified by the reader, and never keep its touch map.
struct View {
    viewer_shop_cards::Canvas canvas, next, held;
    viewer_clan::Layout hits;
    bool visible=false, holding_parent=false, native_pair=false;
    viewer_message_layer::ShownByPage messages;
    uint32_t unit_record=0;
    // The settled card kept under the Optimize question and just after it.
    bool question_held=false;
    bool restored_question = false;
    bool restored_inventory = false;
    optimize_resume::Identity slot_owner{};
    int since_question=0;
    static constexpr int max_after_question=12;
    // Frames of the rebuild after Back from the inventory (32 on the main PC); never hold longer.
    int rebuilding=0;
    static constexpr int max_rebuild=45;
    // L/R to another unit: the previous unit's card stays (no touch targets) until the new one
    // draws (main PC, weapon route 2921-2927: 4 unfocused frames, then 3 the card cannot draw yet).
    int since_switch=-1;
    static constexpr int max_switch=10;
    int untracked=0;
    // Pictures in a row on which the page is up but not understood. One is normal: the slots are in the game's list a
    // picture before they have rows (3808 on a first visit, 4072 after Set Abilities), and it flashed both DS screens.
    int unknown=0;
    static constexpr int max_unknown=4;
    // Back to the Unit Menu: hold this card (no touch targets) until the Unit Menu card can draw;
    // the window hands over as soon as it does (main PC: 16 frames), never longer than max_leaving.
    bool leaving=false;
    int leaving_frames=0;
    static constexpr int max_leaving=30;
    // Help (Y) hides the first two slots on the DS; they come from the same picture without the box.
    PageUnderHelp under_help;
    int logged_different_pixels=0;
    int under_help_wait=0; // pictures in a row without the page under the box; no longer than max_switch
    bool is_help_up=false; // open, or on its way in or out
    bool drawn_slot_help=false;
    bool wants_page_under_help(const viewer_shop::Ram& ram)const{return is_help_up && has_screen(ram);}
    // What the reader saw this frame (diagnostic log in the window).
    Page seen=Page::none;Question seen_question=Question::none;
    // The slots card without Help (of the slot Help is on), and the height of the last Help box: Help
    // opens and closes over it.
    viewer_shop_cards::Canvas plain;
    int help_h=help_least;
    // The question stands on the slots card and moves at the game's own size, so the presenter must not
    // dissolve between the two: its eight pictures ran beside the game's six, and on the way out the
    // dimming ended in one (2971-2979, 3088).
    // The jobs L brings are another picture on the same page: they dissolve in and out as a page does.
    // The number belongs to the card in `canvas`, not to the page the game has begun to open: that one waits some ten
    // pictures for its list, with the old card still here. Taken from the page, the dissolve ran from the old card to
    // itself and the new one then stood there in one picture (slots to inventory, 3984 and 4248).
    enum Layout : uint64_t {no_card=viewer_card_number::none,jobs_card=viewer_card_number::gear_jobs,
        inventory_card=viewer_card_number::gear_items,slots_card=viewer_card_number::gear_slots,
        item_card=viewer_card_number::item_abilities,item_jobs_card=viewer_card_number::item_jobs};
    uint64_t drawn=no_card;
    uint64_t layout_id()const{return drawn;}
    // R on the inventory (dev_equipment_info.hpp). The window's tracker lets go of the unit there, because the yellow
    // mark at the slot is not part of the page it knows: its last reading of this unit is kept.
    viewer_fitting_room::Tracker unit;
    viewer_monument::Layouts monument; // the game's own table; reset() keeps it
    viewer_shop_cards::Canvas item;    // the page without its Help
    int item_wait=0; // pictures the card before has waited for this page; the game's own way takes up to 40
    static constexpr int max_item_wait=48;

    // The sixth row follows the five equipment slots. Only a settled card drawn for that
    // row can supply the picture under Optimize. The identity contains no addresses.
    static constexpr int optimize_row = viewer_fitting_room::equipment_slots;
    static_assert(optimize_resume::pixels == viewer_clan::width * viewer_clan::height);
    static_assert(optimize_resume::Identity{}.size() == optimize_resume::first_item + optimize_row);

    static optimize_resume::Identity optimize_owner(const viewer_fitting_room::Unit& who) {
        using namespace viewer_fitting_room;
        if (!who.ok || !who.roster || who.is_recruit || who.record < roster_addr) {
            return {};
        }
        const auto offset = who.record - roster_addr;
        if (offset % unit_record_size || offset / unit_record_size >= roster_slots) {
            return {};
        }
        optimize_resume::Identity owner{1u + offset / unit_record_size, static_cast<uint32_t>(who.unit_number),
                                        static_cast<uint32_t>(who.name_id), static_cast<uint32_t>(who.job),
                                        static_cast<uint32_t>(who.level)};
        std::copy(who.equipment.begin(), who.equipment.end(), owner.begin() + optimize_resume::first_item);
        return owner;
    }

    // The full box stays visible for a few pictures after the game accepts an answer.
    static bool can_answer_question(const State& page, const viewer_shop::Ram& memory) {
        if (page.question != Question::open || page.prompt != viewer_prompt::full) {
            return false;
        }
        constexpr uint32_t awaiting_answer = 7;
        const auto modal = memory.u32(viewer_unit_pages::input_window);
        return memory.u32(modal + viewer_message_windows::phase_offset) == awaiting_answer;
    }

    static optimize_resume::Identity current_optimize_owner(const uint8_t* ram) {
        const viewer_shop::Ram memory{ram};
        const auto page = read(memory);
        if (page.page != Page::question || page.slot != optimize_row || !can_answer_question(page, memory)) {
            return {};
        }
        const auto record = memory.u32(viewer_fitting_room::unit_ptr_addr);
        return optimize_owner(viewer_fitting_room::read_unit(memory, record));
    }

    bool can_save_optimize(const uint8_t* ram) const {
        return visible && drawn == slots_card && question_held && seen == Page::question &&
               seen_question == Question::open && !hits.pieces.empty() && slot_owner.front() &&
               held.size() == optimize_resume::pixels && slot_owner == current_optimize_owner(ram);
    }

    Canvas save_optimize(const uint8_t* ram) const {
        if (!can_save_optimize(ram) || held != plain) {
            return {};
        }
        Canvas words(optimize_resume::card_words);
        std::copy(slot_owner.begin(), slot_owner.end(), words.begin());
        std::copy(held.begin(), held.end(), words.begin() + slot_owner.size());
        return words;
    }

    // Before update(). It draws the live question once and takes the touch targets from that box.
    bool restore_optimize(Canvas& words, const uint8_t* ram) {
        if (words.empty()) {
            return false;
        }
        Canvas saved;
        saved.swap(words);
        reset();
        const auto owner = current_optimize_owner(ram);
        if (!owner.front() || saved.size() != optimize_resume::card_words ||
            !std::equal(owner.begin(), owner.end(), saved.begin())) {
            return false;
        }
        slot_owner = owner;
        unit_record = viewer_shop::Ram{ram}.u32(viewer_fitting_room::unit_ptr_addr);
        held.assign(saved.begin() + owner.size(), saved.end());
        plain = held;
        drawn = slots_card;
        question_held = true;
        restored_question = true;
        return true;
    }

    // During Back both lists go idle. The unit and gear still identify the outgoing card.
    static optimize_resume::Identity rebuilding_owner(const uint8_t* ram) {
        const viewer_shop::Ram memory{ram};
        if (!read(memory).rebuild) return {};
        return optimize_owner(viewer_fitting_room::read_unit(memory, memory.u32(viewer_fitting_room::unit_ptr_addr)));
    }

    bool save_inventory(Canvas& words, const uint8_t* ram) const {
        if (!visible || (drawn != inventory_card && drawn != jobs_card) || !rebuilding || !hits.pieces.empty() ||
            canvas.size() != optimize_resume::pixels ||
            unit_record != viewer_shop::Ram{ram}.u32(viewer_fitting_room::unit_ptr_addr)) {
            return false;
        }
        const auto owner = rebuilding_owner(ram);
        if (!owner.front()) return false;
        words.resize(optimize_resume::card_words + 2);
        words.front() = rebuilding;
        words[1] = static_cast<uint32_t>(drawn);
        std::copy(owner.begin(), owner.end(), words.begin() + 2);
        std::copy(canvas.begin(), canvas.end(), words.begin() + 2 + owner.size());
        return true;
    }

    bool restore_inventory(const Canvas& words, const uint8_t* ram, bool repeat) {
        if (words.size() != optimize_resume::card_words + 2 || !words.front() || words.front() > max_rebuild ||
            (words[1] != inventory_card && words[1] != jobs_card)) {
            return false;
        }
        const auto owner = rebuilding_owner(ram);
        if (!owner.front() || !std::equal(owner.begin(), owner.end(), words.begin() + 2)) return false;
        reset();
        unit_record = viewer_shop::Ram{ram}.u32(viewer_fitting_room::unit_ptr_addr);
        canvas.assign(words.begin() + 2 + owner.size(), words.end());
        drawn = words[1];
        rebuilding = static_cast<int>(words.front()) - (repeat ? 1 : 0);
        restored_inventory = visible = true;
        return true;
    }

    // A load or soft restart begins a new wait. Dropping a card during the same visit must not restart it.
    void leave() {
        reset();
        under_help_wait = 0;
    }

    void reset(){
        restored_inventory = false;
        hits.pieces.clear();
        question_held=false;
        restored_question = false;
        slot_owner = {};
        since_question=0;
        since_switch=-1;
        leaving=false;
        visible=false;
        holding_parent=false;
        native_pair=false;
        drawn=no_card;untracked=0;unknown=0;
        unit.unit.ok=false;item.clear();item_wait=0;
        unit_record=0;
        plain.clear();help_h=help_least;
    }
    void log_refused_picture() {
        if (under_help.different_pixels == logged_different_pixels) {
            return;
        }
        logged_different_pixels = under_help.different_pixels;
        std::fprintf(stderr, "DEV_WINDOW_UNDER_HELP different_pixels=%d\n", logged_different_pixels);
    }
    bool draw_item(const State& state,const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                   const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons,const uint8_t* ram){
        const auto at=item_page::places(ram);
        const auto list=item_page::read_list({ram});
        const bool jobs=item_page::jobs_above(upper);
        const uint64_t card=jobs?item_jobs_card:item_card;
        const auto message=viewer_jobs_cards::dialog({ram});
        const auto area=message.kind==viewer_jobs_cards::Overlay::help?viewer_item_cards::message_box(lower):Rect{};
        if(!at || !list.ok || !wide || stride<256 || !assets.font.ok() || !assets.page_art.ok() || !unit.unit.ok ||
           !(jobs || viewer_ability_cards::unit_page_above(upper)) || !item_page::landed(lower,*at) ||
           viewer_ability_cards::sliding(lower,viewer_ability_cards::help_word))return false;
        // A number the tracker had not found is read from the page; one that cannot be read is not guessed.
        if(!jobs && !unit.active)for(int i=0;i<viewer_shop::stat_count;++i)if(unit.digits.read(upper,i)<0)return false;
        // The Help box lies on the item's name and never on its abilities. Without the page from before it, no page.
        const bool known=drawn==card && !item.empty(),covered=area.w>0,hidden=covered || !item_page::head_free(lower);
        if(hidden && (!known || area.y+area.h>at->row))return false;
        const DrawData d{&assets};
        monument.read({ram});
        viewer_jobs::roster_scene(next,wide,stride);
        const item_page::Unit who{unit,icons,monument,dev_game_language::read(ram),state.slot,area.h};
        if(!item_page::draw(next,hits,d,who,upper,lower,*at,list,jobs,list.focused && !hidden,hidden?&item:nullptr)){
            hits.pieces.clear();return false;
        }
        item=next;
        if(covered)item_page::help(next,upper,lower,area,d,who,jobs);
        canvas.swap(next);drawn=card;visible=true;native_pair=false;item_wait=0;
        return true;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_fitting_room::Tracker& t,const viewer_law::Assets& assets,
                const viewer_shop::IconMemory& icons,
                const uint8_t* ram){
        seen=Page::none;seen_question=Question::none;is_help_up=false;
        drawn_slot_help=false;
        if(!ram || !upper || !lower){
            reset();
            return;
        }
        const State state=read(viewer_shop::Ram{ram});
        if (state.page != Page::question) {
            restored_question = false;
        }
        // This page reads the whole list of windows and asks for both DS screens when it finds one it does not know.
        messages.clear();
        if(state.page!=Page::none)messages.add_all();
        seen=state.page;seen_question=state.question;is_help_up=state.help!=Help::none;
        leaving=false;
        if(!state.leaving)leaving_frames=0;
        else if(++leaving_frames>max_leaving){
            reset();
            return;
        }
        if(!state.rebuild)rebuilding=0;
        else if(++rebuilding>max_rebuild){
            reset();
            return;
        }
        if(state.page==Page::none){
            // A question step the reader does not know yet must not drop the held card.
            if(question_held && ++since_question<=max_after_question){
                hits.pieces.clear();canvas=held;visible=true;native_pair=false;holding_parent=false;
                return;
            }
            const int wait=state.refused?unknown+1:0;
            if(state.refused && wait<=max_unknown && !native_pair){
                unknown=wait;hits.pieces.clear();holding_parent=false;
                return; // the card in view stays, untouchable; without one the window goes on as before
            }
            reset();
            // Still Change Equipment, with something this reader does not know: both screens, never the lower one alone.
            unknown=wait;native_pair=state.refused;
            return;
        }
        unknown=0;
        if(state.page==Page::info){
            hits.pieces.clear();holding_parent=false;
            if(draw_item(state,upper,lower,wide,stride,assets,icons,ram))return;
            // On its way, or fading from the unit to the jobs: the card in view stays, untouchable. What cannot be drawn is
            // shown on both DS screens, and stays there until it can.
            hits.pieces.clear();
            if(visible && ++item_wait<=max_item_wait && item_page::places(ram))return;
            const auto kept=unit;
            reset();unit=kept;native_pair=true;
            return;
        }
        const bool item_before=visible && (drawn==item_card || drawn==item_jobs_card);
        if(!item_before || state.page!=Page::inventory)item_wait=0;
        // Also while the tracker still looks for one of the unit's numbers (after a page on both DS screens it had none for
        // seconds, and R stayed there too: 4675 in French, Dec 22). The item's page has all of them (draw_item).
        if(t.unit_menu && t.unit.ok && t.unit.roster && !t.unit.is_recruit)unit=t;
        if(state.page==Page::question){
            // Hold the settled card under the game's own question; without
            // one there is nothing to hold and the original pair is shown.
            hits.pieces.clear();
            holding_parent=false;
            if(!question_held){
                if(!visible){native_pair=true;return;}
                held=canvas;question_held=true;
            }
            next=held;
            if(state.question!=Question::closing){
                dim(next,state.prompt);
                if(state.prompt<viewer_prompt::full || !question_box(next,hits,lower,state))
                    moving_box(next,question_outline(state),state.prompt);
                if (!can_answer_question(state, viewer_shop::Ram{ram})) {
                    hits.pieces.clear();
                }
            }
            canvas.swap(next);
            visible=true;native_pair=false;since_question=0;
            return;
        }
        // Back on the page the game undims over a few frames: keep the held
        // card (without touch targets) until the page draws again, at most
        // max_after_question frames.
        if(question_held && ++since_question>max_after_question)question_held=false;
        // The game deliberately clears its unit pointer while the list
        // displays eligible jobs. Its inventory controls and list remain live.
        const viewer_shop::Ram memory{ram};
        const bool listed=state.page==Page::inventory && !memory.u32(viewer_fitting_room::unit_ptr_addr);
        if(!listed && state.interactive && (!t.unit_menu || !t.unit.ok || !t.unit.roster)){
            // The game has the unit again before the tracker has: the card waits for it, like for another unit.
            hits.pieces.clear();
            if(visible && ++untracked<=max_switch)return;
            reset();native_pair=true;
            return;
        }
        untracked=0;
        if(!listed && t.unit.ok && unit_record!=t.unit.record){
            const bool switching=visible && unit_record && state.page==Page::slots;
            const auto card=drawn;
            reset();
            unit_record=t.unit.record;
            if(switching){visible=true;since_switch=0;drawn=card;}
        }
        if(since_switch>=0 && ++since_switch>max_switch){
            reset();
            unit_record=t.unit.ok?t.unit.record:0;
            return;
        }
        hits.pieces.clear();
        if(!state.interactive){
            holding_parent=!visible && !native_pair && state.opening;
            leaving=state.leaving && visible;
            if(visible && !plain.empty() && (state.help==Help::opening || state.help==Help::closing)){
                canvas=plain;
                moving_box(canvas,{3,211-help_h,244,help_h},state.prompt);
            }
            return;
        }
        holding_parent=false;
        if(listed){
            const auto palette=viewer_item_cards::job_palette(upper);
            if(palette.light<246){
                if(visible)return; // Keep the previous page without active touch targets during the fade.
                native_pair=true;
                return;
            }
            visible=draw_jobs(next,hits,state,upper,lower,wide,stride);
            native_pair=!visible;
            if(visible){canvas.swap(next);drawn=jobs_card;}else hits.pieces.clear();
            return;
        }
        // Back from an item's page: that page stays until the inventory's upper screen has come to rest.
        if(item_before && state.page==Page::inventory && !item_page::inventory_above(upper) && ++item_wait<=max_item_wait)return;
        const uint32_t* draw_lower=lower;
        if(state.help==Help::open){
            // Not there, or of another moment: keep the card if there is one.
            draw_lower=under_help.picture(lower);
            log_refused_picture();
            if(!draw_lower){
                hits.pieces.clear();
                if(++under_help_wait<=max_switch && !native_pair){
                    holding_parent=!visible;
                    return;
                }
                reset();
                native_pair=true;
                return;
            }
        }
        under_help_wait=0;
        if(!draw(next,hits,state,t,assets,icons,upper,draw_lower,wide,stride,ram,lower,&help_h,&plain)){
            hits.pieces.clear();
            if(question_held){
                canvas=held;visible=true;native_pair=false;
                return;
            }
            if(since_switch>=0){visible=true;native_pair=false;return;}
            // A Help page this card cannot lay out keeps the previous card (no touch targets).
            if(state.help!=Help::none && visible){native_pair=false;return;}
            visible=false;
            native_pair=true;
            return;
        }
        question_held=false;
        since_switch=-1;
        native_pair=false;
        canvas.swap(next);
        restored_inventory = false;
        visible=true;drawn=state.page==Page::slots?slots_card:inventory_card;
        drawn_slot_help=state.page==Page::slots && state.help==Help::open;
        if(state.page==Page::slots && state.help==Help::none){
            plain=canvas;help_h=help_least;
            slot_owner = state.slot == optimize_row ? optimize_owner(t.unit) : optimize_resume::Identity{};
        }
    }
};
} // namespace viewer_party_equipment
