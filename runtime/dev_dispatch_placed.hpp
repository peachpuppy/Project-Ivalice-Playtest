#pragma once
// v0.4.7 (owner, Dec 21: "Yes, build it"): the Dispatch pages with units placed.
// The roster grows with every unit placed (152 columns with nobody, 231 with three),
// so both pages here hold the DS panel's whole well: every column inside its own
// border. One card width serves every roster, and nothing is ever trimmed.
//
// The viewer also has the 3-D picture without the game's windows (`board`). A pixel
// of the lower screen that differs from it belongs to a window, a button, a portrait
// or the crystal, and each of those is moved as the game draws it, also while it
// slides. Nothing is recognised by its colour, and a piece with no place in the
// layout refuses the picture instead of disappearing.
#include "dev_dispatch_board.hpp"
#include "dev_game_language.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_dispatch {
constexpr int well_x=4,well_width=248;       // the roster inside the DS panel's border
constexpr int placed_card_x=130,placed_card_y=65,placed_card_w=254,placed_card_h=107;
// Low enough that the crystal over a unit on the back tile clears the banner.
constexpr int placed_field_dx=-47,placed_field_dy=6;
constexpr int placed_field_left=1,placed_field_right=128; // canvas columns between the edge and the card
constexpr int portrait_right=92;             // the widest of the game's portraits ends at column 91
constexpr int plate_top=144;                 // name and HP plate, with the A/B/R buttons on it

