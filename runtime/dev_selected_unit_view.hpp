#pragma once
#include "dev_selected_unit_cards.hpp"
#include "dev_selected_unit_state.hpp"

namespace viewer_selected_unit {
// The parent command menu has its own lifetime. The roster, item selection,
// and job-change animation can all show the same character outside this menu.
struct View {
    viewer_shop_cards::Canvas canvas;
    viewer_clan::Layout hits;
    viewer_shop_cards::Canvas next;
    bool visible=false, interactive=false, holding_parent=false;
    uint32_t unit_record=0;
    const viewer_jobs_portrait::Portrait* face=nullptr;
    // The last portrait seen for a unit survives leaving the roster: while the
    // game fades the roster back in, its colours are scaled and cannot be matched.
    uint32_t known_record=0;const viewer_jobs_portrait::Portrait* known_face=nullptr;
    // Below this fade level (of 256) a roster card that cannot be drawn yet is shown black.
    static constexpr int max_dark_level=96;
    std::vector<uint32_t> faded_upper,faded_lower,faded_wide;
    // Diagnostic (window log): 1 not in the Unit Menu roster, 2 roster busy / no fade, 3 no portrait,
    // 4 dark stand-in, 5 roster drawn, 6 roster draw failed, 7 command list pre-entry, 8 list not
    // visible, 9 list: no portrait, 10 list closing kept, 11 list drawn, 12 list draw failed.
    int why=0;

    void reset(){
        visible=interactive=holding_parent=false;
        hits.pieces.clear();
        unit_record=0;
        face=nullptr;
    }
    uint32_t button_at(int x,int y)const{
        return interactive ? viewer_selected_unit::key_at(x,y) : 0u;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_fitting_room::Tracker& t,const viewer_law::Assets& assets,
                const viewer_shop::IconMemory& icons,const viewer_jobs::RosterBackdrop& backdrop,
                const uint8_t* ram){
        hits.pieces.clear();
        interactive=holding_parent=false;
        why=1;
        if(!ram || !upper || !lower || !t.active || !t.unit_menu || !t.unit.ok || !t.unit.roster ||
           t.step!=viewer_fitting_room::Step::choose_unit || !assets.font.ok() || !assets.page_art.ok()){
            reset();return;
        }
        if(t.unit.record!=unit_record){reset();unit_record=t.unit.record;}
        const auto page=read(viewer_shop::Ram{ram});
        holding_parent=page.pre_entry;
        if(!page.visible && !page.pre_entry){
            // Browsing the roster: no command list, no dialog owning input.
            if(!roster_idle(viewer_shop::Ram{ram}) || !wide || stride<256+64 || t.fade<=0){why=2;visible=false;return;}
            const int level=std::min(256,t.fade);
            if(level>=256){
                auto* match=assets.jobs_portraits.match(lower);
                if(match){face=match;known_record=t.unit.record;known_face=match;}
            }else if(!face){
                if(known_record==t.unit.record)face=known_face;
                else face=assets.jobs_portraits.match_faded(lower,level);
            }
            // The darkest fade-in frames are too dark to recognise the portrait (main PC, build 24,
            // Dispatch roster 10651-10655 at 2-10 % brightness). Show the card area black there rather
            // than switching to another layout for a few frames.
            const auto dark=[&]{
                next.assign(viewer_clan::width*viewer_clan::height,0);
                canvas.swap(next);hits.pieces.clear();visible=true;interactive=false;why=4;
            };
            if(!face){why=3;if(level<max_dark_level)dark();else visible=false;return;}
            bool drawn=false;
            if(level>=256)drawn=draw_roster(next,hits,t,assets,icons,upper,lower,wide,stride,*face);
            else{
                unfade(upper,256*192,level,faded_upper);unfade(lower,256*192,level,faded_lower);
                unfade(wide,size_t(stride)*192,level,faded_wide);
                drawn=draw_roster(next,hits,t,assets,icons,faded_upper.data(),faded_lower.data(),
                                  faded_wide.data(),stride,*face,false);
                if(drawn)apply_fade(next,level);
            }
            if(drawn){canvas.swap(next);visible=true;interactive=level>=256;why=5;}
            else if(level<max_dark_level){why=6;dark();}
            else{hits.pieces.clear();visible=false;why=6;}
            return;
        }
        why=page.visible?9:page.pre_entry?7:8;
        if(!page.visible){visible=false;return;}
        auto* match=assets.jobs_portraits.match(lower);
        if(!match && wide && stride>256)
            match=assets.jobs_portraits.match(wide,static_cast<unsigned>(stride));
        if(match)face=match;
        if(!face){visible=false;return;}
        // A closing menu can remain on the screen after its native controls
        // lose focus. Never let its old layout receive a click during this slide.
        if(page.closing && visible && !page.passive_help){why=10;return;}
        if(!wide || stride<256){wide=lower;stride=256;}
        if(draw(next,hits,t,assets,icons,upper,lower,wide,stride,backdrop,*face,page,ram,page.interactive)){
            canvas.swap(next);
            visible=true;
            interactive=page.interactive;
            why=11;
        }else{
            hits.pieces.clear();
            visible=false;
            why=12;
        }
    }
};
}
