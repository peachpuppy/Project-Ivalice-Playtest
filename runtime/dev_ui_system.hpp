#pragma once
/* Widescreen System menu > Config page (v0.4.0, owner request 2026-12-01). Pure
 * layout rules (no melonDS types), unit-tested in tests/dev_ui_system_test.cpp;
 * dev_geometry.cpp (restyle_config) applies them to the polygon list after the
 * edge move. Presentation only: the game's own pieces, texts and colours.
 *
 * The DS Config page (966-47 polygon dump, System Menu > Config, frame 2700):
 *   - the map frame (widened to the 16:9 edges by the area-map frame code);
 *   - the CONFIG MENU box (a 9-piece box, 6-px corners, at depth 11776) centred;
 *   - a help box of the same texture and palette at depth 5632, DS x 2..253, rows
 *     128..167, holding the help text for the selected row: 16x16 character cells
 *     in two rows 16 px apart (132, 148) and inline icons (the + pad, 16x16).
 * Each box's middle pieces are 2 texels spread over the box (the game draws the
 * box at any width that way), so the box can take another width with nothing
 * stretched.
 *
 * In 16:9 the help box spans the widened frame the way it spans the DS frame
 * (same inset), like the area map's location panel; its text rewraps across the
 * wider box at the game's own letter and word spacing, and sits vertically
 * centred when it needs fewer rows than the box holds ("Pressing + moves the map
 * cursor up and to the right." now fits on one row). The CONFIG MENU box stays
 * centred: it is a dialog. */
#include <algorithm>
#include <array>
#include <climits>