inline bool solid(uint32_t p){               // a tile, a unit, the crystal: not floor, light or shadow
    const unsigned g=p>>8&255,b=p&255;
    // Lit or not, the floor's green stays below 2.2 times its blue; a green unit's does not.
    return !(g>(p>>16) && g>b && b>=28 && b<=140 && 2*g<=5*b);
}
// Everything the well shows is copied, so only its frame has to be the ordinary one. While
// the roster slides, its outermost unit stands on the frame (a unit placed, 10654-10657): up to
// four columns of one unit on each side, in its 32-row cell (27 rows drawn at 10656, 105 of the
// 384 pixels). A fading screen changes the whole frame.
inline bool whole_well(const uint32_t* upper){
    for(int side:{0,252}){
        int unit=0;
        for(int y=91;y<187;++y)for(int x=side;x<side+4;++x)unit+=!parchment(px(upper,x,y));
        if(unit>4*32)return false;
    }
    return empty_well(upper);
}
// edge: the width of our own frame. The unit on the DS frame stands on ours as well.
inline void put_well(Canvas& c,const uint32_t* upper,int x,int y,int edge){
    for(int j=0;j<96;++j)for(int i=0;i<edge;++i)for(int n:{well_x-1-i,well_x+well_width+i}){
        const auto p=px(upper,n,91+j);
        if(!parchment(p))picture_limits::set_page_pixel(c,x+n-well_x,y+j,p);
    }
    for(int j=0;j<101;++j)for(int i=0;i<well_width;++i){
        auto p=px(upper,well_x+i,91+j);
        if(j>=97 && p==0xebc369)p=0xebd38a;  // the panel's own lower border
        picture_limits::set_page_pixel(c,x+i,y+j,p);
    }
    // The DS cuts the page markers at the screen edge: close them with their dark line.
    for(int i=0;i<well_width;++i)
        if(pip(px(upper,well_x+i,191)))c[size_t(y+101)*viewer_clan::width+x+i]=0x102828;
}
inline void put_heading(Canvas& c,const uint32_t* upper,int x,int y,int w){
    viewer_clan::rounded(c,x,y,w,30,4,0x966138);
    viewer_clan::rounded(c,x+1,y+1,w-2,28,3,0xedd58f);
    copy(c,upper,{0,0,123,26},x+4,y+2);
}
// A blank column between the title and the figures. The two text rows are separate:
// a title of 119 pixels (the longest) ends below the RANK label.
inline int blank_column(const uint32_t* l,int first,int last,int y0,int y1){
    for(int x=last;x>=first;--x){
        bool blank=true;
        for(int y=y0;y<y1 && blank;++y)for(int i=-1;i<=1 && blank;++i){
            const auto p=px(l,x,y),q=px(l,x+i,y);
            for(int s:{0,8,16})blank&=std::abs(int(q>>s&255)-int(p>>s&255))<=8;
        }
        if(blank)return x;
    }
    return -1;
}
struct Split {int upper=-1,lower=-1;bool ok()const{return upper>=0 && lower>=0;}int at(int y)const{return y<16?upper:lower;}};
inline Split header_columns(const uint32_t* l){
    const int whole=split_header(l);
    if(whole>=0)return {whole,whole};
    return {blank_column(l,100,142,0,16),blank_column(l,112,147,16,31)};
}
// Is `board` this frame's picture? While the screen fades, or before the first
// one arrives, the field beside the units does not match it. Several places, because
// the strips of further destinations can cover both bands; they end at column 244.
inline bool same_field(const uint32_t* l,const uint32_t* b,Rect window={}){
    for(int top:{96,136}){
        int equal=0,all=0;
        for(int y=top;y<top+22;y+=2)for(int x=196;x<250;x+=3){
            if(window.w && window.contains(x,y))continue;
            ++all;equal+=px(l,x,y)==px(b,x,y);
        }
        if(all>20 && equal*10>=all*9)return true;
    }
    int equal=0,all=0;
    for(int y=66;y<plate_top;y+=2)for(int x=246;x<254;x+=2){++all;equal+=px(l,x,y)==px(b,x,y);}
    return equal*10>=all*9;
}
struct Extent {
    int x0=256,x1=-1,y0=192,y1=-1;
    bool within(Rect r)const{return x1>=0 && x0>=r.x && x1<r.x+r.w && y0>=r.y && y1<r.y+r.h;}
};
inline Extent board_extent(const uint32_t* b){
    Extent e;
    for(int y=66;y<160;++y)for(int x=0;x<256;++x)if(solid(px(b,x,y))){
        e.x0=std::min(e.x0,x);e.x1=std::max(e.x1,x);e.y0=std::min(e.y0,y);e.y1=std::max(e.y1,y);
    }
    return e;
}
// The crystal over a unit on a back tile reaches up to the banner. Its columns are
// known from the rows right below the banner, where nothing else is drawn.
struct Crystal {
    int x0=256,x1=-1;
    bool high()const{return x1>=0;}
    bool covers(int x)const{return high() && x>=x0-6 && x<=x1+6;}
};
// What this page remembers: the destination banner without a portrait's ears or the
// crystal over it, and where the board stands. The banner is compared with every
// picture before it is used, so it may outlive the scene (Equip Units and back).
// The tallest portraits reach two rows into the header as well.
struct Banner {
    static constexpr int top=28;
    Canvas rows;                             // native rows 28-65
    std::vector<uint8_t> own;                // 1: the banner's own pixel, 0: the field behind it
    int dx=placed_field_dx;                  // a wider formation stands further left
    void leave(){dx=placed_field_dx;}
    uint32_t at(int x,int y)const{return rows[size_t(y-top)*256+x];}
    bool is_banner(int x,int y)const{return own[size_t(y-top)*256+x]!=0;}
    bool rests(const uint32_t* l,const Crystal& gem)const{ // the same banner, at the same place
        if(rows.empty())return false;
        for(int y=36;y<62;++y)for(int x=portrait_right;x<220;++x)
            if(!gem.covers(x) && px(l,x,y)!=at(x,y))return false;
        return true;
    }
    // A portrait that reaches the banner crosses the floor right below it.
    // over(x,y): the pixel belongs to something in front of the floor that is not the open question.
    template<class F>static bool covered(F over){
        for(int y=64;y<70;++y)for(int x=0;x<portrait_right;++x)if(over(x,y))return true;
        return false;
    }
    void keep(const uint32_t* l,const uint32_t* b){
        rows.resize(size_t(66-top)*256);
        // Colours only: the live screen has 0xff in the top byte, and px() leaves that out.
        for(size_t i=0;i<rows.size();++i)rows[i]=l[size_t(top)*256+i]&0xffffffu;
        own.resize(rows.size());
        for(size_t i=0;i<rows.size();++i)own[i]=rows[i]!=(b[top*256+i]&0xffffff);
    }
};
// The board in front, the portrait behind it: no tile, unit or crystal is covered.
inline bool draw_placement(Canvas& c,Layout& hits,const uint32_t* u,const uint32_t* l,const uint32_t* b,
                           Banner& banner,Rect box={},bool* refused=nullptr){
    hits.pieces.clear();
    if(refused)*refused=false;
    if(!u || !l || !b || !same_field(l,b,box))return false;
    const auto refuse=[&]{if(refused)*refused=true;return false;};
    const Split split=header_columns(l);
    const Extent units=board_extent(b);
    if(!whole_well(u) || !fits_heading(u) || !split.ok() || units.x1<0 || units.y0<70)return refuse();
    // The board keeps clear of the canvas edge and of the roster card. The tiles set
    // its place, so it stays there while units come and go.
    const int dx=std::min(banner.dx,placed_field_right-units.x1);
    if(units.x0+dx<placed_field_left)return refuse();
    banner.dx=dx;
    const auto window=[&](int x,int y){return box.w && x>=box.x-2 && x<box.x+box.w+2 && y>=box.y-2 && y<box.y+box.h+2;};
    const auto over=[&](int x,int y){return px(l,x,y)!=px(b,x,y) && !window(x,y);};
    const bool ears=Banner::covered(over);
    Crystal gem;
    for(int y=66;y<70;++y)for(int x=portrait_right;x<185;++x)if(over(x,y)){gem.x0=std::min(gem.x0,x);gem.x1=std::max(gem.x1,x);}
    if(!ears && !box.w && !gem.high())banner.keep(l,b);
    const bool rests=(ears || box.w || gem.high()) && banner.rests(l,gem);
    if((ears || gem.high()) && !rests)return refuse(); // no picture of the banner behind them
    // Only another destination's strip stands here. Both DS screens show it.
    for(int y=66;y<plate_top;++y)for(int x=185;x<256;++x)if(over(x,y))return refuse();
    c.resize(size_t(viewer_clan::width)*viewer_clan::height);
    const auto put=[&](int x,int y,uint32_t p){
        if(x>=0 && y>=0 && x<viewer_clan::width && y<viewer_clan::height)c[size_t(y)*viewer_clan::width+x]=p&0xffffffu;
    };
    for(int y=0;y<viewer_clan::height;++y){
        int sy=y-placed_field_dy;
        const bool field=sy>=70 && sy<160;
        if(sy<70)sy=70+(sy-70+96)%32;
        if(sy>=160)sy=128+(sy-128)%32;
        for(int x=0;x<viewer_clan::width;++x){
            const int sx=x-dx;
            put(x,y,px(b,field && x<placed_card_x?sx:sx%32,sy));
        }
    }
    for(int y=0;y<32;++y)for(int x=0;x<viewer_clan::width;++x){
        const int k=split.at(y),sx=x<k?x:x<k+128?k:x-128;
        put(x,y,ears && sx<portrait_right && y>=Banner::top?banner.at(sx,y):px(l,sx,y));
    }
    // The kept banner stands in only where something is in front of it.
    const auto behind=[&](int x,int y){return rests && ((ears && x<portrait_right) || gem.covers(x) || window(x,y));};
    for(int y=32;y<66;++y)for(int x=0;x<222;++x){
        const bool kept=behind(x,y);
        if(kept?banner.is_banner(x,y):over(x,y))put(x-27,y,kept?banner.at(x,y):px(l,x,y));
    }
    for(int y=Banner::top;y<192;++y)for(int x=0;x<(y<plate_top?portrait_right:128);++x)
        if(over(x,y) && (y>=66 || (ears && px(l,x,y)!=banner.at(x,y))))put(x,y+24,px(l,x,y));
    for(int y=66;y<160;++y)for(int x=placed_field_left-dx;x<placed_card_x-dx;++x){
        const bool crystal=x>=portrait_right && y<plate_top && over(x,y);
        if(crystal || solid(px(b,x,y)))put(x+dx,y+placed_field_dy,crystal?px(l,x,y):px(b,x,y));
    }
    // The crystal is one piece: what of it stands over the banner moves with the board too.
    if(gem.high())for(int y=34;y<66;++y)for(int x=std::max(portrait_right,gem.x0-6);x<=gem.x1+6;++x)
        if(over(x,y) && !(banner.is_banner(x,y) && px(l,x,y)==banner.at(x,y)))put(x+dx,y+placed_field_dy,px(l,x,y));
    // A wide window begins right below this button. The two rows of air above it can already be the button's.
    constexpr int button_left = 223;
    const auto is_button = [&](int x, int y) { return y < box.y ? px(l, x, y) != px(b, x, y) : over(x, y); };
    for(int y=40;y<66;++y)for(int x=button_left;x<256;++x)if(is_button(x,y))put(x+128,y-6,px(l,x,y));
    for(int y=plate_top;y<192;++y)for(int x=128;x<256;++x)if(over(x,y))put(x+128,y+24,px(l,x,y));
    put_heading(c,u,197,33,130);
    viewer_clan::rounded(c,placed_card_x,placed_card_y,placed_card_w,placed_card_h,4,0x53372b);
    viewer_clan::rounded(c,placed_card_x+1,placed_card_y+1,placed_card_w-2,placed_card_h-2,3,0xa88455);
    viewer_clan::rounded(c,placed_card_x+2,placed_card_y+2,placed_card_w-4,placed_card_h-4,2,0xebd38a);
    put_well(c,u,placed_card_x+3,placed_card_y+3,3);
    if(!box.w){
        hits.map({34,32,188,34},7,32);
        hits.map({-dx,70,placed_card_x,90},0,70+placed_field_dy);
        hits.map({223,44,33,20},351,38);
        hits.map({0,160,128,32},0,184);
        hits.map({128,160,128,32},256,184);
    }else{
        // The game's own window over the board, as on the DS, also while it opens.
        const int window_dx=2-box.x,window_dy=68-box.y;
        // The banner's last row and the foot of the button beside it reach into the window's margin.
        const auto is_of_page = [&](int x, int y) {
            if (y >= 66) {
                return false;
            }
            if (y < box.y && x >= button_left) {
                return true;
            }
            return rests ? banner.is_banner(x, y) && px(l, x, y) == banner.at(x, y) : y < box.y;
        };
        for (int y = std::max(0, box.y - 2); y < std::min(192, box.y + box.h + 2); ++y) {
            for (int x = std::max(0, box.x - 2); x < std::min(256, box.x + box.w + 2); ++x) {
                if (px(l, x, y) != px(b, x, y) && !is_of_page(x, y)) {
                    put(x + window_dx, y + window_dy, px(l, x, y));
                }
            }
        }
        hits.map(box,2,68);
    }
    return true;
}

