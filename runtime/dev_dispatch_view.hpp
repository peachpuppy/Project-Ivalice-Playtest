#pragma once
#include "dev_dispatch_placed.hpp"
#include "dev_dispatch_resume.hpp"
#include "dev_dispatch_fade.hpp"
#include "dev_late_parts.hpp"
#include "dev_message_layer.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_page_resume.hpp"

namespace viewer_dispatch {
enum class Page {none,original,leader,place,browse,question,arriving,slide};

// Pub acceptance and Equip use other scenes. Inside Dispatch, the formation
// controller persists when tutorial text, a dialog or an exit owns input.
// Keep the fallback distinct from the prompt that owns input. Dispatch
// instructions have a window but no active question pointer.
// assembled: a party is confirmed. "Call back dispatch party?" is asked with and without one.
struct Reading {Page page=Page::none;Rect box{};Prompt prompt=Prompt::none;bool assembled=true;};
inline Rect window_bounds(const viewer_shop::Ram& r,uint32_t node){
    return {r.u16(node+0x10),r.u16(node+0x12),r.u16(node+0x14),r.u16(node+0x16)};
}
// Over the party page the game centres its questions as three-line windows at row 68: "Call back
// dispatch party?" 66,68 124x56 and "Dispatch this party?" 77,68 102x56. The width follows the text.
inline bool over_party(Rect b){return b.y==68 && b.h==56 && b.w>=narrowest_window && b.w<=widest_window && std::abs(2*b.x+b.w-256)<=2;}
// The game's windows can be read, and none of them is open. A notice outlives its window by a picture or two.
inline bool no_open_window(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec);
    if(r.u32(0x021299f0) || manager%4 || !r.ok(manager,4))return false;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous || r.u32(node+0x270))return false;
        previous=node;node=r.u32(node+4);
    }
    return true;
}
// Over the board the game centres its questions too. The width follows the text: "Cancel dispatch party and exit?" has
// 153 columns, the Spanish "¿Interrumpes la formación de esta expedición?" about 216.
inline bool over_placement(Rect b) {
    constexpr int smallest_side = 16, first_row = 40, last_row = 158, screen_width = 256;
    if (b.w < smallest_side || b.h < smallest_side || b.y < first_row || b.y + b.h > last_row) return false;
    const bool is_over_field = b.x >= field_source_x + 2 && b.x + b.w <= field_source_x + field_width - 2;
    const bool is_centred = std::abs(2 * b.x + b.w - screen_width) <= 2 && b.w <= widest_window;
    return is_over_field || is_centred;
}
// The one open window while nobody owns input yet: a question opens as 0x06 (over the
// placement page) or 0x66 (over the party page) and takes input once it is complete.
inline Rect passive_window(const viewer_shop::Ram& r,uint32_t mode){
    const auto manager=r.u32(0x021299ec);
    if(r.u32(0x021299f0) || manager%4 || !r.ok(manager,4))return {};
    Rect found;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous)return {};
        if(const auto m=r.u32(node+0x270)){
            if(found.w || m!=mode || r.u32(node+0x274)!=node)return {};
            found=window_bounds(r,node);
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}
// A message over the party page that asks nothing: "Dispatching party. Days remaining: 4" (82,76 92x40 in English, memory
// 11093-11546). It never owns input. The mode stays the same while the window grows and shrinks; once it has closed, bits
// 2 and 4 are gone for one picture, and then the window itself.
constexpr uint32_t message_shown = 0x26;
constexpr uint32_t message_closed = 0x20;

