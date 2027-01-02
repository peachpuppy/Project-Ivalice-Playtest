#pragma once
// v0.4.3 B + rework (owner, Dec 12: no snapping; panels win): what the window shows for the Unit Info pictures, frame by
// frame. Every Unit Info card stands on the game's roster picture at one place (viewer_jobs::roster_scene), and while a
// card is up the 16:9 picture is rendered without the game's windows (dev_geometry_set_presented_ui). Two things are left
// to the window, and this presenter does them for both window back-ends:
// - The rows of a frame are rendered for the presentation asked about two frames earlier (a request after picture N first
//   shows in picture N+2). So at a card's entry the first rows still show the game's windows, and at its exit the first
//   rows still lack them. The presenter shows a picture that matches the rows: the game's own picture until rows without
//   windows arrive (entry), the last card's panels over the live roster until rows with windows arrive (exit; at most
//   max_lag frames), the roster alone for rows of the plain roster.
// - When the picture changes from one card layout to another (or to and from the plain roster), the panels dissolve
//   over fade_frames pictures. The roster is live except for the outgoing half of a text page swap (a still copy would
//   trail the units, as build 64 showed).
// While a card holds its parent page (the next page has not drawn yet), the last card's panels stay over the live roster.
#include "dev_card_numbers.hpp"
#include "dev_jobs_backdrop.hpp"
#include "dev_jobs_cards.hpp"
#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace viewer_unit_info {
using Canvas=std::vector<uint32_t>;
constexpr int width=384,height=216;
constexpr uint64_t plain_id=viewer_card_number::plain_roster;  // the plain roster's layout id (cards use any other non-zero id)

// Which rows to ask for (dev_geometry_set_presented_ui): 1 without the game's windows, 2 the
// roster with them, 0 the game's own. items: Item List covers the Unit Menu's roster and its
// list is sliding, so the first picture after it can only be the roster; asked early, because a
// request takes two pictures. sliding: the roster owns input but its (X) Item List tab is not in place, so its
// windows are moving in or out and the unit's card stands for them.
inline int rows_wanted(bool card,bool items,bool plain,bool sliding){
    return card || items?1:plain?(sliding?1:2):0;
}

// Jobs shares the header and the left stat column with the Unit Menu. Translated
// stats can grow up to the list. Both boxes cast a shadow one pixel right and two down.
inline bool is_fixed_jobs_pixel(size_t index) {
    namespace cards = viewer_jobs_cards;
    namespace page = cards::unit_page;
    constexpr auto header = cards::accept::header_box;
    constexpr int shadow_right = 1, shadow_below = 2;
    const int x = static_cast<int>(index % width);
    const int y = static_cast<int>(index / width);
    if (y >= header.y && y < header.y + header.h + shadow_below) {
        return x >= header.x && x < header.x + header.w + shadow_right;
    }
    return x >= page::stats_x && x < cards::jobs_list.x &&
           y >= page::stats_y && y < page::stats_y + page::stats_h + shadow_below;
}

// The page's panels before anything is written on them: the middle of a fade between two pages. Without it the words of
// both pages mix, and one dark colour for all panels looks like a flash.
// The panels are plain areas with a thin frame around them. Letters and icons are too small for either, and get the
// colour beside them.
class EmptyPanels {
public:
    // Every pixel of the page that is not the scene. Elsewhere the result is the scene.
    const Canvas& draw(const Canvas& page, const Canvas& scene) {
        panels = page;
        kind.assign(page.size(), Kind::scene);
        for (size_t i = 0; i < page.size(); ++i) {
            if (page[i] != scene[i]) kind[i] = Kind::letters;
        }
        measure_rows(page);
        for (const Block block : {beside_words, between_lines}) mark_areas(page, block);
        grow_areas(page);
        mark_edges(page);
        for (int x = 0; x < width; ++x) mark_long_line(page, x, width, height);
        for (int y = 0; y < height; ++y) mark_long_line(page, y * width, 1, width);
        count_plain_colours();
        for (int y = 0; y < height; ++y) {
            fill_row(y);
            if (y > 0) fill_from_row(y, y - 1);
        }
        for (int y = height - 2; y >= 0; --y) fill_from_row(y, y + 1);
        return panels;
    }

private:
    enum class Kind : uint8_t { scene, letters, area, frame, filled };
    // The smallest plain areas. Letters have dark outlines, and those touch each other, within a word and from line to
    // line. They make long dark strokes in both directions, but thin ones.
    struct Block {
        int w, h;
    };
    static constexpr Block between_lines{8, 3}, beside_words{3, 9};
    static constexpr int thickest_frame = 2, shortest_frame = 100; // all pixels of its colour on the page's edges
    static constexpr size_t widest_sign = 24; // of a button; it reaches into the frame
    static constexpr int shortest_line = 64; // longer than a word, and than the outlines of a few lines