// ---- the leader page, with a party or without ----
enum class Talk {none,question,tip,message}; // message: words in the bar, nothing to answer
constexpr int party_strip_y=72,party_strip_h=21;
// The Dispatch strip at rest: its orange fills the row it belongs to.
inline bool strip_rests(const uint32_t* l){
    for(int y:{party_strip_y+2,party_strip_y+party_strip_h-4}){
        int orange=0;
        for(int x=18;x<243;++x){const auto p=px(l,x,y);orange+=(p>>16)>200 && (p>>8&255)>80 && (p&255)<90;}
        if(orange<190)return false;
    }
    return true;
}
inline int banner_row(const uint32_t* l){    // the destination strip's first continuous row, or -1 on its way up
    for(int y=33;y<=42;++y){
        int filled=0;
        for(int x=28;x<232;++x){const auto p=px(l,x,y);filled+=(p>>16)>=(p>>8&255);}
        if(filled>190)return y;
    }
    return -1;
}
// Where the Dispatch strip of a confirmed party stands on our page.
enum class StripPlace {
    in_card,    // shortened, above the board
    bottom_row, // as wide as on the DS, beside Back; the card belongs to the board alone
};

// The card has room for the first 106 columns of the strip and for its last 10.
constexpr int strip_first_left_out = 123;
constexpr int strip_first_of_right_end = 235;