namespace dev_ui_system {

// Boxes in middle-256 DS pixels, inclusive (dev_ui::Card convention).
struct Box {int x0=0,y0=0,x1=-1,y1=-1;};

// The help box: one 9-piece box spanning the DS width (within 4 px of both
// edges) in the lower part of the screen, 24..64 rows high.
inline bool help_box(const Box& b){
    const int h=b.y1-b.y0+1;
    return b.x0>=0 && b.x0<=4 && b.x1>=251 && b.x1<=255 && b.y0>=96 && b.y1<=191 && h>=24 && h<=64;
}
// The page: the help box plus a dialog box of the same texture above it, inside
// the old 4:3 width (the CONFIG MENU box, DS 31..223, rows 24..104).
inline bool config_page(const Box& help,const Box& dialog){
    return help_box(help) && dialog.y1<help.y0 && dialog.x0>=4 && dialog.x1<=252 && dialog.x1-dialog.x0+1>=96;
}

// Does this piece belong to the box's text? It begins inside the box, on its rows. A character cell is 16 wide with
// empty columns at its right, so the last letter of a full line reaches past the box (the "u" of "menu" in the French
// help for the third setting); anything else must end inside.
inline bool help_piece(const Box& box,const Box& p){
    return p.y0>=box.y0 && p.y1<=box.y1 && p.x0>=box.x0 && p.x0<=box.x1 && (p.x1<=box.x1 || p.x1-p.x0+1==16);
}

// One text item in reading order: a character cell or an inline icon.
// x, y: the item's DS origin (middle-256 x, cell top row). end_adv: its advance
// when nothing follows it on its row (ink width + the screen's letter offset;
// 0 = unknown). blank: a space (draws nothing).
struct Item {int x=0,y=0,end_adv=0;bool blank=false;};
struct Flow {bool ok=false;int rows=0;};

// Rewrap `items` (reading order) into the text area origin_x .. right_x (ink
// stays left of right_x) at the DS spacing: each word keeps its letters' DS
// offsets, each gap between words its DS width (the typical gap where the DS
// broke the line), and a line break the game made while the next word still had
// room is kept. Rows are `pitch` apart, the block centred in `capacity` rows
// starting at `first_y`. Writes each item's new origin. Not ok (nothing written)
// when the text needs more rows than the box holds.
template<size_t N>
inline Flow flow_help(const Item* items,int n,int origin_x,int right_x,int first_y,int pitch,int capacity,
                      std::array<std::array<int,2>,N>& out){
    Flow f;
    if(n<=0 || n>static_cast<int>(N) || capacity<=0)return f;
    constexpr int last_advance=5;
    auto adv=[&](int i){return i+1<n && items[i+1].y==items[i].y?items[i+1].x-items[i].x:items[i].end_adv>0?items[i].end_adv:last_advance;};
    // The typical gap: the most common space advance on this screen (else 4).
    std::array<int,32> seen{};int gap=4;
    for(int i=0;i<n;++i)if(items[i].blank && i+1<n && items[i+1].y==items[i].y){const int a=adv(i);if(a>=0 && a<32)++seen[static_cast<size_t>(a)];}
    for(int a=0,best=0;a<32;++a)if(seen[static_cast<size_t>(a)]>best){best=seen[static_cast<size_t>(a)];gap=a;}
    // Words: runs of non-blank items on one row; the DS gap before each.
    struct Word {int first=0,last=0,gap=0;bool hard=false;};
    std::array<Word,N> words{};int wn=0;
    int ds_right=INT_MIN;for(int i=0;i<n;++i)if(!items[i].blank)ds_right=std::max(ds_right,items[i].x+adv(i));
    for(int i=0;i<n;){
        if(items[i].blank){++i;continue;}
        int j=i;while(j+1<n && !items[j+1].blank && items[j+1].y==items[i].y)++j;
        Word w{i,j,gap,false};
        if(wn>0){const Word& p=words[static_cast<size_t>(wn-1)];
            if(items[p.last].y==items[i].y)w.gap=items[i].x-(items[p.last].x+adv(p.last));}
        words[static_cast<size_t>(wn++)]=w;
        i=j+1;
    }
    auto width=[&](const Word& w){return items[w.last].x-items[w.first].x+adv(w.last);};
    for(int k=1;k<wn;++k){
        const Word& p=words[static_cast<size_t>(k-1)];Word& w=words[static_cast<size_t>(k)];
        if(items[w.first].y==items[p.last].y)continue;
        w.hard=items[p.last].x+adv(p.last)+gap+width(w)<=ds_right; // the game broke a line that still had room
    }
    std::array<int,N> row_of{};std::array<int,N> x_of{};
    int row=0,x=origin_x;
    for(int k=0;k<wn;++k){
        const Word& w=words[static_cast<size_t>(k)];
        const int ww=width(w);
        if(k>0){
            if(w.hard || x+w.gap+ww>right_x){++row;x=origin_x;}
            else x+=w.gap;
        }
        for(int i=w.first;i<=w.last;++i){row_of[static_cast<size_t>(i)]=row;x_of[static_cast<size_t>(i)]=x+items[i].x-items[w.first].x;}
        x+=ww;
    }
    const int rows=wn>0?row+1:0;
    if(rows>capacity)return f;
    // Blanks: parked at the end of the item before them (they draw nothing).
    for(int i=0;i<n;++i)if(items[i].blank){
        int r=0,px=origin_x;
        for(int j=i-1;j>=0;--j)if(!items[j].blank){r=row_of[static_cast<size_t>(j)];px=x_of[static_cast<size_t>(j)]+adv(j);break;}
        row_of[static_cast<size_t>(i)]=r;x_of[static_cast<size_t>(i)]=px;
    }
    const int top=first_y+(capacity-rows)*pitch/2;
    for(int i=0;i<n;++i)out[static_cast<size_t>(i)]={x_of[static_cast<size_t>(i)],top+row_of[static_cast<size_t>(i)]*pitch};
    f.ok=true;f.rows=rows;
    return f;
}

// Save / Load pages (owner choice A, 2026-12-01): the "Select a slot to save data." /
// "Select data to load." header bar is a 9-piece box at the top (966-22 dump, frame 2450:
// DS x 4..252, rows 5..24, 8-px caps; each piece at its own depth). In 16:9 it spans the
// width with the same inset (wide_help_box); its text stays centred, the slot cards stay
// where the game draws them (the play-screen scale), the backdrop gradient stays full width.
inline bool header_bar(const Box& b){
    const int h=b.y1-b.y0+1;
    return b.x0>=2 && b.x0<=6 && b.x1>=250 && b.x1<=254 && b.y0<=8 && b.y1<=32 && h>=12 && h<=28;
}

// The help box in 16:9: its left edge keeps its DS inset from the frame's left
// edge, its right edge mirrors it (the frame spans the whole 16:9 width).
// `extra`: side width in DS px. Returns the new box (middle-256, inclusive).
inline Box wide_help_box(const Box& ds,int extra){
    Box b=ds;b.x0=ds.x0-extra;b.x1=255+extra-ds.x0;
    return b;
}
// The text area inside a box whose text starts `inset` px from its left edge.
inline int text_origin(const Box& b,int inset){return b.x0+inset;}
inline int text_right(const Box& b,int inset){return b.x1+1-inset;}
// Rows the box holds: its height less the text's top inset at both ends, per pitch.
inline int capacity(const Box& b,int top_inset,int pitch){return pitch>0?std::max(1,(b.y1-b.y0+1-2*top_inset)/pitch):1;}

} // namespace dev_ui_system
