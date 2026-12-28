#pragma once
#include "dev_window_clan.hpp"
#include "dev_clan_empty_page.hpp"
#include "dev_clan_menu_list.hpp"
#include "dev_clan_quest_text.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_territory_resume.hpp"

// The DS slides whole windows across its parchment. Half of a departing list
// and the empty sheet underneath are never new pages. Keep the last complete
// composition through that animation and dissolve from it to the next page.
// The menu's own list of commands slides out and in with the game (dev_clan_menu_list.hpp).
namespace viewer_clan_transition {
using namespace viewer_clan;

// The list is as wide as the longest of its words that the player has reached, so its rim has no fixed column. While it
// slides, the rim never stands on both of home_edge's rows.
inline bool home_ready(const uint32_t* upper,const uint32_t* lower){
    if(!lower || page(upper,lower)!=Page::home)return false;
    return home_edge(lower)>=0 && home_row(lower)>=0;
}

inline int parchment_light(const uint32_t* lower){
    // Fixed parchment details, also visible before the Home commands slide in.
    // Fit one brightness to all RGB channels. A brown world map cannot qualify
    // just by sharing the same average luminance as this sheet.
    struct Probe {int x,y;uint32_t color;};
    constexpr Probe paper[]={{124,0,0xe7ae5d},{208,0,0x9e6d34},{145,20,0xd7964d},
                             {187,21,0xc7863c},{254,36,0x6d3c14}};
    int sum=0,reference=0;
    for(const auto& p:paper){
        sum+=(lower[256*p.y+p.x]>>16)&255;
        reference+=(p.color>>16)&255;
    }
    int light=std::min(256,(sum*256+reference/2)/reference);
    if(light<10)return -1; // solid black alone is not evidence of Clan entry
    if(light<40){
        const uint32_t bright=lower[124],weave=lower[208],rim=lower[36*256+254];
        // The world map has one continuous top border. At the last two fade
        // levels its colours are close to the parchment, but its top corners
        // stay brighter than its right edge. On parchment both ends of the
        // sheet have identical ink, and its top weave has distinct values.
        if((lower[2]&0xffffffu)!=(rim&0xffffffu) || (bright>>16&255)<=(weave>>16&255))return -1;
        if(int((bright>>16)&255)-int((rim>>16)&255)<4 ||
           int((bright>>8)&255)-int((rim>>8)&255)<4)return -1;
    }
    for(const auto& p:paper){
        const uint32_t pixel=lower[256*p.y+p.x];
        for(int shift=0;shift<=16;shift+=8){
            const int expected=(((p.color>>shift)&255)*light+128)/256;
            if(std::abs(int((pixel>>shift)&255)-expected)>10)return -1;
        }
    }
    return light;
}

inline bool black_lower(const uint32_t* lower){
    // Most live frames fail one of these two reads; inspect the entire lower
    // plane only to establish a genuine scene boundary.
    return (lower[0]&0xffffffu)==0 && (lower[96*256+128]&0xffffffu)==0 &&
           std::all_of(lower,lower+256*192,[](uint32_t p){return (p&0xffffffu)==0;});
}

struct State {
    bool visible=false;
    viewer_message_layer::ShownByPage messages; // those this page draws itself
    std::vector<uint32_t> canvas;
    Layout hits;
    bool native_pair = false; // a page or a message that we do not know: both DS screens, through the page guard

    // Only a load breaks the link to the previous frame. Keep the paper saved from Clan Home.
    void forget_readings_after_load() {
        list.reset();
        laws.reset();
        quest_text.reset();
        on_paper.reset();
        numbers.reset();
        home_stands = false;
    }

    void reset(){
        visible=false;
        hits.pieces.clear();
        frozen.clear();
        canvas.clear();
        crossed_black=false;
        has_complete_page=false;
        awaiting_entry=false;
        last_light=-1;
        territory_shown=false;
        after_territory=false;
        left_territory=false;
        list_has_left=false;
        page_shown=no_page;
        over_page.reset();
        change.stop();
        native_pair = false;
    }

