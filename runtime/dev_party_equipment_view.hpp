#pragma once
#include "dev_party_equipment_cards.hpp"

namespace viewer_party_equipment {

// The game retains its slot and inventory controls after Back. Keep a picture
// only during a slide identified by the reader, and never keep its touch map.
struct View {
    viewer_shop_cards::Canvas canvas, next, held;
    viewer_clan::Layout hits;
    bool visible=false, holding_parent=false, native_pair=false;
    uint32_t unit_record=0;
    const viewer_jobs_portrait::Portrait* portrait=nullptr;
    // The settled card kept under the Optimize question and just after it.
    bool question_held=false;
    int since_question=0;
    static constexpr int max_after_question=12;
    // Frames of the rebuild after Back from the inventory (32 on the main PC); never hold longer.
    int rebuilding=0;
    static constexpr int max_rebuild=45;
    // L/R to another unit: the previous unit's card stays (no touch targets) until the new one
    // draws (main PC, weapon route 2921-2927: 4 unfocused frames, then 3 the card cannot draw yet).
    int since_switch=-1;
    static constexpr int max_switch=10;
    // Back to the Unit Menu: hold this card (no touch targets) until the Unit Menu card can draw;
    // the window hands over as soon as it does (main PC: 16 frames), never longer than max_leaving.
    bool leaving=false;
    int leaving_frames=0;
    static constexpr int max_leaving=30;
    // Help (Y): the last clean slots frame of this unit (lower screen, and the wide frame with its stride)
    // supplies the rows the game's Help box hides; see help_patch.
    std::vector<uint32_t> clean_lower,clean_wide,patched_lower,patched_wide;
    int clean_row=-1,clean_stride=0;
    // What the reader saw this frame (diagnostic log in the window).
    Page seen=Page::none;Question seen_question=Question::none;

    void reset(){
        hits.pieces.clear();
        question_held=false;
        since_question=0;
        since_switch=-1;
        leaving=false;
        visible=false;
        holding_parent=false;
        native_pair=false;
        unit_record=0;
        portrait=nullptr;
        clean_lower.clear();clean_wide.clear();clean_row=-1;clean_stride=0;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_fitting_room::Tracker& t,const viewer_law::Assets& assets,
                const viewer_shop::IconMemory& icons,const viewer_jobs::RosterBackdrop& backdrop,
                const uint8_t* ram){
        seen=Page::none;seen_question=Question::none;
        if(!ram || !upper || !lower){
            reset();
            return;
        }
        const State state=read(viewer_shop::Ram{ram});
        seen=state.page;seen_question=state.question;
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
            reset();
            return;
        }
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
                dim(next);
                question_box(next,hits,lower,state);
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
        const bool jobs=state.page==Page::inventory && !memory.u32(viewer_fitting_room::unit_ptr_addr);
        if(!jobs && state.interactive && (!t.unit_menu || !t.unit.ok || !t.unit.roster)){
            reset();
            return;
        }
        if(!jobs && t.unit.ok && unit_record!=t.unit.record){
            const bool switching=visible && unit_record && state.page==Page::slots;
            reset();
            unit_record=t.unit.record;
            if(switching){visible=true;since_switch=0;}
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
            return;
        }
        holding_parent=false;
        if(jobs){
            const auto palette=viewer_item_cards::job_palette(upper);
            if(palette.light<246){
                if(visible)return; // Keep the previous page without active touch targets during the fade.
                native_pair=true;
                return;
            }
            next.assign(viewer_clan::width*viewer_clan::height,0x1e3546);
            visible=draw_jobs(next,hits,state,upper,lower);
            native_pair=!visible;
            if(visible)canvas.swap(next);else hits.pieces.clear();
            return;
        }
        if(state.page==Page::slots && !portrait){
            portrait=assets.jobs_portraits.match(lower);
            if(!portrait && wide && stride>256)
                portrait=assets.jobs_portraits.match(wide,static_cast<unsigned>(stride));
        }
        const uint32_t* draw_lower=lower;
        const uint32_t* draw_wide=wide;
        if(state.help==Help::open){
            // Without a clean frame of this unit the hidden rows are unknown: keep the card if there is one.
            const bool have_wide=!wide || (clean_stride==stride && clean_wide.size()==size_t(stride)*192);
            if(clean_lower.size()!=256*192 || !have_wide){
                hits.pieces.clear();
                if(!visible)native_pair=true;
                return;
            }
            help_patch(patched_lower,lower,clean_lower,clean_row,state.row);
            draw_lower=patched_lower.data();
            if(wide){
                patched_wide.assign(wide,wide+size_t(stride)*192);
                std::copy_n(clean_wide.data(),size_t(stride)*help_cover,patched_wide.data());
                draw_wide=patched_wide.data();
            }
        }
        if(!draw(next,hits,state,t,assets,icons,backdrop,upper,draw_lower,draw_wide,stride,ram,portrait,lower)){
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
        visible=true;
        if(state.page==Page::slots && state.help==Help::none){
            clean_lower.assign(lower,lower+256*192);clean_row=state.row;
            if(wide){clean_wide.assign(wide,wide+size_t(stride)*192);clean_stride=stride;}
            else{clean_wide.clear();clean_stride=0;}
        }
    }
};
} // namespace viewer_party_equipment
