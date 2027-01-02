#pragma once
#include "dev_game_language.hpp"
#include "dev_shop_cards.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_law.hpp"
#include <algorithm>
#include <array>
#include <optional>

// The MVP monument of the DS Unit Info page: it grows by one step each time the unit is MVP (record +0x14, 0 to 20) and
// stands over a plate with the word MVP ("AS" in French and Spanish). Drawn from the game's own art, never copied off its
// screen: the tiles and colours of the page's background (viewer_shop::PageBackground), put together by the game's own
// table of 21 layouts, which it keeps in memory. A layer of its own: only its pixels are set, the panel shows between them.
namespace viewer_monument {
constexpr int most=20,cols=4,rows=13,w=8*cols,h=8*rows;
constexpr int page_x=96,page_y=72;                      // where the page has it
constexpr int plate_x=98,plate_y=176,plate_w=26,plate_h=8;
constexpr int from_right=33,from_top=-3;                // its block in the roster's stats panel (rows 0-5 are empty)

struct Layouts {
    static constexpr uint32_t pointers=0x02132674;      // one address per step, 0 before the first unit page
    static constexpr size_t cells=static_cast<size_t>(cols*rows);
    std::array<uint16_t,cells*(most+1)> cell{};
    bool ok=false;
    // The table never changes: read once, and only if all of it looks like one.
    void read(const viewer_shop::Ram& r){
        if(ok || !r.p || !r.ok(pointers,4u*(most+1)))return;
        const uint32_t first=r.u32(pointers);
        if(!first || (first&1u) || !r.ok(first,static_cast<uint32_t>(2*cell.size())))return;
        for(uint32_t n=1;n<=most;++n)if(r.u32(pointers+4*n)!=first+n*2*static_cast<uint32_t>(cells))return;
        for(size_t i=0;i<cell.size();++i){
            const uint16_t e=r.u16(first+2*static_cast<uint32_t>(i));
            const int bank=e>>12;
            if(bank!=10 && bank!=12)return;
            cell[i]=e;
        }
        ok=true;
    }
};
// The empty monument is a statue on a tower, in palette bank 12. The block also repaints the rings of the page behind it.
// The statue is colour 10. The tower is colour 12, but inside the inner ring that is the ring itself. So a pixel belongs
// to the monument if it is colour 10, or colour 12 outside the ring's edge: a circle measured on the page.
constexpr int ring_centre_x = 58;
constexpr int ring_centre_y = -2;
constexpr int ring_radius = 141;

inline bool is_empty_monument(int page_column, int page_row, int colour_index) {
    const int dx = page_column - ring_centre_x;
    const int dy = page_row - ring_centre_y;
    return colour_index == 12 * 16 + 10 ||
           (colour_index == 12 * 16 + 12 && dx * dx + dy * dy >= ring_radius * ring_radius);
}
// Palette bank * 16 + colour of the block's pixel (x, y) after `count` times MVP.
inline int at(const viewer_shop::PageBackground& bg,const Layouts& l,int count,int x,int y){
    const unsigned e=l.cell[static_cast<size_t>(std::clamp(count,0,most))*Layouts::cells+static_cast<size_t>(y/8*cols+x/8)];
    const int xx=e&0x400u?7-x%8:x%8,yy=e&0x800u?7-y%8:y%8;
    const uint8_t b=bg.tiles[(e&1023u)*32u+static_cast<size_t>(yy*4+xx/2)];
    return static_cast<int>(e>>12)*16+(xx&1?b>>4:b&15);
}
// The monument's own colours are 1-10 of bank 12. The page's rings behind it are painted into the same tiles; outside the
// ring's edge the part not built yet has the inner ring's colour (12). On a panel of one colour it is all colour 10, as in
// the ring (decor::figure draws the empty monument the same way). 0 = not the monument.
inline int ink(int x,int y,int k){
    if(is_empty_monument(page_x+x,page_y+y,k))return 12*16+10;
    return k>12*16 && k<12*16+10?k:0;
}
// A colour of the art as the DS screen shows it: its 5 bits per part doubled to the screen's 6, then widened to 8.
inline uint32_t shown(uint32_t rgb){
    uint32_t v=0;
    for(int s=0;s<24;s+=8){const uint32_t six=(rgb>>(s+3)&31u)*2;v|=(six<<2|six>>4)<<s;}
    return v;
}
inline void put(viewer_shop_cards::Canvas& c,int x,int y,uint32_t rgb){
    if(x>=0 && y>=0 && x<viewer_clan::width && y<viewer_clan::height)c[static_cast<size_t>(y*viewer_clan::width+x)]=shown(rgb);
}
// The plate comes from the page background. It is ready even when the game has not set up the statue.
inline void draw_plate(viewer_shop_cards::Canvas& canvas, const viewer_law::Assets& assets,
                       dev_game_language::Language language, int x, int y) {
    const auto& bg = assets.page_bg;
    if (!bg.ok()) return;
    const auto* translation = assets.translation(language);
    const bool translated = translation && translation->mvp_plate.size() == static_cast<size_t>(plate_w * plate_h);
    for (int row = 0; row < plate_h; ++row) {
        for (int col = 0; col < plate_w; ++col) {
            const int k = translated ? translation->mvp_plate[static_cast<size_t>(row * plate_w + col)]
                                     : bg.at(plate_x + col, plate_y + row);
            put(canvas, x + col, y + row, bg.rgb[static_cast<size_t>(k)]);
        }
    }
}

// Without the table only the unbuilt statue is known. Never guess a unit's progress.
inline void draw(viewer_shop_cards::Canvas& canvas, const viewer_law::Assets& assets, const Layouts& layouts,
                 int count, dev_game_language::Language language, int x, int y,
                 std::optional<uint32_t> empty_colour = std::nullopt) {
    const auto& bg = assets.page_bg;
    if (!bg.ok()) return;
    if (layouts.ok || count == 0) {
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                const int index = layouts.ok ? at(bg, layouts, count, col, row) : bg.at(page_x + col, page_y + row);
                const int k = ink(col, row, index);
                if (!k || (!layouts.ok && k != 12 * 16 + 10)) continue;
                const auto colour = k == 12 * 16 + 10 && empty_colour ? *empty_colour : bg.rgb[static_cast<size_t>(k)];
                put(canvas, x + col, y + row, colour);
            }
        }
    }
    draw_plate(canvas, assets, language, x + plate_x - page_x, y + plate_y - page_y);
}
}