// Can the strip be shortened for the card without losing a word or an arrow? `lower`: the page at rest.
inline bool shortened_strip_is_whole(const uint32_t* lower) {
    for (int y = party_strip_y; y < party_strip_y + party_strip_h; ++y) {
        for (int x = strip_first_left_out; x < strip_first_of_right_end; ++x) {
            if (px(lower, x, y) != px(lower, strip_first_left_out - 1, y)) return false;
        }
    }
    return true;
}

// "Dispatch" fits into the card, "Enviar expedición" and "Envoyer la délégation" do not. This is only for the pictures
// in which the strip still rises and cannot be read: without it the board would jump when the strip has arrived.
inline StripPlace usual_strip_place(dev_game_language::Language language) {
    return language == dev_game_language::Language::english ? StripPlace::in_card : StripPlace::bottom_row;
}

// The last lower picture of this page with no window over it. A question hides part of
// the banner and of the strip; those pixels come from here, the rest stays live.
struct Uncovered {
    static constexpr int arrival=20;         // the strip rises in 9 pictures
    Canvas lower;
    Canvas field;                            // the same picture without windows, buttons and panels
    KeptBackButton back;
    int late=0;                              // pictures without a strip at rest
    StripPlace strip = StripPlace::in_card;
    bool strip_is_decided = false; // by the strip at rest, once for the whole visit of the page
    void clear(){lower.clear();field.clear();back.clear();late=0;strip_is_decided=false;}
    bool ready()const{return !lower.empty();}