// A native question owns input: the formation's own Yes/No window (mode 0x16),
// settled and wholly over the field. Spare RAM 2026-12-10, build 18, frames
// 11790-11900 and 12030+: "Cancel dispatch party and exit?" at 51,64 153x56.
inline Rect question_box(const viewer_shop::Ram& r,uint32_t party_mode=0){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(!active || manager%4 || !r.ok(manager,4))return {};
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous)return {};
        if(node==active){
            // 0x16 open; on the answer it closes in place as 0x56, then 0x50 (frames 11901-11908).
            const auto mode=r.u32(node+0x270);
            const auto b=window_bounds(r,node);
            if(party_mode)return mode==party_mode && r.u32(node+0x274)==node && over_party(b)?b:Rect{};
            if(r.u32(node+0x274)!=node || (mode!=0x16 && mode!=0x56 && mode!=0x50))return {};
            return over_placement(b)?b:Rect{};
        }
        previous=node;node=r.u32(node+4);
    }
    return {};
}
inline Reading read_state(const viewer_shop::Ram& r){
    constexpr uint32_t scene=0x0212ee24;
    constexpr uint32_t formation=0x02135158,button=0x020deb14;
    if(r.u32(scene)!=0x000c0002)return {};
    bool unexpected=false,picking=false,party_shown=false,others_shown=false;
    uint32_t owner=0;
    const bool active=r.u32(0x021299f0)!=0;
    unsigned notices=0,dialogs=0,party_buttons=0;
    unsigned leader_buttons=0,button_count=0;
    for(const auto& [node,type]:viewer_parts::open_parts(r)){
        if(type==formation)owner=node;
        if(type==0x0213d3dc)++notices;
        if(type==0x020e2588)++dialogs;
        if(type!=button)continue;
        if(!r.ok(node,0x80))return {};
        ++button_count;
        const bool shown=(r.u32(node+0x78)&4)!=0;
        if(r.u32(node+0x7c)!=0x61)others_shown|=shown;
        switch(r.u32(node+0x7c)){
        case 0x63:++leader_buttons;break;
        case 0x61:++party_buttons;party_shown|=shown;break;
        case 0x11:case 0x06:case 0x01:case 0x02:case 0x12:break;
        // While a unit is browsed for placement A reads Place Unit and R Swap Units.
        // 0x13 is Remove Unit, with the cursor on a placed one.
        case 0x04:case 0x05:case 0x13:picking|=shown;break;
        default:unexpected=true;
        }
    }
    if(!owner || !r.ok(owner,0xd4))return {};
    // The page without a party draws its Back with 0x61 as well, the party page's button, once the placement page or the
    // Clan Trials were open before (Dec 22, RAM 5233-5612 and 5280): then no button tells the two pages apart. The
    // formation's own record does. +0x7c, low byte, is its step: 4 and 5 this page coming in and at rest, 3 the placement,
    // 6 a question about the party. The low byte of +0xd0 is the number of units in the confirmed party, 0 without one.
    // Buttons the other pages left behind are hidden here and say nothing.
    const uint32_t step=r.u32(owner+0x7c)&0xff; // the byte above it counts the pages of a first visit
    const uint32_t party_size=r.u32(owner+0xd0)&0xff;
    const bool alone=party_size==0 && !others_shown;
    // e and f: the answer was Yes, and the page is left (5583-5592). Its button fades out there. 8: it is left for the
    // placement page a second time (5413-5429); a page with a party would put its Dispatch strip up for those pictures.
    // The first visit's instructions about this page have steps of their own.
    const bool instructions=step==0xc || step==0xd;
    if(alone && (((step==4 || step==5 || step==8 || instructions) && party_shown) || ((step==0xe || step==0xf) && party_buttons))){
        leader_buttons=button_count=1;party_buttons=0;unexpected=false;
    }
    // 6 without a party: "Call back dispatch party?" over this page, in the same window and the same modes as over the
    // party page (4887-5013 on a first visit, 5421-5582 after the placement page). After the Clan Trials both buttons are
    // in the list, 0x61 shown and 0x63 hidden (5284-5370).
    const bool recall=alone && step==6 && leader_buttons<=1 && (leader_buttons || party_shown);
    if(recall){party_buttons=button_count=1;leader_buttons=0;unexpected=false;}
    // Placing units again with a party already chosen: the party page's button stays in the list, hidden (+0x78 is 3,
    // bit 4 clear; RAM 12808-12977), until the game needs its node for another one. Beside the leader's button it is
    // hidden too, during the first visit's instructions, and there it tells them apart.
    if(!leader_buttons && !party_shown && !recall)party_buttons=0;
    const bool modal=active || notices || dialogs;
    constexpr uint32_t shown_without_input = 0x106, closing_without_input = 0x100;
    if(!unexpected && !active && notices==1 && dialogs==1 && leader_buttons==1){
        if(button_count==1 || (button_count==2 && party_buttons==1)){
            const Rect instruction = passive_window(r, shown_without_input);
            if (is_instruction_window(instruction)) {
                return {Page::original, instruction, party_buttons ? Prompt::placement_tip : Prompt::leader_tip};
            }
            const bool closing = is_instruction_window(passive_window(r, closing_without_input));
            if (closing || no_open_window(r)) return {Page::slide};
        }
    }
    // The two tutorial controls overlap while the destination slides away.
    // A closing notice survives its text widget for one or two more frames.
    if(!unexpected && !active && !dialogs && leader_buttons==1){
        if((button_count==2 && party_buttons==1 && notices<=1) ||
           (button_count==1 && notices==1))return {Page::slide};
    }
    if(party_buttons){
        // The placement page's own controls stay in the list behind this one (0x11 always,
        // 1, 2 and 0x13 at times; RAM 11065-11898).
        if(!unexpected && party_buttons==1 && !leader_buttons){
            if(!modal)return recall?Reading{Page::slide}:Reading{Page::original,{},Prompt::party};
            if (notices == 1 && dialogs <= 1 && !active) {
                const Rect instruction = passive_window(r, shown_without_input);
                if (dialogs == 1 && is_instruction_window(instruction)) {
                    return {Page::original, instruction, Prompt::party_tip};
                }
                const bool closing = is_instruction_window(passive_window(r, closing_without_input));
                if (closing || no_open_window(r)) return {Page::slide};
            }
            if(!notices && dialogs==1){
                if(active){
                    const auto box=question_box(r,0x76);
                    if(box.w)return {Page::original,box,Prompt::question,!recall};
                    if(question_box(r,0x70).w)return {Page::slide};
                }else if(const auto box=passive_window(r,0x66);over_party(box)){
                    // Opening, and complete for a few pictures before it owns input
                    // (RAM 11353-11359, 11743-11748).
                    return {Page::original,box,Prompt::question,!recall};
                }else if(const Rect message=passive_window(r,message_shown);is_instruction_window(message)){
                    return {Page::original,message,Prompt::party_message,!recall};
                }else if(passive_window(r,message_closed).w || no_open_window(r)){
                    return {Page::slide};
                }
            }
        }
        return {Page::original};
    }
    if(!modal && !unexpected){
        if(button_count==1 && leader_buttons==1)return {Page::leader};
        if(!leader_buttons && button_count){
            // The exit question is drawn before it is a dialog (11262-11268): it opens over this page.
            const auto box=passive_window(r,0x06);
            if(box.w && over_placement(box))return {Page::question,box};
            return {picking?Page::browse:Page::place};
        }
        // Back from Equip Units the formation is drawn before its controls exist
        // (RAM frame 11250: no buttons, no window). Show it; nothing to tap yet.
        if(button_count==0)return {Page::arriving};
    }
    if(!unexpected && !leader_buttons && button_count){
        const auto box=active?question_box(r):passive_window(r,0x06);
        if(box.w && over_placement(box))return {Page::question,box};
    }
    return {Page::original};
}