    // How many pixels from here to the right have the same colour.
    void measure_rows(const Canvas& page) {
        evenly.assign(page.size(), 0);
        for (int y = 0; y < height; ++y) {
            for (int x = width - 1; x >= 0; --x) {
                const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
                if (kind[i] == Kind::scene) continue;
                const bool goes_on = x + 1 < width && page[i + 1] == page[i];
                evenly[i] = static_cast<uint16_t>(goes_on ? evenly[i + 1] + 1 : 1);
            }
        }
    }
    void mark_areas(const Canvas& page, Block block) {
        for (int y = 0; y + block.h <= height; ++y) {
            for (int x = 0; x + block.w <= width; ++x) {
                const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
                if (!is_plain_block(page, i, block)) continue;
                for (int row = 0; row < block.h; ++row) {
                    std::fill_n(kind.begin() + static_cast<ptrdiff_t>(i) + row * width, block.w, Kind::area);
                }
            }
        }
    }
    bool is_plain_block(const Canvas& page, size_t corner, Block block) const {
        for (int row = 0; row < block.h; ++row) {
            const size_t i = corner + static_cast<size_t>(row) * width;
            if (evenly[i] < block.w || page[i] != page[corner]) return false;
        }
        return true;
    }

    // The thin parts of an emblem and the rim of a round place: what touches a plain area and has its colour.
    void grow_areas(const Canvas& page) {
        const auto take = [&](size_t i, size_t beside) {
            if (kind[i] == Kind::letters && kind[beside] == Kind::area && page[i] == page[beside]) kind[i] = Kind::area;
        };
        for (size_t i = 1; i < kind.size(); ++i) {
            take(i, i - 1);
            if (i >= width) take(i, i - width);
        }
        for (size_t i = kind.size() - 1; i-- > 0;) {
            take(i, i + 1);
            if (i + width < kind.size()) take(i, i + width);
        }
    }