    void expect_strip(StripPlace usual) {
        if (!strip_is_decided) strip = usual;
    }
    void remember_page(const uint32_t* page_at_rest, const uint32_t* its_field) {
        lower.assign(page_at_rest, page_at_rest + 256 * 192);
        field.assign(its_field, its_field + 256 * 192);
    }
    void remember_with_strip(const uint32_t* page_at_rest, const uint32_t* its_field) {
        remember_page(page_at_rest, its_field);
        if (strip_is_decided) return;
        strip = shortened_strip_is_whole(page_at_rest) ? StripPlace::in_card : StripPlace::bottom_row;
        strip_is_decided = true;
    }

    // For a saved state (dev_page_resume.hpp): three numbers, both pictures, and the Back button if it is known.
    static constexpr size_t screen = 256 * 192;
    void save(std::vector<uint32_t>& words) const {
        words.push_back(static_cast<uint32_t>(late));
        words.push_back(strip == StripPlace::in_card);
        words.push_back(strip_is_decided);
        for (const Canvas* part : {&lower, &field, &back.pixels}) words.insert(words.end(), part->begin(), part->end());
    }
    void load(const std::vector<uint32_t>& words) {
        constexpr size_t numbers = 3, button = BackButton::rows * BackButton::width;
        const size_t pictures = numbers + 2 * screen;
        if (words.size() != pictures && words.size() != pictures + button) return;
        late = static_cast<int>(words[0]);
        strip = words[1] ? StripPlace::in_card : StripPlace::bottom_row;
        strip_is_decided = words[2] != 0;
        const auto first = words.begin() + numbers;
        lower.assign(first, first + screen);
        field.assign(first + screen, first + 2 * screen);
        back.pixels.assign(first + 2 * screen, words.end());
    }
};

// The whole strip with its dark frame on the DS screen, and its place on our page, in the row of Back.
constexpr Rect full_strip{17, party_strip_y, 228, party_strip_h + 1};
// Where a question or a message stands on the finished party page.
constexpr Rect party_bar{5, 172, 374, 41};
constexpr int full_strip_x = 6;
constexpr int full_strip_y = 181;

// `page_at_rest`: null while the strip rises for the first time. Its place is kept then.
inline void draw_full_strip(Canvas& canvas, const uint32_t* page_at_rest) {
    if (!page_at_rest) {
        constexpr uint32_t frame = 0x1c0c0c, orange = 0xff8600;
        viewer_clan::rounded(canvas, full_strip_x, full_strip_y, full_strip.w, full_strip.h, 4, frame);
        viewer_clan::rounded(canvas, full_strip_x + 1, full_strip_y + 1, full_strip.w - 2, full_strip.h - 2, 3, orange);
        return;
    }
    for (int y = 0; y < full_strip.h; ++y) {
        for (int x = 0; x < full_strip.w; ++x) {
            const uint32_t pixel = px(page_at_rest, full_strip.x + x, full_strip.y + y);
            if (floor_like(pixel)) continue; // the field shows around the rounded corner
            canvas[size_t(full_strip_y + y) * viewer_clan::width + full_strip_x + x] = pixel & 0xffffffu;
        }
    }
}

// The destination's panel with the party's leader in it, and its place on our page.
constexpr int destination_left = 9, destination_width = 236, destination_height = 32; // on the DS screen
constexpr int destination_page_x = 6, destination_page_y = destination_panel.y;
constexpr int leader_right = 60;     // the leader stands left of this column, the panel's words right of it
constexpr int heading_last_row = 31; // the panel of the quest's name ends here, close above
constexpr int heading_plain_row = 30; // from here on that panel has only its frame, no letters
constexpr int heading_letters_end = 28; // on our page: the last row of the letters of the quest's name

// On our page the panels stand closer together, so tall ears reach the letters above them. A letter stays in front:
// it is cream with a dark rim, the paper behind it is neither.
inline bool is_heading_letter(uint32_t colour) {
    const uint32_t red = colour >> 16 & 255, blue = colour & 255;
    return red < 0x58 || blue > 0x90;
}