// The question, instruction or message that this page writes in its bar. Any other window brings both DS screens, or the
// layer of messages while the last card still stands.
inline viewer_message_layer::ShownByPage messages_of(const Reading& state, const viewer_shop::Ram& memory) {
    viewer_message_layer::ShownByPage result;
    for (const auto& message : viewer_message_windows::read_message_windows(memory)) {
        if (message.box == state.box) {
            result.add(message.address);
        }
    }
    return result;
}

// These prompts write the words of a window into the bar. The others ask a question or have no window.
inline bool has_instruction_words(Prompt prompt) {
    return prompt == Prompt::leader_tip || prompt == Prompt::placement_tip || prompt == Prompt::party_tip ||
           prompt == Prompt::party_message;
}

// One number per arrangement of cards. A change between two of them dissolves.
enum class Cards {none,leader,leader_small,overview,tip,placed,placed_small,
                  party,party_full_strip,party_question,party_tip,party_message};
inline Cards party_cards(Talk talk, StripPlace strip) {
    switch (talk) {
    case Talk::question: return Cards::party_question;
    case Talk::tip: return Cards::party_tip;
    case Talk::message: return Cards::party_message;
    case Talk::none: break;
    }
    return strip == StripPlace::in_card ? Cards::party : Cards::party_full_strip;
}