    void update(const uint32_t* upper, const uint32_t* lower, const uint32_t* wide, int stride, bool clan_open,
                const uint32_t* parchment, const DrawData& window_data, viewer_clan_list::Ram ram = {},
                uint64_t frame = 0) {
        // While two pages share the picture, `beside_canvas` has the finished page, which is all that follow() knows.
        if (change.is_running()) {
            canvas.swap(beside_canvas);
        }
        follow(upper, lower, wide, stride, clan_open, parchment, window_data, ram, frame);
        if (!visible || is_dimmed()) {
            change.stop();
        }
        if (change.is_running()) {
            if (change.draw(canvas, beside_canvas)) {
                hits.pieces.clear();
            }
            canvas.swap(beside_canvas);
        }
    }

private:
    void follow(const uint32_t* upper,const uint32_t* lower,const uint32_t*,int,
                bool clan_open, const uint32_t* parchment, const DrawData& window_data,
                viewer_clan_list::Ram ram, uint64_t frame) {
        if(!upper || !lower){reset();return;}
        native_pair = false;
        list.step(viewer_clan_list::read(ram));
        numbers.step(dev_quest_numbers::read_clan_list(ram));
        DrawData data = window_data;
        data.list = numbers.now;
        data.clan_name = dev_clan_name::read(ram);
        laws.step(viewer_law_list::read(ram));
        data.laws = laws.now;
        quest_text.step(viewer_quest_text::read(ram));
        const uint32_t* text_picture = over_page.page_under_them(lower, quest_text.now.open);
        over_page.next.read(ram.p);
        messages.clear();
        on_paper.step(viewer_clan_page_parts::read(ram));
        if(!list.now.open)home_stands=false;
        list_has_left=!list.now.open && (list_has_left || list.now.leaving);
        const bool clan_upper=viewer_hud::clan_upper(upper);
        // The window hands the Clan Menu's parchment to the System menu when the lower screen fades
        // out, so Territory (reached through black) keeps its own copy of that sheet.
        const bool territory = clan_upper && territory_page(lower);
        if (territory) territory_resume::paper.restore(sheet, frame);
        if(parchment && sheet.empty())sheet.assign(parchment,parchment+256*192);
        const uint32_t* territory_paper=parchment?parchment:sheet.empty()?nullptr:sheet.data();
        if (quest_text.now.open && clan_upper) {
            show_quest_text(upper, lower, text_picture, territory_paper);
            return;
        }
        // A restored state can start directly on a finished subpage without
        // traversing Home or its preceding fade.
        Page next=(clan_open || clan_upper)?page(upper,lower,data):Page::other;
        // One column before its place the list already looks finished.
        if(next==Page::home && (list.now.on_its_way() || !home_ready(upper,lower)))next=Page::other;
        // v0.4.3 (audit #28): Territory has its own 16:9 layout. The game reaches it through a
        // fade to black, which ends the Clan Menu's ownership of quest pages (d7d464c), so the
        // page and the Clan upper screen alone identify it.
        if (territory) territory_resume::paper.remember(sheet, frame);
        if(next!=Page::other || territory){
            turn_to(territory?territory_page_number:static_cast<int>(next));
            // Report composes from the live board each frame. Its native Help
            // bubble moves with the board and must never be held behind it.
            compose(upper,lower,canvas,territory?territory_paper:parchment,data,&hits);
            visible=true;
            crossed_black=false;
            has_complete_page=true;
            awaiting_entry=false;
            frozen.clear();
            last_light=-1;
            territory_shown=territory;
            after_territory=false;
            left_territory=false;
            list_has_left=false;
            home_stands=next==Page::home;
            return;
        }
        // Fading out: the finished layout. Fading in: only after the screen went black from a Clan page
        // other than Territory (the way back from Territory leads to the Clan Menu's parchment).
        const bool may_fade=(territory_shown && has_complete_page && !crossed_black) || (crossed_black && !left_territory);
        if(const int fade=clan_upper && may_fade?territory_light(lower):-1;fade>=0){
            // Territory fading. Out: dim the finished layout. In: lay out the page rebuilt at
            // full brightness, then dim it, so the game's original window never shows.
            visible=true;
            if(!territory_shown || !has_complete_page || crossed_black){
                territory_restore(lower,fade,restored);
                compose(upper,restored.data(),canvas,territory_paper,data,&hits);
                has_complete_page=false;
                territory_shown=true;
                frozen.clear();
                last_light=-1;
            }
            hold(fade);
            return;
        }
        const int light=parchment_light(lower);
        const bool is_bright = (light < 0 || light >= full_light) && !viewer_hud::faded_out(lower);
        const bool is_in_menu = visible && !crossed_black && clan_upper && is_bright;
        const bool is_unknown = is_in_menu && viewer_clan_page_parts::stands_on_paper(on_paper);
        if (is_in_menu && !is_unknown && page_shown == quest_text_number) {
            // The text has gone, and the page it was opened from is not back yet.
            paper(territory_paper, upper, canvas);
            hits.pieces.clear();
            return;
        }
        if(!visible && !clan_open){
            // A reduced-brightness sheet can introduce a card only after the
            // map has actually finished fading away. An unrelated bright
            // scene consumes that boundary. Settled cards above bypass it.
            if(!clan_upper){awaiting_entry=false;return;}
            if(light<0){
                awaiting_entry=black_lower(lower);
                return;
            }
            if(!awaiting_entry)return;
        }
        // The menu is opening, from the map or from one of its pages: the page is there at once, the list follows.
        // Or it closes for one of its pages: the list goes first.
        const bool list_is_coming=list.now.open && !home_stands;
        const bool is_bare_after_list=list_has_left && !is_unknown; // the page that comes then may be one we do not know
        if((list_is_coming || is_bare_after_list) && clan_upper && light>=full_light){
            turn_to(static_cast<int>(Page::home));
            draw_opening_home(upper,lower,parchment,data);
            visible=true;
            has_complete_page=true;
            hold(light);
            return;
        }
        native_pair = is_unknown && clan_open;
        if(visible && viewer_hud::faded_out(lower)){
            // The lower screen goes fully dark on leaving Clan; the DS upper
            // page can remain visible here. Release on the first content from
            // the parent scene, even when that frame is still mostly dark.
            const bool black=black_lower(lower);
            if(crossed_black && !black && light<0){reset();return;}
            crossed_black=crossed_black || black;
            if(black && territory_shown){
                // Back from Territory: the Clan Menu's parchment fades in next, like entering Clan.
                territory_shown=false;
                after_territory=true;
                left_territory=true;
                has_complete_page=false;
            }
            if(after_territory && !black && light>=0){
                after_territory=false;
                entry(upper,lower,parchment,data,clan_upper,light);
            }
            hold(light<0?0:light);
        }else if(light>=0){
            visible=true;
            if(!has_complete_page)entry(upper,lower,parchment,data,clan_upper,light);
            hold(light);
        }else if(visible && !crossed_black && clan_open && clan_upper){
            hold(256);
        }else{
            reset();
        }
    }