// The game mixes the outline's soft corners with the green field behind them. Gives the same mixture of the outline and
// our page. Any other pixel comes back as it is.
inline uint32_t outline_on_page(uint32_t pixel, uint32_t field, uint32_t page) {
    const auto channel = [](uint32_t colour, int shift) { return int(colour >> shift & 255); };
    constexpr int green = 8, tolerance = 10;
    const int outline_green = channel(destination_outline, green);
    const int whole = channel(field, green) - outline_green;
    const int part = channel(pixel, green) - outline_green; // how much of the field shows through
    if (part <= 0 || part >= whole) return pixel;
    const auto mix_with = [&](uint32_t behind) {
        uint32_t mixed = 0;
        for (const int shift : {16, green, 0}) {
            const int outline = channel(destination_outline, shift);
            mixed |= uint32_t(outline + (channel(behind, shift) - outline) * part / whole) << shift;
        }
        return mixed;
    };
    return viewer_hud::close_to(pixel, mix_with(field), tolerance) ? mix_with(page) : pixel;
}

// Copies the panel. Round its corners the field shows, and that is left out. The leader can be taller than the panel:
// his head then stands over the field above it, sometimes even over the frame of the quest's name, and comes along.
// The leader's own colours can be those of the field, so what belongs to the field is told by comparing with the
// picture without panels, never by colour.
// `page_at` and `field_at` give the pixel of the DS screen with and without the panels.
template <class PageAt, class FieldAt>
inline void draw_destination(Canvas& canvas, int panel_top, PageAt page_at, FieldAt field_at) {
    const auto is_part = [&](int x, int y) {
        if (y <= heading_last_row) return x < leader_right && !viewer_hud::close_to(page_at(x, y), page_at(leader_right, y), 8);
        const bool may_hold_part = y >= panel_top || x < leader_right;
        return may_hold_part && ((page_at(x, y) ^ field_at(x, y)) & 0xffffffu) != 0;
    };
    constexpr int first_column = destination_left + destination_panel.x - destination_page_x;
    constexpr int last_column = first_column + destination_panel.w - 1;
    constexpr int corner_size = 10; // the round corner, below left; the others are one pixel
    const auto is_soft_edge = [&](int x, int y) {
        const bool in_round_corner = x < first_column + corner_size && y >= panel_top + destination_height - corner_size;
        return y >= panel_top && (in_round_corner || x == first_column || x == last_column);
    };
    for (int y = heading_plain_row; y < panel_top + destination_height; ++y) {
        const int page_y = destination_page_y + y - panel_top;
        for (int x = destination_left; x < destination_left + destination_width; ++x) {
            if (!is_part(x, y)) continue;
            const int page_x = destination_page_x + x - destination_left;
            uint32_t& page = canvas[size_t(page_y) * viewer_clan::width + page_x];
            if (page_y <= heading_letters_end && is_heading_letter(page)) continue;
            page = is_soft_edge(x, y) ? outline_on_page(page_at(x, y), field_at(x, y), page) : page_at(x, y);
            page &= 0xffffffu;
        }
    }
}

// How many columns of `area` its words fill, counted from the left. `ground`: the colour behind them.
inline int width_of_words(const uint32_t* lower, Rect area, uint32_t ground) {
    int width = 0;
    for (int y = 0; y < area.h; ++y) {
        for (int x = width; x < area.w; ++x) {
            if (!viewer_hud::close_to(px(lower, area.x + x, area.y + y), ground, 8)) width = x + 1;
        }
    }
    return width;
}

// The question and its two answers stand side by side in the bar, the answers next to Back. A long answer ("He cambiado
// de idea.") begins further left. False: the two would meet.
inline bool draw_question(Canvas& canvas, Layout& hits, const uint32_t* lower, Rect window) {
    constexpr int question_x = 31, question_y = 183;
    constexpr int answers_x = 237, answers_y = 177, answers_room = 92;
    constexpr int air_before_back = 4, air_between = 8;
    const uint32_t ground = px(lower, window.x + 4, window.y + 5);
    // The whole height of the line: the accent on a capital letter reaches up to the window's frame.
    const Rect question{window.x + 4, window.y + 4, std::min(window.w - 8, answers_x - question_x), 18};
    Rect answers{window.x + 5, window.y + 22, window.w - 10, 32};

    const int needed = width_of_words(lower, answers, ground);
    const int to_left = needed > answers_room ? needed - answers_room + air_before_back : 0;
    if (to_left) {
        const int question_end = question_x + width_of_words(lower, question, ground);
        if (question_end + air_between > answers_x - to_left) return false;
    }
    answers.w = std::min(answers.w, std::max(needed, answers_room));
    copy(canvas, lower, question, question_x, question_y);
    lower_piece(canvas, hits, lower, answers, answers_x - to_left, answers_y);
    return true;
}