// Between the finished party page, its question and its message only the bar at the foot changes. Units and tiles above it
// live on, so they are never part of the change-over.
inline bool has_party_bar(Cards cards) {
    return cards == Cards::party || cards == Cards::party_full_strip || cards == Cards::party_question ||
           cards == Cards::party_message;
}
inline bool only_the_bar_changes(Cards from, Cards to) {
    const bool strip_moves = (from == Cards::party && to == Cards::party_full_strip) ||
                             (from == Cards::party_full_strip && to == Cards::party);
    return has_party_bar(from) && has_party_bar(to) && !strip_moves;
}

struct View {
    Canvas canvas;                           // what the window shows
    Canvas target,next;                      // the finished card, and the one being drawn
    Canvas board;
    Banner banner;
    KeptBackButton board_back;               // of the pages that draw_board makes
    InstructionWords instruction_words;
    Uncovered party,bare;                    // the page as it looks without a window, with a party and without
    ExitFade fade;
    int (*board_source)(uint32_t*)=nullptr;
    bool wants_board=false;
    Layout hits;
    bool visible=false,native_pair=false;
    viewer_message_layer::ShownByPage messages;
    // The portrait and name plate slide in and out for a few frames when a unit
    // is picked, swapped or put back (frames 11329-11333, 11423-11445,
    // 11535-11554): keep the last card, without touch targets, for that slide.
    static constexpr int max_hold=30;
    // The back-to-back leader slide and expanding tutorial take up to 40
    // frames together. A question that owns input never waits on a held picture
    // once its window is open: what cannot be drawn goes to the original screens.
    static constexpr int board_hold=45,refused_hold=8;
    int held=0;bool shown=false;
    // Pictures of the leader page drawn in its smaller, older layout. Once
    // settled, that layout stays for the visit instead of trading places.
    static constexpr int plain_settled=8;
    int plain=0;
    static constexpr int dissolve=viewer_pages::Dissolve::pictures;
    viewer_pages::Dissolve change;
    viewer_pages::LateParts late_parts;
    Cards cards=Cards::none;
    // The page that was refused until the DS screens took over: the extra 3-D pass is not
    // asked for again there.
    int given_up=-1;
    // Pictures of the bare field shown while the page itself still fades in.
    int entering=0;
    void clear_frame(){wants_board=visible=native_pair=false;hits.pieces.clear();}
    void forget(){shown=false;held=plain=entering=0;given_up=-1;change.stop();late_parts.clear();cards=Cards::none;banner.leave();party.clear();bare.clear();board_back.clear();instruction_words.forget();}
    void reset(){clear_frame();forget();fade.clear();}
    // No touch target counts while two arrangements share the picture.
    void present(){
        if(change.draw(target,canvas))hits.pieces.clear();
        late_parts.draw(canvas);
    }
    void show(Cards now,std::vector<Rect> complete={}){
        target.swap(next);
        if(!shown)change.stop();
        if((entering || (shown && cards!=Cards::none && cards!=now)) && canvas.size()==target.size()) {
            if(!entering && only_the_bar_changes(cards,now))change.start(canvas,{party_bar});
            else change.start(canvas);
        }
        late_parts.next_picture(shown && cards==now,canvas,std::move(complete));
        entering=0;
        cards=now;visible=true;present();
    }
    // The leader tutorial opens over a held overview. Without it the first load shows the two
    // screens and makes the tutorial touchable before the normal dissolve finishes.
    void restore_overview(uint64_t frame) {
        auto& saved = dispatch_resume::overview;
        if (!saved.loaded) return;
        const bool same_picture = frame == saved.loaded;
        const int count = saved.take(target, frame);
        if (!count) return;
        canvas = target;
        cards = Cards::overview;
        shown = true;
        held = count - (same_picture ? 1 : 0); // The normal hold increments once per update.
        hits.pieces.clear();
    }