    // The frame of a panel is its edge. A button's sign and the tails of its letters reach into the frame, but the
    // frame's own colours go round the whole panel.
    void mark_edges(const Canvas& page) {
        edge.clear();
        edge_colours.clear();
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
                if (kind[i] != Kind::letters || !is_near_scene(x, y)) continue;
                edge.push_back(i);
                ++edge_colours[page[i]];
            }
        }
        for (const size_t i : edge) {
            if (edge_colours[page[i]] >= shortest_frame) kind[i] = Kind::frame;
        }
    }
    bool is_near_scene(int x, int y) const {
        const auto is_scene = [&](int at_x, int at_y) {
            return at_x >= 0 && at_x < width && at_y >= 0 && at_y < height &&
                   kind[static_cast<size_t>(at_y) * width + static_cast<size_t>(at_x)] == Kind::scene;
        };
        for (int n = 1; n <= thickest_frame; ++n) {
            if (is_scene(x - n, y) || is_scene(x + n, y) || is_scene(x, y - n) || is_scene(x, y + n)) return true;
        }
        return false;
    }
    // Two panels side by side have a frame between them, far from the scene. Along a row (step 1) or a column (step width).
    void mark_long_line(const Canvas& page, int start, int step, int count) {
        const auto at = [&](int n) { return static_cast<size_t>(start + n * step); };
        int first = 0;
        for (int n = 1; n <= count; ++n) {
            if (n < count && page[at(n)] == page[at(first)] && kind[at(n)] != Kind::scene) continue;
            for (int k = first; n - first >= shortest_line && k < n; ++k) {
                if (kind[at(k)] == Kind::letters) kind[at(k)] = Kind::frame;
            }
            first = n;
        }
    }

    // Everywhere on the page: how many pixels have each plain colour.
    void count_plain_colours() {
        plain_colours.clear();
        for (size_t i = 0; i < kind.size(); ++i) {
            if (kind[i] == Kind::area) ++plain_colours[panels[i]];
        }
    }
    void fill_row(int y) {
        const size_t row = static_cast<size_t>(y) * width, row_end = row + width;
        for (size_t first = row, end = row; first < row_end; first = end + 1) {
            end = first;
            while (end < row_end && kind[end] == Kind::letters) ++end;
            if (end == first) continue;
            const size_t source = find_plain_beside(first, end, row, row_end);
            if (source == row_end) continue;
            const uint32_t colour = panels[source];
            for (size_t i = first; i < end; ++i) {
                panels[i] = colour;
                kind[i] = Kind::filled;
            }
        }
    }
    // What lies under these letters is the colour to the left or to the right of them. Of two it is the one that the
    // page has more of: the panel, and not a sign or the round place of an icon. row_end: there is none.
    size_t find_plain_beside(size_t first, size_t end, size_t row, size_t row_end) const {
        const size_t left = first > row ? first - 1 : row_end, right = end;
        const bool has_left = left != row_end && is_plain(left), has_right = right != row_end && is_plain(right);
        if (has_left && has_right) return more_common(left, right);
        if (has_left) return more_common(left, next_plain(left, row, row_end, -1));
        if (has_right) return more_common(right, next_plain(right, row, row_end, 1));
        // A button's sign and the tails of its letters reach into its frame.
        const bool is_in_frame = left != row_end && right != row_end && kind[left] == Kind::frame &&
                                 kind[right] == Kind::frame && panels[left] == panels[right];
        return is_in_frame && end - first <= widest_sign ? left : row_end;
    }
    // Behind a sign at the edge of a panel: the next plain colour in the same panel, or the sign itself.
    size_t next_plain(size_t sign, size_t row, size_t row_end, int direction) const {
        const auto first = static_cast<ptrdiff_t>(row), end = static_cast<ptrdiff_t>(row_end);
        for (auto i = static_cast<ptrdiff_t>(sign); i >= first && i < end; i += direction) {
            const auto at = static_cast<size_t>(i);
            if (kind[at] == Kind::scene || kind[at] == Kind::frame) break;
            if (is_plain(at) && panels[at] != panels[sign]) return at;
        }
        return sign;
    }
    size_t more_common(size_t one, size_t other) const {
        const auto count = [&](size_t i) {
            const auto found = plain_colours.find(panels[i]);
            return found == plain_colours.end() ? 0 : found->second;
        };
        return count(other) > count(one) ? other : one;
    }
    void fill_from_row(int y, int other) {
        for (int x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
            const size_t source = static_cast<size_t>(other) * width + static_cast<size_t>(x);
            if (kind[i] != Kind::letters || !is_plain(source)) continue;
            panels[i] = panels[source];
            kind[i] = Kind::filled;
        }
    }
    bool is_plain(size_t i) const { return kind[i] == Kind::area || kind[i] == Kind::filled; }

    Canvas panels;
    std::vector<Kind> kind;
    std::vector<uint16_t> evenly;
    std::vector<size_t> edge;
    std::unordered_map<uint32_t, int> edge_colours, plain_colours;
};

struct Presenter {
    static constexpr int fade_frames=8,max_lag=3;
    Canvas out;          // this frame's picture when `use`
    bool use=false;      // false: the window shows its own picture (the game's frame) this frame
    bool live_card=false;// out is the card's own picture (its touch targets apply), not a held or fading one
    bool game=false;     // a Unit Info picture is wanted but the rows still show the game's windows: show the game's own
    int fade_left=0,lag=0;
    enum class Fade { together, text, equipment, jobs };
    Fade fade = Fade::together;