// assembled: a party is confirmed and the Dispatch strip belongs to the page (clean.strip says where). Without one, or
// with the strip in the bottom row, the board stands alone in its card. The roster is whole in both; the enlarged
// board of the first visit's instructions leaves it 180 columns, too few as soon as units stand on both sides of the
// first one.
// complete: gets the places of the parts that the game brings in after the page, as far as they have arrived.
inline bool draw_party(Canvas& c,Layout& hits,const uint32_t* u,const uint32_t* l,const uint32_t* b,
                       Uncovered& clean,Talk talk=Talk::none,Rect w={},bool* refused=nullptr,bool assembled=true,
                       std::vector<Rect>* complete=nullptr){
    using viewer_clan::rounded;
    hits.pieces.clear();
    if(refused)*refused=false;
    if(!u || !l || !b)return false;
    if(talk==Talk::none && !same_field(l,b))return false;
    if(!assembled && talk==Talk::tip)return false; // the first visit's instructions have their own card
    const bool rests=!assembled || strip_rests(l);
    if(talk==Talk::none && assembled){
        clean.late=rests?0:clean.late+1;
        if(rests && banner_row(l)>=0)clean.remember_with_strip(l,b);
    }else if(talk==Talk::none && banner_row(l)>=0){
        clean.remember_page(l,b);
    }
    const auto refuse=[&]{if(refused)*refused=true;return false;};
    const bool strip_in_card = assembled && clean.strip == StripPlace::in_card;
    const bool strip_in_bottom_row = assembled && !strip_in_card;
    const Split split=header_columns(l);
    const Extent units=board_extent(b);
    const Rect crop{units.x1>192?units.x1-115:units.x1>=0 && units.x0<77?units.x0:77,
                    strip_in_card?74:66,116,strip_in_card?79:102};
    if(!whole_well(u) || !fits_heading(u) || !split.ok() || !units.within(crop))return refuse();
    if(talk!=Talk::none && !clean.ready())return refuse();
    if(talk==Talk::question && w.w>215)return refuse(); // its line would reach the answers
    const uint32_t* k=clean.ready()?clean.lower.data():nullptr;
    if (k && strip_in_card && !shortened_strip_is_whole(k)) return refuse();
    // Another destination in the strip's own row, or a strip that never arrives.
    if(talk==Talk::none && !rests){
        int brown=0;
        for(int y=party_strip_y+6;y<party_strip_y+party_strip_h;++y)for(int x=17;x<244;++x){
            const auto p=px(l,x,y);
            brown+=(p>>16)>(p>>8&255)+60 && (p>>8&255)<100;
        }
        if(brown>1200 || clean.late>Uncovered::arrival)return refuse();
    }
    // A second destination, or anything else below the strip, has no place here.
    if(talk==Talk::none && (assembled?k!=nullptr:banner_row(l)>=0) && rests)
        for(int y=assembled?party_strip_y+party_strip_h+3:72;y<172;++y){
            int other=0;
            for(int x=0;x<256;++x)other+=(x<crop.x || x>=crop.x+crop.w) && px(l,x,y)!=px(b,x,y);
            if(other>=20)return refuse();
        }
    // An instruction dims everything behind it, and nothing there moves.
    const bool tip=talk==Talk::tip;
    const auto covered=[&](int x,int y){return w.w && x>=w.x-3 && x<w.x+w.w+3 && y>=w.y-3 && y<w.y+w.h+3;};
    const auto live=[&](int x,int y){return tip || covered(x,y)?px(k,x,y):px(l,x,y);};
    viewer_clan::system_paper(nullptr,c);
    const auto put=[&](int x,int y,uint32_t p){picture_limits::set_page_pixel(c,x,y,p&0xffffffu);};
    viewer_clan::card(c,1,0,382,216);
    rounded(c,5,3,374,29,5,0x753421);
    rounded(c,6,4,372,27,4,0xa55232);
    for(int y=3;y<=29;++y)for(int x=5;x<374-viewer_clan::rounded_inset(y-3,27,4);++x){
        const int s=split.at(y);
        put(5+x,1+y,live(x<s?x:x<s+118?s:x-118,y));
    }
    // The tab over the header. Below its left corner stands the header's own dark edge, which our wider header does not have.
    constexpr int below_tab_corner = 15, header_edge = 4;
    for (int y = 0; y < 19; ++y) {
        for (int x = y < below_tab_corner ? 0 : header_edge + 1; x < 89; ++x) {
            const uint32_t pixel = live(x, y);
            const bool is_inside_tab = x >= 7 && x < 77 && y >= 2 && y < below_tab_corner;
            if (is_inside_tab || !floor_like(pixel)) {
                put(5 + x, 1 + y, pixel);
            }
        }
    }
    const int row=banner_row(tip?k:l);
    // On its way in or out the destination has no place on our page: it fades in and out as a whole (`complete` below).
    if (row >= 0) {
        const auto field_at = [&](int x, int y) {
            return tip || covered(x, y) ? px(clean.field.data(), x, y) : px(b, x, y);
        };
        draw_destination(c, row, live, field_at);
    }
    put_heading(c,u,247,33,132);
    constexpr int top=65,height=106,left=7,wide=116;
    for(const Rect r:{Rect{5,top,120,height},Rect{127,top,252,height}}){
        rounded(c,r.x,r.y,r.w,r.h,5,0x69432a);
        rounded(c,r.x+1,r.y+1,r.w-2,r.h-2,4,0xae8754);
    }
    rounded(c,129,top+2,248,102,3,0xebd38a);
    put_well(c,u,129,top+2,2);
    // The strip on top if it fits there, the board under it.
    const int below=strip_in_card?23:0;
    for(int j=0;j<102-below;++j){
        const int in=viewer_clan::rounded_inset(j+below,102,3);
        for(int i=in;i<wide-in;++i)put(left+i,top+2+below+j,px(b,crop.x+i,crop.y+j));
    }
    if(strip_in_card)for(int j=0;j<party_strip_h;++j)for(int i=0;i<wide;++i){
        const int x=i<wide-10?17+i:245-wide+i;
        const auto p=k?px(k,x,party_strip_y+j):0xff8600u;
        if(!floor_like(p))put(left+i,top+2+j,p);
    }
    const int back=182;
    if(talk==Talk::none){
        if(strip_in_bottom_row)draw_full_strip(c,k);
    }else{ // the bar covers the whole row, the strip as well
        rounded(c,party_bar.x,party_bar.y,party_bar.w,party_bar.h,5,0x421b15);
        rounded(c,6,173,372,39,4,0xbd6a44);
        rounded(c,7,174,370,37,3,px(l,w.x+4,w.y+5));
    }
    if(talk==Talk::question){
        if (!draw_question(c, hits, l, w)) {
            hits.pieces.clear();
            return refuse();
        }
    }else if(talk==Talk::tip || talk==Talk::message){
        if (talk == Talk::message) {
            // A tap anywhere on the game's lower screen closes a message, so a click anywhere on our page does too:
            // half of our page's size, doubled. What is drawn after this keeps its own place.
            constexpr Rect half_page{0, 0, viewer_clan::width / 2, viewer_clan::height / 2};
            hits.map(half_page, 0, 0, 2);
        }
        if (!draw_instruction(c, hits, l, w, instruction_end_before_back)) {
            hits.pieces.clear();
            return refuse();
        }
    }
    // Back, with its cut right end closed as on the page without a party.
    const bool back_rests = row >= 0 && !tip && BackButton::is_at_rest(live);
    if (back_rests) clean.back.remember(live);
    if (clean.back.is_known()) BackButton::draw(clean.back, put, 332, back);
    if (complete) {
        constexpr Rect strip_card_place{left, top + 2, wide, party_strip_h};
        constexpr Rect strip_row_place{full_strip_x, full_strip_y, full_strip.w, full_strip.h};
        if (row >= 0) complete->push_back(destination_place);
        if (clean.back.is_known()) complete->push_back(BackButton::place(332, back));
        if (k && strip_in_card) complete->push_back(strip_card_place);
        if (k && strip_in_bottom_row && talk == Talk::none) complete->push_back(strip_row_place);
    }
    const bool back_answers = talk == Talk::none || talk == Talk::message; // B closes a message as A does
    if (back_rests && back_answers) BackButton::map(hits, 332, back);
    if(talk==Talk::none){
        if(row>=0)hits.map({9,row,236,32},6,33);
        if(k && strip_in_card){hits.map({17,party_strip_y,wide-10,party_strip_h},left,top+2);
              hits.map({235,party_strip_y,10,party_strip_h},left+wide-10,top+2);}
        if (k && strip_in_bottom_row) hits.map(full_strip, full_strip_x, full_strip_y);
        // On the DS the strip lies over the upper rows of the board. A click on them here must not reach it.
        const int hidden_rows = strip_in_bottom_row ? full_strip.y + full_strip.h - crop.y : 0;
        hits.map({crop.x, crop.y + hidden_rows, wide, crop.h - hidden_rows}, left, top + 2 + below + hidden_rows);
    }
    return true;
}
} // namespace viewer_dispatch