    // The party page under a question or a message. The DS draws its window over it, so a loaded state has to bring it.
    // Also while no window is open: one can open before the page is read again, which takes the picture of the board and
    // that comes two pictures after the load.
    void restore_covered_page(uint64_t frame) {
        const page_resume::Words words = page_resume::record.take(page_resume::Kind::dispatch_party, frame);
        if (words.empty()) return;
        Uncovered& page = words.front() ? party : bare;
        page.load({words.begin() + 1, words.end()});
    }
    void remember_covered_page(uint64_t frame) const {
        const bool is_party_page = has_party_bar(cards) || cards == Cards::party_tip;
        const Uncovered& page = party.ready() ? party : bare;
        if (!visible || !is_party_page || !page.ready()) return;
        page_resume::Words words{party.ready() ? 1u : 0u};
        page.save(words);
        page_resume::record.remember(page_resume::Kind::dispatch_party, frame, std::move(words));
    }

    void update(const uint32_t* upper, const uint32_t* lower, const uint8_t* ram,
                const viewer_jobs_portrait::Catalog* portraits = nullptr, uint64_t frame = 0) {
        clear_frame();
        const auto state = read_state({ram});
        const bool tutorial = state.page == Page::original && state.prompt == Prompt::leader_tip;
        if (frame && tutorial) restore_overview(frame);
        if (frame) restore_covered_page(frame);
        update_page(upper, lower, ram, portraits, state);
        if (!frame) return;
        remember_covered_page(frame);
        if (tutorial && visible && shown && cards == Cards::overview && held && hits.pieces.empty() &&
            !change.is_running()) {
            dispatch_resume::overview.remember(canvas, held, frame);
        } else {
            dispatch_resume::overview = {};
        }
    }