    static constexpr int full_light=248;            // of 256: the parchment has its full colours
    static constexpr int no_page=-1,territory_page_number=100,quest_text_number=101; // beside the numbers of Page
    int page_shown=no_page;
    viewer_pages::Dissolve change;
    std::vector<uint32_t> beside_canvas;            // see update()
    bool list_has_left=false;                       // the menu's list goes, or is gone, and no page is there yet
    viewer_parts::Seen<viewer_clan_list::Place> list; // the game's list, as this picture shows it
    viewer_parts::Seen<viewer_law_list::LawList> laws;
    viewer_parts::Seen<viewer_quest_text::QuestText> quest_text;
    viewer_pub_cards::MessagesOverPage over_page; // over the quest's text
    viewer_parts::Seen<viewer_clan_page_parts::OnPaper> on_paper;
    viewer_parts::Seen<dev_quest_numbers::ListInView> numbers; // the entries of the Quest List or the Clan Primer
    bool home_stands=false;                         // the whole menu has been shown and is still open
    bool crossed_black=false;
    bool has_complete_page=false;
    bool awaiting_entry=false;
    int last_light=-1;
    bool territory_shown=false;   // the canvas holds the Territory layout
    bool after_territory=false;   // black after Territory: the next sheet is the Clan Menu's
    bool left_territory=false;    // ... and no Territory fade-in until a real page is composed
    std::vector<uint32_t> frozen;
    std::vector<uint32_t> restored;
    std::vector<uint32_t> sheet;  // the Clan Menu's parchment, kept for Territory (never cleared)
    // The last picture was darker than the game's own colours: the screen fades, and nothing dissolves out of a fade.
    bool is_dimmed() const { return last_light >= 0 && last_light < full_light; }