    // Jobs and Equipment can return to the roster before the command list appears.
    // Keep the live roster underneath both steps, including the selection crystal.
    static Fade panel_fade(uint64_t previous, uint64_t next) {
        using namespace viewer_card_number;
        if (previous == plain_roster || next == plain_roster) return Fade::together;
        if (text_page(previous) || text_page(next)) return Fade::text;
        const auto is_parent = [](uint64_t id) { return id == unit_menu || id == roster_card; };
        if (is_parent(previous) || is_parent(next)) {
            const uint64_t child = is_parent(previous) ? next : previous;
            if (child == gear_slots) return Fade::equipment;
            if (child == change_jobs) return Fade::jobs;
        }
        return Fade::together;
    }
    // The game can retire the command list before registering Equipment
    // or vice versa. Do not request ordinary rows in that short gap.
    static constexpr int max_bridge=18;
    int bridge=0;
    bool can_bridge()const{return last_id==viewer_card_number::unit_menu || last_id==viewer_card_number::gear_slots;} // commands or Equipment slots
    uint64_t last_id=0;  // layout of the last picture shown (0 none)
    Canvas scene,last,last_scene,from,from_scene,target;
    EmptyPanels empty_panels;

    // The Item List stands over the roster and brings the same unit back. The roster card's panels
    // wait here meanwhile, and come back with the fade of the upper screen they stand for. Before,
    // they waited for the page to be readable: 29 bare pictures, the DS shows it after about 14.
    static constexpr uint64_t roster_id=viewer_card_number::roster_card;
    static constexpr int kept_limit=24;  // pictures at full light until the card itself must be there
    Canvas kept,kept_scene;
    uint32_t kept_unit=0;
    int kept_full=0,light=0;
    void forget(){kept.clear();kept_scene.clear();kept_unit=0;kept_full=light=0;}
    // Every picture of the Item List.
    void set_aside(uint32_t unit){
        if(!last.empty()){parent=last;parent_scene=last_scene;}
        if(last_id==roster_id && unit && !last.empty()){kept=last;kept_scene=last_scene;kept_unit=unit;kept_full=0;}
        const int d=leaving;clear();leaving=d;
    }
    // Before update(): the unit on the page and the light of its upper screen, 0 to 256.
    void returning(uint32_t unit,int level){
        light=std::clamp(level,0,256);
        if(kept.empty() || (unit==kept_unit && (light<256 || ++kept_full<=kept_limit)))return;
        forget();
        if(last_id==plain_id && last!=last_scene)last_id=roster_id; // they dissolve, not vanish
    }
    // The Item List leaves as on the DS: the page goes down, the live roster stands behind it.
    // native: how far the game's own list has come (it covers 169 rows). The rows without windows
    // arrive a few pictures after the start, so the page catches up at the slide's own top speed,
    // and it finishes the way when the game has already closed its list.
    static constexpr int slide_step=24;
    // How far the page is from its place when the game's list is `native` rows from its own.
    static int rows_of_page(int native) { return std::min(height, native * height / 169); }
    int follow_down(int native) {
        leaving = std::min(leaving + slide_step, std::max(leaving, rows_of_page(native)));
        return leaving;
    }
    Canvas page;
    int down=0;
    void slide(){
        if(page.empty())return;
        if(down>=height){page.clear();return;}
        std::copy(page.begin(),page.end()-static_cast<ptrdiff_t>(down)*width,out.begin()+static_cast<ptrdiff_t>(down)*width);
        live_card=false;
    }
    bool slide_out(const Canvas& card,int native,int frame,const uint32_t* wide,int stride){
        if(native<=0)leaving=0;
        if(frame!=1 || native<=0 || !wide || stride<=256 || card.size()!=static_cast<size_t>(width)*height ||
           !viewer_jobs::roster_floor(wide,stride))return false;
        viewer_jobs::roster_scene(scene,wide,stride);
        page=card;down=follow_down(native);
        out=last=last_scene=scene;last_id=plain_id;use=true;live_card=false;
        slide();
        return true;
    }
    int leaving=0; // how far down the page was in the last picture
    // The Item List's way in: the page comes up over the one it was opened from, as far as the game's own list has
    // come. native: rows that one still has to go (163 at first sight, 0 in place). What stood there stays, with its
    // panels over the live roster; without such rows it is the last picture itself.
    Canvas parent,parent_scene;
    bool slide_in(const Canvas& card,int native,int frame,const uint32_t* wide,int stride){
        const size_t all=static_cast<size_t>(width)*height;
        if(native<=0 || card.size()!=all || parent.size()!=all){parent.clear();parent_scene.clear();return false;}
        out=parent;
        if(frame==1 && wide && stride>256 && parent_scene.size()==all && viewer_jobs::roster_floor(wide,stride)){
            viewer_jobs::roster_scene(scene,wide,stride);
            for(size_t i=0;i<all;++i)if(parent[i]==parent_scene[i])out[i]=scene[i];
        }
        const ptrdiff_t below=static_cast<ptrdiff_t>(rows_of_page(native))*width;
        std::copy(card.begin(),card.end()-below,out.begin()+below);
        use=true;live_card=false;
        return true;
    }
    // The same way over a battle. The field goes on behind the page and is drawn finer than a page of ours, so here the
    // page alone is drawn, on a layer over the field.
    static constexpr uint32_t clear_pixel = 0xffffffffu; // of `layer`: the field shows there
    Canvas layer;
    bool is_over_field = false; // the layer is what this picture shows of the page
    // coming, going: rows the game's list still has to come up, or has gone down. has_no_windows: the game's own list and
    // signs are not in this picture, so the page can uncover it. False: the page stands in its place, as any other.
    bool slide_over_field(const Canvas& card, int coming, int going, bool has_no_windows) {
        is_over_field = false;
        if (card.size() != static_cast<size_t>(width) * height) {
            return false;
        }
        if (coming > 0) {
            leaving = rows_of_page(coming); // after a quick B the page goes back from here
        } else if (going > 0 && (has_no_windows || leaving > 0)) {
            follow_down(going);
        } else {
            leaving = 0;
            return false;
        }
        const ptrdiff_t moved = static_cast<ptrdiff_t>(leaving) * width;
        layer.assign(card.size(), clear_pixel);
        std::copy(card.begin(), card.end() - moved, layer.begin() + moved);
        is_over_field = true;
        return true;
    }
    void reset(){clear();forget();parent.clear();parent_scene.clear();is_over_field=false;}
    void clear() {
        page.clear();
        down = leaving = 0;
        fade = Fade::together;
        use = live_card = game = false;
        bridge = fade_left = lag = 0;
        last_id = 0;
        last.clear();
        last_scene.clear();
        from.clear();
        from_scene.clear();
    }
    // The last picture's panels (its pixels that differ from the roster under it) over this frame's roster.
    void held(Canvas& o) const{
        o=scene;
        if(last.size()!=o.size() || last_scene.size()!=o.size())return;
        for(size_t i=0;i<o.size();++i)if(last[i]!=last_scene[i])o[i]=last[i];
    }
    // want: 1 a Unit Info card (`card` its picture, nullptr while it holds its parent page), 2 the plain roster, 0
    // neither. id: the card's layout (a change dissolves the panels). frame: the presentation this frame's 16:9 rows were
    // rendered with (0 the game's own, 1 card: no windows, 2 plain roster: windows kept). wide/stride: those rows.
    void update(int want,const Canvas* card,uint64_t id,int frame,const uint32_t* wide,int stride,bool between=false){
        use=live_card=game=false;
        if(!wide || stride<=256 || (card && card->size()!=static_cast<size_t>(width)*height)){reset();return;}
        if(between && !card && want!=1 && frame==1 && can_bridge() &&
           bridge<max_bridge && viewer_jobs::roster_floor(wide,stride)){
            ++bridge;
            want=1; // live units, previous panels, no touch
        }else bridge=0;
        if(want==0 && frame==0){reset();return;}
        viewer_jobs::roster_scene(scene,wide,stride);
        const bool have_last=!last.empty();
        uint64_t now=0;
        if(want!=2)forget();
        if(want==1 && card && frame==1){target=*card;now=id;lag=0;live_card=true;}
        else if(want==1 && !card && frame==1){
            if(!have_last){reset();return;}
            held(target);now=last_id;lag=0;
        }else if(want==2 && (frame==2 || (frame==1 && (!have_last || last_id==plain_id || !kept.empty())))){
            // Rows without the game's windows serve too: at the return from Item List the windows
            // only slide back in, and the card that replaces them is a few pictures away.
            target=scene;now=plain_id;lag=0;
            if(light && kept.size()==target.size()){
                const uint32_t b=static_cast<uint32_t>(light),a=256u-b;
                for(size_t i=0;i<target.size();++i)if(kept[i]!=kept_scene[i]){
                    const uint32_t p=scene[i],q=kept[i];
                    target[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                              (((p&255u)*a+(q&255u)*b)>>8);
                }
                now=last_id==plain_id && light<256?plain_id:roster_id;
            }
        }
        else if(have_last && lag<max_lag){++lag;held(target);now=last_id;}   // rows from before the switch
        else if(frame==2){target=scene;now=plain_id;}                        // a plain roster frame (windows kept)
        else{const bool wanted=want!=0;reset();game=wanted;return;}          // the game's own picture
        if(now!=last_id && last_id!=0 && have_last){
            // Two text-heavy cards cannot share a dissolve without drawing
            // labels over each other.
            fade = panel_fade(last_id, now);
            // A handoff with the same picture needs no pause in input.
            if ((fade == Fade::equipment || fade == Fade::jobs) && last == target) fade = Fade::together;
            from=last;from_scene=last_scene;fade_left=fade_frames;
        }
        out=target;
        if(fade_left>0 && from.size()==out.size() && from_scene.size()==out.size()){
            // Keep the same eight frames. Fade the old panel out first,
            // then the new panel in. Never expose an entirely empty frame.
            const int span = fade == Fade::together ? fade_frames : fade_frames / 2;
            const bool outgoing = fade_left > span;
            if(outgoing)live_card=false;
            const int remaining=outgoing?fade_left-span:fade_left;
            const uint32_t a=static_cast<uint32_t>(remaining*256/(span+1)),b=256u-a;
            const bool through_empty_panels = fade == Fade::equipment || fade == Fade::jobs;
            const Canvas* const empty = through_empty_panels ? &empty_panels.draw(target, scene) : nullptr;
            for(size_t i=0;i<out.size();++i){
                uint32_t p=from[i]!=from_scene[i]?from[i]:scene[i],q=target[i];
                constexpr uint32_t blue = 0x003051u;
                if (empty) {
                    // Moving panels also share colours. Keeping those matches leaves bright
                    // fragments of letters and icons in the middle of the fade.
                    if (fade == Fade::jobs && p == q && is_fixed_jobs_pixel(i)) continue;
                    // Beside the new page's panels this is the live scene, so uncovered units keep moving.
                    if (outgoing) q = (*empty)[i];
                    else p = (*empty)[i];
                } else if (fade == Fade::text) {
                    // The next scene can contain native menu pixels. Keep the complete outgoing picture
                    // for the first half so that none of those pixels show through it.
                    if(outgoing){
                        p=from[i];
                        q=p==from_scene[i]?p:blue;
                    }else p=q==scene[i] && from[i]==from_scene[i]?q:blue; // also what the old page had covered
                }
                if(p==q){out[i]=p;continue;}
                out[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                       (((p&255u)*a+(q&255u)*b)>>8);
            }
            --fade_left;
        }else fade_left=0;
        last=target;last_scene=scene;last_id=now;
        use=true;
        if(!page.empty()){down+=slide_step;slide();}
    }
};
// Whether the window repeats its last picture while a page's first one is not ready. Not while the Unit Menu
// opens: the roster glides to the chosen unit during that wait, and the presenter has the old panels over the
// live roster. Repeating the picture held the units for five pictures and then moved them 17 px at once
// (menu route "slots", 2162-2167). Nor on the way to the Item List: the game's portrait and HP window are still leaving,
// and a strip of them stood at the left edge for ten pictures (2458-2468). live: one of these two.
inline bool still_picture(bool holding,bool live,const Presenter& p){return holding && !(live && p.use);}
} // namespace viewer_unit_info