    void update_page(const uint32_t* upper, const uint32_t* lower, const uint8_t* ram,
                     const viewer_jobs_portrait::Catalog* portraits, const Reading& state) {
        messages = messages_of(state, {ram});
        const Page page=state.page;
        if(page==Page::none){
            const auto phase=boundary({ram},shown);
            if(phase==Boundary::leave && fade.draw(canvas,lower)){visible=true;return;}
            reset();
            if(phase==Boundary::enter && field_entering(lower)){
                entering_picture(canvas,lower);
                visible=wants_board=true;
                entering=1; // the page dissolves in over it, whichever scene number it comes with
            }
            return;
        }
        // The extra presentation pass arrives two frames after the request:
        // ask on every page here, before the game can put up its next one.
        const int here=int(page)*16+int(state.prompt);
        if(here!=given_up)given_up=-1;
        wants_board=given_up<0;
        const int light=fade.full;
        fade.clear();
        const Prompt prompt=page==Page::leader?Prompt::leader:state.prompt;
        const bool leading=prompt==Prompt::leader || prompt==Prompt::leader_tip || prompt==Prompt::placement_tip;
        const bool placing=page==Page::place || page==Page::browse || page==Page::question || page==Page::arriving;
        const bool question=page==Page::question || prompt==Prompt::question;
        if(page!=Page::leader && page!=Page::slide)plain=0;
        if(placing || leading)party.clear();
        if(!leading)board_back.clear();
        if(placing || (state.assembled && (prompt==Prompt::party || prompt==Prompt::question)))bare.clear();
        if (!has_instruction_words(prompt)) {
            instruction_words.forget();
        } else if (window_filled(lower, state.box)) {
            lower = instruction_words.follow(lower, state.box);
        }
        bool refused=false,open=true;
        std::vector<Rect> complete;
        const auto clean=[&]()->const uint32_t*{
            board.resize(256*192);
            return board_source && board_source(board.data())?board.data():nullptr;
        };
        // Without a party the page stands in the same card as with one, so that the whole roster fits (L and R bring units
        // to both sides, and a large clan has them there at once). What does not fit there goes to the older layouts.
        const bool overview=page==Page::leader && board_source;
        if(overview){
            if(draw_party(next,hits,upper,lower,clean(),bare,Talk::none,{},&refused,false,&complete)){show(Cards::overview,complete);plain=0;}
        }
        if(leading && (!overview || (refused && !visible)) && (prompt==Prompt::leader || window_filled(lower,state.box))){
            const bool leader=page==Page::leader,leader_comes_in=leader && !shown;
            if(plain<=plain_settled &&
               draw_board(next,hits,upper,lower,leader?lower:clean(),prompt,leader_comes_in,&refused,state.box,&complete,&board_back)){
                show(leader?Cards::leader:Cards::tip,complete);plain=0;
            }else if(leader && (leader_comes_in || plain || held>=board_hold) &&
                     draw(next,hits,upper,lower,LayoutStage::leader)){
                show(Cards::leader_small);
                if(plain<=plain_settled)++plain;
            }
        }else if(prompt==Prompt::party || prompt==Prompt::question || prompt==Prompt::party_tip || prompt==Prompt::party_message){
            const auto talk=prompt==Prompt::party?Talk::none:prompt==Prompt::question?Talk::question:
                            prompt==Prompt::party_tip?Talk::tip:Talk::message;
            open=talk==Talk::none || window_filled(lower,state.box);
            party.expect_strip(usual_strip_place(dev_game_language::read(ram)));
            if(open && draw_party(next,hits,upper,lower,clean(),state.assembled?party:bare,talk,state.box,&refused,state.assembled,&complete))
                show(party_cards(talk, party.strip),complete);
        }else if(placing){
            const auto* field=clean();
            if(draw_placement(next,hits,upper,lower,field,banner,state.box,&refused)){
                show(Cards::placed);
            }else if(refused || !field || !shown){
                // Too wide a formation, or a heading with more to say: the older
                // card, which is stricter, and after that both original screens.
                Hidden hidden;
                hidden.box=state.box;
                bool drawn=draw(next,hits,upper,lower,LayoutStage::place,hidden);
                if(!drawn && portraits && page!=Page::question && (hidden.face=portraits->match(lower)))
                    drawn=draw(next,hits,upper,lower,LayoutStage::place,hidden);
                if(drawn && (refused || !shown || cards==Cards::placed_small))show(Cards::placed_small);
            }
            if(visible && page==Page::arriving)hits.pieces.clear();
        }
        // Never extend an unrelated dialog or a scene exit.
        const bool known=page!=Page::original || prompt!=Prompt::none;
        // Back from Equip Units the page can fade in with its controller already there.
        // Until its colours are full, the bare field fades in as on the first entry.
        if(!visible && !shown && !refused && (placing || overview) && entering<max_hold && field_entering(lower)){
            entering_picture(canvas,lower);
            ++entering;visible=true;hits.pieces.clear();
            return;
        }
        const int limit=question && open?(refused?0:refused_hold):refused && page!=Page::leader?refused_hold:placing?max_hold:board_hold;
        if(!visible && shown && held<limit && known){
            ++held;visible=true;
            present();
            hits.pieces.clear();
            fade.full=light; // the scene can still end on a held picture
            return;
        }
        if(visible){held=0;fade.full=field_light(lower);}
        else{held=0;change.stop();late_parts.clear();cards=Cards::none;hits.pieces.clear();}
        if(refused && page!=Page::leader && !visible)given_up=here;
        shown=visible;
        native_pair=!visible;
    }
};
} // namespace viewer_dispatch