    // Called before a finished page is drawn into the canvas. Another page than before dissolves in.
    void turn_to(int page_number) {
        if (visible && !canvas.empty() && page_shown != no_page && page_shown != page_number && !is_dimmed()) {
            change.start(change.is_running() ? beside_canvas : canvas);
        }
        page_shown = page_number;
    }

    // `page_picture` is the lower screen without the messages over it.
    void show_quest_text(const uint32_t* upper, const uint32_t* lower, const uint32_t* page_picture,
                         const uint32_t* parchment) {
        over_page.add_names_to(messages);
        const bool stands = quest_text.now.header.rest();
        const int light = stands ? viewer_quest_text::light_of(lower) : 256;
        if (light < full_light && visible && page_shown == quest_text_number) {
            hold(light);
            return;
        }
        turn_to(quest_text_number);
        paper(parchment, upper, canvas);
        viewer_quest_text::draw(page_picture, quest_text.now, canvas, hits);
        if (over_page.now.n) over_page.draw(lower, canvas, hits);

        visible = true;
        has_complete_page = true;
        crossed_black = awaiting_entry = territory_shown = after_territory = left_territory = false;
        list_has_left = home_stands = false;
        frozen.clear();
        last_light = -1;
    }

    void entry(const uint32_t* upper,const uint32_t* lower,const uint32_t* parchment,
               const DrawData& data,bool stats_ready,int light){
        if(parchment || light>=250)paper(parchment?parchment:lower,upper,canvas,home_edge(data.language()));
        else{
            // Before the first full-colour paper sheet exists (the first visit
            // of a session), take the sheet from this fading picture at full
            // brightness; hold() dims it again. Flat edge colours here made
            // the wood appear in one picture at the end of the fade (story 27,
            // 5665-5666).
            const int level=std::max(1,light);
            restored.resize(256*192);
            for(size_t i=0;i<restored.size();++i){
                uint32_t rgb=0;
                for(int s=0;s<24;s+=8)rgb|=uint32_t(std::min(255,(int((lower[i]>>s)&255u)*256+level/2)/level))<<s;
                restored[i]=rgb;
            }
            paper(restored.data(),upper,canvas,home_edge(data.language()));
        }
        shell(canvas);
        hits.pieces.clear();
        if(stats_ready)home_ledger(upper,nullptr,canvas,data,hits);
        else label(canvas,data,23,23,data.word(viewer_words::clan_info),0x532b23,0x8b4630,0xffdda2);
        frozen.clear();
        last_light=-1;
    }
    // The menu with its list as far in as the game has it.
    void draw_opening_home(const uint32_t* upper, const uint32_t* lower, const uint32_t* parchment, const DrawData& data) {
        const viewer_clan_list::Place& place = list.now;
        const int edge = place.rest_edge();

        paper(parchment ? parchment : lower, upper, canvas, edge);
        shell(canvas);
        if (place.on_screen()) {
            const std::vector<uint32_t> screen = viewer_clan_list::screen_with_list_at_rest(lower, place);
            home_ledger(upper, screen.data(), canvas, data, hits, edge);
            viewer_clan_list::move_list_left(canvas, home_list_panel(edge), -place.x);
        } else {
            home_ledger(upper, nullptr, canvas, data, hits, edge);
        }
        frozen.clear();
        last_light = -1;
    }
    void hold(int light){
        // A menu moving on the DS no longer owns the old touch rectangles.
        hits.pieces.clear();
        if(canvas.empty())canvas.assign(width*height,0);
        if(frozen.empty())frozen=canvas;
        if(last_light==light)return;
        last_light=light;
        if(light==256){canvas=frozen;return;}
        for(size_t i=0;i<canvas.size();++i){
            uint32_t rgb=frozen[i];
            canvas[i]=(((rgb&0xff00ff)*light>>8)&0xff00ff) |
                      (((rgb&0x00ff00)*light>>8)&0x00ff00);
        }
    }
};
} // namespace viewer_clan_transition
