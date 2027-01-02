// The clan page on the area map (dev_window_clan_page.hpp): when it shows, where it stands, how it moves, its keys.
// Authored pixels only: the clan sheet below is drawn by this test from colour constants; nothing comes from a game.
#include "dev_window_clan_page.hpp"
#include "dev_card_hint.hpp"
#include "open_parts_fixture.hpp"
#include "dev_window_clan_spots.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"Clan page check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

using namespace viewer_clan_page;
using Screen=std::vector<uint32_t>;
static void fill(Screen& s,int x,int y,int w,int h,uint32_t v){
    for(int j=0;j<h;++j)for(int i=0;i<w;++i)s[static_cast<size_t>((y+j)*256+x+i)]=v;
}
static uint32_t at(const Canvas& c,int x,int y){return c[static_cast<size_t>(y)*width+static_cast<size_t>(x)];}
static size_t count_pixels(const Canvas& c,Rect r,uint32_t v){
    size_t n=0;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)n+=at(c,x,y)==v;
    return n;
}
static size_t drawn(const Canvas& c){size_t n=0;for(const uint32_t v:c)n+=v!=clear;return n;}

// The clan sheet: its markers, and ink of the given widths for the date, the Gil digits and the countdown.
static Screen sheet(int date_w=70,int digits_w=30,int days_w=0){
    Screen s(256*192,0x71ba82);
    s[42*256+123]=0xc3d392;s[21*256+226]=0xd3c379;s[21*256+62]=0x189279;s[164]=0x283830;
    fill(s,150,140,106,28,0xd3c379);                      // the money field
    for(int x=0;x<date_w;x+=4){fill(s,36+x,165,2,8,0x381818);s[static_cast<size_t>(168*256+37+x)]=0xdbd3cb;}
    fill(s,36+date_w-1,165,1,8,0x381818);
    fill(s,230-digits_w,157,digits_w,8,0x491810);         // digits end at x 229
    fill(s,236,157,13,8,0x188259);fill(s,238,159,9,3,0xc3d392); // the Gil mark
    if(days_w){for(int x=0;x<days_w;x+=4)fill(s,40+x,178,2,7,0x381818);fill(s,40+days_w-1,178,1,7,0x381818);}
    fill(s,5,5,31,29,0x282859);                           // the symbol's plate, cut at its left and top
    fill(s,10,10,20,20,0xf37100);fill(s,12,12,4,4,0x080818);fill(s,8,40,3,5,0x9ae328); // wing, outline, tail
    fill(s,40,10,60,1,0x381818);fill(s,50,70,40,6,0x206949); // name, a statistics label
    fill(s,155,36,101,100,0xc39261);                      // the talents
    return s;
}
static Input input(const Screen& s,int top=138,int light=light_full,bool allowed=true){return {allowed,top,light,s.data(),{}};}
static State shown_state(const Screen& s,int top=138){
    State v;for(unsigned i=0;i<slide_frames;++i)v.update(input(s,top));
    CHECK(v.shown==slide_frames);return v;
}

static void symbol(){
    // The round plate is whole: as wide as it is high, mirrored left-right and top-bottom, nothing cut.
    int x0=99,x1=-99,y0=99,y1=-99;
    for(int y=-10;y<60;++y)for(int x=-10;x<60;++x){
        CHECK(in_disc(x,y)==in_disc(2*disc_x-x,y) && in_disc(x,y)==in_disc(x,2*disc_y-y));
        if(in_disc(x,y)){x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);}
    }
    CHECK(x1-x0==2*disc_r && y1-y0==2*disc_r);
    // Every colour the wing cycles through is ink; the sheet's own colours around it are not.
    for(const uint32_t v:{0xc3eb10u,0xe3f300u,0xebe300u,0xebd300u,0xebba00u,0xf3aa00u,0xf39a00u,0xf38200u,0xf37100u,
                          0x9ae328u,0x71db41u,0x49cb59u,0x30c379u,0x18b292u,0x08aab2u,0x080818u})CHECK(crest_ink(v));
    for(const uint32_t v:{0xc3d392u,0x189279u,0x003038u,0x083030u,0x69aa71u,0x519a69u,0x92c379u,0x283830u,0x102830u,0x282859u})
        CHECK(!crest_ink(v));
    const Screen s=sheet();
    Canvas c(static_cast<size_t>(width)*height,clear);
    crest(s.data(),c,100,50);
    CHECK(at(c,100+disc_x-disc_r,50+disc_y)==disc_blue);     // the part the DS frame cuts off
    CHECK(at(c,100+disc_x,50+disc_y-disc_r)==disc_blue);
    CHECK(at(c,100+5,50+5)==clear || in_disc(5,5));          // the plate's square corner is gone
    CHECK(at(c,120,65)==0xf37100 && at(c,113,63)==0x080818 && at(c,109,92)==0x9ae328);
}
static void places(){
    // The strip stands on the panel at every height; the button gives way and never leaves the picture or
    // touches the X Main Menu tag (card rows 0..19).
    const auto button_over=[](int top){return button_at(area_place(top));};
    bool hidden=false;
    for(int top=59;top<=138;++top){
        CHECK(panel_row(top)*192>=top*height && (panel_row(top)-1)*192<top*height);
        CHECK(strip_y(top)+strip_h==panel_row(top) && strip_y(top)>20);
        const Rect b=button_over(top);
        if(!b.w){hidden=true;continue;}
        CHECK(!hidden || b.y>=button_min_y);
        CHECK(b.y>=button_min_y && b.y+b.h<strip_y(top) && b.x+b.w<=width-8);
    }
    CHECK(button_over(138).y==button_home_y && button_over(112).y==button_home_y); // up to two extra text rows
    CHECK(button_over(59).w==0 && hidden);
    CHECK(page_rect.x+page_rect.w<=width-8 && page_rect.y>19 && page_rect.y+page_rect.h+2<=height);
}
static void strip(){
    for(const auto& size:{std::pair<int,int>{20,8},{70,30},{114,60}}){ // shortest; usual; the widest date with 7 digits
        const Screen s=sheet(size.first,size.second);
        const Strip l=strip_layout(s.data(),area_place(138));
        CHECK(l.date.w==size.first && l.gil.x0==230-size.second && l.gil.x1==248);
        CHECK(l.box.x>=8 && l.box.x+l.box.w==edge_right);
        Canvas c(static_cast<size_t>(width)*height,clear);
        draw_strip(s.data(),c,l);
        CHECK(count_pixels(c,l.box,0x491810)==static_cast<size_t>(size.second*8)); // every digit pixel, once
        CHECK(count_pixels(c,l.box,0x188259)==13*8-9*3 && count_pixels(c,l.box,0xc3d392)==9*3);
        size_t ink=0;for(int y=163;y<175;++y)for(int x=36;x<150;++x)ink+=s[static_cast<size_t>(y*256+x)]==0x381818;
        CHECK(count_pixels(c,l.box,0x381818)==ink);
        // A closed border: every edge row and column belongs to the plate, and nothing is drawn outside the box.
        CHECK(at(c,l.box.x,l.box.y+8)==0x91623e && at(c,l.box.x+l.box.w-1,l.box.y+8)==0x91623e);
        CHECK(at(c,l.box.x+20,l.box.y)==0x91623e && at(c,l.box.x+20,l.box.y+strip_h-1)==0x91623e);
        const size_t clear_pixels=count_pixels(c,l.box,clear);
        CHECK(drawn(c)==static_cast<size_t>(l.box.w*l.box.h)-clear_pixels && clear_pixels<40);
    }
    // On the big world map in two lines: the date over the Gil, both ending at the same column.
    for(const auto& size:{std::pair<int,int>{20,8},{70,30},{78,60},{114,60}}){
        const Screen s=sheet(size.first,size.second);
        const Strip l=strip_layout(s.data(),world_place);
        const int gil=l.gil.x1-l.gil.x0+1;
        CHECK(l.box.w==std::max(size.first,gil)+16 && l.box.x+l.box.w==edge_right && l.box.h==31 && l.box.x>224);
        Canvas c(static_cast<size_t>(width)*height,clear);
        draw_strip(s.data(),c,l);
        const Rect upper{l.box.x+4,l.box.y+3,l.box.w-8,13},lower{l.box.x+4,l.box.y+17,l.box.w-8,11};
        size_t ink=0;for(int y=163;y<175;++y)for(int x=36;x<150;++x)ink+=s[static_cast<size_t>(y*256+x)]==0x381818;
        CHECK(count_pixels(c,upper,0x381818)==ink && count_pixels(c,lower,0x381818)==0);
        CHECK(count_pixels(c,lower,0x491810)==static_cast<size_t>(size.second*8) && count_pixels(c,upper,0x491810)==0);
        CHECK(count_pixels(c,{edge_right-9,l.box.y+3,1,13},0x381818)>0);
        CHECK(count_pixels(c,{edge_right-9,l.box.y+17,1,11},0x188259)>0);
        CHECK(count_pixels(c,{edge_right-8,l.box.y+6,6,19},0xe8cc90)==6*19); // the same margin at the end of both
    }
    Screen none=sheet();fill(none,150,140,106,28,0xd3c379);
    CHECK(strip_layout(none.data(),area_place(138)).box.w==0);           // Gil not readable: no strip rather than a guess
}
static void page(){
    const Screen s=sheet(114,60,150);
    Canvas c(static_cast<size_t>(width)*height,clear);
    draw_page(s.data(),c,{});
    const Rect r=page_rect;
    CHECK(at(c,r.x,r.y+90)==0x91623e && at(c,r.x+r.w-1,r.y+90)==0x91623e); // both side borders
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)
        if(at(c,x,y)!=clear)CHECK(x>=r.x && x<r.x+r.w && y>=r.y-3 && y<r.y+r.h+2);
    CHECK(count_pixels(c,r,0x491810)==60*8);
    CHECK(count_pixels(c,r,0x206949)==40*6);
    CHECK(count_pixels(c,{272,53,101,100},0xc39261)>=101*100);       // all four talent rows
    // The date and the countdown do not fit on one line here: neither is lost and neither covers the other.
    size_t ink=0;for(int y=163;y<187;++y)for(int x=36;x<240;++x)ink+=s[static_cast<size_t>(y*256+x)]==0x381818;
    CHECK(count_pixels(c,{r.x,r.y+40,r.w,r.h-40},0x381818)==ink);
    CHECK(count_pixels(c,{r.x,r.y+r.h-18,r.w,16},0x381818)<ink);
    // The Clan Home card and this page are one drawing.
    std::vector<uint32_t> home(static_cast<size_t>(width)*height,0xe8cc90);
    viewer_clan::Layout hits;viewer_clan::home_ledger(s.data(),nullptr,home,{},hits);
    for(int y=70;y<175;++y)for(int x=275;x<366;++x)CHECK(home[static_cast<size_t>(y*width+x)]==at(c,x+r.x-98,y+r.y-17) || y>150);
}
// "jour(s)", "dia(s)": the tail of a letter in the countdown ends in row 186 and its outline in row 187. All of it is drawn.
static void countdown_tail(){
    constexpr uint32_t outline=0x106141,letter=0xb2cb82; // the countdown's words
    Screen s=sheet(40,30,60);
    fill(s,58,185,3,3,outline);fill(s,59,185,1,2,letter);
    Canvas c(static_cast<size_t>(width)*height,clear);
    draw_page(s.data(),c,{});
    CHECK(count_pixels(c,page_rect,letter)==2);
    CHECK(count_pixels(c,page_rect,outline)==3*3-2);
}
// A font for the key hint: 7 columns to the next letter, strokes at the right of the cell,
// with an outline round them and a shadow that reaches past the letter's own width.
static viewer_law::Assets letters(){
    viewer_law::Assets a;
    std::string chars;for(int ch=32;ch<127;++ch)chars+=static_cast<char>(ch);
    const size_t n=chars.size();
    std::vector<uint8_t> image(2+4*n,0),table(chars.begin(),chars.end()),widths(2+n,7);
    image[0]=static_cast<uint8_t>(n);
    for(size_t i=0;i<n;++i){
        const size_t o=image.size();
        for(int b=0;b<4;++b)image[2+4*i+static_cast<size_t>(b)]=static_cast<uint8_t>(o>>(8*b));
        image.insert(image.end(),{4+4*10,3<<4,0,0});
        for(int row=0;row<10;++row){
            uint32_t bits=0;
            for(int x=3;x<10;++x){
                const bool ink=row>=1 && row<=8 && x>=4 && x<=7,shadow=row>=1 && x>=8;
                bits|=(ink?3u:shadow?2u:1u)<<(2*x);
            }
            for(int b=0;b<4;++b)image.push_back(static_cast<uint8_t>(bits>>(8*b)));
        }
    }
    CHECK(a.font.set(image.data(),image.size(),table.data(),table.size(),widths.data(),widths.size()));
    return a;
}
// The badge's ring stays whole for every key it can name; the letter stands in the middle, with nothing else inside.
static void badges(){
    const viewer_law::Assets font=letters();
    const DrawData data{&font,nullptr,-1};
    for(const char* const key:{"L3","A","B","X"}){
        const int x=50,y=60,w=badge_width(data,key);
        const Rect ink=text_ink(data,key);
        CHECK(ink.w==(key[1]?11:4) && ink.h==8 && w>=badge_h && w>=ink.w+8);
        Canvas empty(static_cast<size_t>(width)*height,clear),c=empty;
        viewer_clan::rounded(empty,x,y,w,badge_h,3,0x201c18);viewer_clan::rounded(empty,x+1,y+1,w-2,badge_h-2,2,0xffffef);
        draw_badge(c,data,x,y,key);
        int x0=999,x1=-1,y0=999,y1=-1,strokes=0;
        for(int j=0;j<height;++j)for(int i=0;i<width;++i){
            const uint32_t was=at(empty,i,j),is=at(c,i,j);
            if(was!=0xffffef){CHECK(is==was);continue;}     // the ring and everything outside it
            CHECK(is==0xffffef || is==0x201c18);            // no shadow, no outline
            if(is!=0x201c18)continue;
            ++strokes;x0=std::min(x0,i);x1=std::max(x1,i);y0=std::min(y0,j);y1=std::max(y1,j);
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)CHECK(at(empty,i+dx,j+dy)==0xffffef); // clear of the ring
        }
        CHECK(strokes==(key[1]?64:32));
        CHECK(x0-x==x+w-1-x1 && y0-y==y+badge_h-1-y1);
    }
}
static void hint(){
    const viewer_law::Assets font=letters();
    const DrawData data{&font,nullptr,-1};
    CHECK(hint_rect({},0).w==0);                               // no font: no empty pill
    const Rect full=hint_rect(data,page_rect.x+10);
    CHECK(full.w==badge_width(data,"L3")+12+text_width(data,"Close"));
    CHECK(full.x>=page_rect.x+10 && full.x+full.w==hint_right && hint_right<259+page_rect.x-98);
    CHECK(full.y>=page_rect.y+152 && full.y+full.h<=page_rect.y+page_rect.h-21); // under the statistics, over the rule
    const Rect small=hint_rect(data,page_rect.x+10+114+3); // the widest date moved up beside it
    CHECK(small.w>0 && small.w<full.w && small.x>=page_rect.x+10+114+3);
    const Screen s=sheet();
    Canvas c(static_cast<size_t>(width)*height,clear);
    draw_page(s.data(),c,data);
    CHECK(count_pixels(c,full,0xffcf55)>40 && count_pixels(c,full,0xffffef)>=60 && at(c,full.x,full.y+8)==0x652c0c && at(c,full.x+full.w-1,full.y+8)==0x652c0c);
}
static void movement(){
    const Screen s=sheet();
    State v;
    CHECK(!v.visible() && !v.toggle() && !v.open);            // no map: the key has nothing to open
    v.update(input(s));
    CHECK(v.visible() && v.shown==1);
    int last=slide_offset(edge_right-button_w,0);
    CHECK(last==width-(edge_right-button_w) && slide_offset(page_rect.x,0)==width-page_rect.x);
    for(unsigned i=1;i<=slide_frames;++i){const int d=slide_offset(page_rect.x,i);CHECK(d>=0 && d<(i==1?width:slide_offset(page_rect.x,i-1)));}
    CHECK(slide_offset(page_rect.x,slide_frames)==0);
    v=shown_state(s);
    CHECK(v.toggle() && v.open && v.page==0);
    for(unsigned i=1;i<=slide_frames;++i){v.update(input(s));CHECK(v.page==i);}
    v.update(input(s));CHECK(v.page==slide_frames);
    const Canvas full=v.canvas;
    v.toggle();for(int i=0;i<4;++i)v.update(input(s));
    CHECK(v.page==slide_frames-4);                            // closing...
    v.toggle();v.update(input(s));CHECK(v.page==slide_frames-3); // ...and opened again in the middle: no jump
    for(int i=0;i<5;++i)v.update(input(s));
    CHECK(v.canvas==full);
    v.toggle();for(unsigned i=0;i<slide_frames;++i)v.update(input(s));
    CHECK(v.page==0 && v.shown==slide_frames && !v.open);
}
static void presence(){
    const Screen s=sheet();Screen other(256*192,0x102030);
    // Only on the map's own picture: no panel, no clan sheet, another card or menu up.
    State v;
    for(int i=0;i<20;++i)v.update(input(s,-1));
    CHECK(!v.visible());
    for(int i=0;i<20;++i)v.update(input(other));
    CHECK(!v.visible());
    for(int i=0;i<20;++i)v.update(input(s,138,light_full,false));
    CHECK(!v.visible());
    // A card or menu takes the picture: gone in the same frame, and closed when the map is back.
    v=shown_state(s);v.toggle();for(int i=0;i<12;++i)v.update(input(s));
    v.update(input(s,138,light_full,false));
    CHECK(!v.visible() && !v.open && v.canvas.empty());
    v=shown_state(s);CHECK(!v.open && v.page==0);
    // The panel goes while the sheet stays: it slides out, and the key cannot reopen it on the way.
    v.toggle();for(int i=0;i<12;++i)v.update(input(s));
    v.update(input(s,-1));CHECK(v.visible() && v.shown==slide_frames-State::leave_step && v.page==v.shown && !v.open && !v.toggle());
    for(unsigned i=0;i<slide_frames/State::leave_step;++i)v.update(input(s,-1));
    CHECK(!v.visible());
    // The scene is cut (panel and sheet gone at once): nothing of the map stays.
    v=shown_state(s);v.update(input(other,-1));CHECK(!v.visible());
    // One unreadable sheet frame changes nothing; a sheet that stays away does.
    v=shown_state(s);const Canvas before=v.canvas;
    v.update(input(other));CHECK(v.canvas==before);
    v.update(input(s));CHECK(v.shown==slide_frames);
    for(int i=0;i<20;++i)v.update(input(other));
    CHECK(!v.visible());
    // The strip follows the panel in the same frame.
    v=shown_state(s);v.update(input(s,125));
    const Rect b=strip_layout(s.data(),area_place(125)).box;
    CHECK(at(v.canvas,b.x+20,b.y)==0x91623e && at(v.canvas,b.x+20,b.y-1)==clear);
}
// The big world map's button (owner, 2026-12-24: bottom right): beside the region's description, whole in the picture, and
// nothing is left of it, for the eye or for a click, at its old place under the date.
static void world_button_beside_description(const State& state) {
    constexpr int description_end = 333; // the first column to the right of the description's frame
    constexpr int lower_rim = 2;
    const Rect button = button_at(world_place);
    CHECK(button.x > description_end && button.x + button.w <= width);
    CHECK(button.y == 157 && button.y + button.h + lower_rim <= height);
    const Rect with_rim{button.x, button.y, button.w, button.h + lower_rim};
    const Rect shortcut = viewer_card_hint::map_box(button, true);
    const Rect strip_with_rim{edge_right - 130, world_place.strip, 130, strip_two_h + lower_rim};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (!with_rim.contains(x, y) && !strip_with_rim.contains(x, y) && !shortcut.contains(x, y))
                CHECK(at(state.canvas, x, y) == clear);
    CHECK(state.hit(width, height, button.x + 1, button.y + 1) == Hit::toggle);
    CHECK(state.hit(width, height, button.x + button.w - 1, button.y + button.h - 1) == Hit::toggle);
    CHECK(state.hit(width, height, 349, 85) == Hit::none); // the middle of the old place
    // Under the Main Menu it stands at the same place, without the date.
    const Rect under_menu = button_at(place_of(Spot::world_menu, -1));
    CHECK(under_menu.x == button.x && under_menu.y == button.y && world_menu_place.strip < 0);
}
// The button stands a little further right than the page reaches: it slides away while the page comes in. No picture may
// lose more than one step of it, and nothing of it may stick out beside the open page.
static void world_button_makes_room(State state, const Input& world) {
    const Rect home = button_at(world_place);
    const auto column_after_page = [&] {
        size_t left = 0;
        for (int y = home.y; y < height; ++y) left += at(state.canvas, home.x + home.w - 1, y) != clear;
        return left;
    };
    CHECK(column_after_page() > 0 && state.toggle());
    int last = home.x;
    for (unsigned step = 1; step <= slide_frames; ++step) {
        state.update(world);
        const int now = state.button_place().x;
        CHECK(now - home.x == slide_offset(home.x, slide_frames - step) && now >= last);
        last = now;
    }
    CHECK(state.page == slide_frames && last >= width && column_after_page() == 0);
}
// The big world map: the strip under the Main Menu tag and the button at the bottom right, with a lower rim of their own.
static void world_map(){
    const Screen s=sheet(114,60);
    const auto world=[&](){Input i=input(s,-1);i.spot=Spot::world;return i;};
    // The tag, in the game's fade too; not with a letter-coloured or map-coloured pixel at one of its places.
    Screen low(256*192,0x4d6d55);
    CHECK(!menu_tag(low.data(),light_full) && !menu_tag(nullptr,light_full));
    fill(low,176,0,80,15,0xff961c);fill(low,176,15,80,1,0xae5d14);fill(low,176,16,80,1,0);
    fill(low,190,3,63,10,0x3c1c1c);fill(low,250,1,6,13,0x3c1c1c); // the label, its last letter from row 1 to 13
    CHECK(menu_tag(low.data(),light_full) && !menu_tag(low.data(),light_full/2));
    {Screen dim=low;for(uint32_t& v:dim)v=lit(v,6);CHECK(menu_tag(dim.data(),6));}
    for(const int y:{0,14,15,16}){Screen other=low;fill(other,250,y,1,1,0x4d6d55);CHECK(!menu_tag(other.data(),light_full));}
    CHECK(world_place.strip>19 && world_place.strip+strip_two_h+2<world_place.button && world_place.button+button_h+2<=height);
    State v;for(unsigned i=0;i<slide_frames;++i)v.update(world());
    CHECK(v.shown==slide_frames);
    const Rect b=strip_layout(s.data(),world_place).box,k=button_at(world_place);
    CHECK(b.x==edge_right-130 && b.y==20 && b.h==31); // as wide as the wider of the two lines
    CHECK(at(v.canvas,b.x+20,b.y)==0x91623e && at(v.canvas,b.x+20,b.y-1)==clear);
    CHECK(at(v.canvas,b.x+20,b.y+b.h)==0x795637 && at(v.canvas,b.x+20,b.y+b.h+1)==0x795637 && at(v.canvas,b.x+20,b.y+b.h+2)==clear);
    CHECK(count_pixels(v.canvas,b,0x491810)==60*8);
    CHECK(v.hit(width,height,k.x+10,k.y+10)==Hit::toggle && v.hit(width,height,k.x+10,k.y-3)==Hit::none);
    CHECK(v.hit(width,height,b.x+5,b.y+5)==Hit::block && v.hit(width,height,b.x-3,b.y+5)==Hit::none); // not to the map
    const Canvas rest=v.canvas;
    world_button_beside_description(v);
    world_button_makes_room(v,world());
    // The page opens and closes from here as on the area map.
    CHECK(v.toggle());for(unsigned i=0;i<slide_frames;++i)v.update(world());
    CHECK(v.page==slide_frames && v.hit(width,height,page_rect.x+20,100)==Hit::toggle);
    v.toggle();for(unsigned i=0;i<slide_frames;++i)v.update(world());
    CHECK(v.canvas==rest);
    // To the area map and back, also without a picture between the two: out at the one place, in at the other.
    const auto top=[&](const State& st){for(int y=0;y<height;++y)if(at(st.canvas,edge_right-10,y)!=clear)return y;return height;};
    for(const bool to_area:{true,false}){
        bool out=false;
        for(unsigned i=0;i<2*slide_frames;++i){
            const unsigned was=v.shown;
            v.update(to_area?input(s):world());
            if(!v.visible()){out=true;continue;}
            CHECK(v.shown<was?!out:out || was==slide_frames);
            if(v.shown==slide_frames)CHECK(top(v)==(to_area?button_home_y:world_place.strip));
        }
        CHECK(out && v.shown==slide_frames && v.canvas==(to_area?shown_state(s).canvas:rest)); // no rim on the area map's panel
    }
    // Neither map in the picture (travel, a story scene, the Main Menu): it leaves as on the area map.
    v.update(input(s,-1));CHECK(v.shown==slide_frames-State::leave_step && !v.toggle());
}
static void fade(){
    const Screen s=sheet();const Screen black(256*192,0);
    State v=shown_state(s);v.toggle();for(int i=0;i<12;++i)v.update(input(s));
    const Canvas full=v.canvas;
    // The game fades the map (its top screen may be dark already): the same picture, darker each frame, never gone.
    size_t last=~size_t(0);
    for(int light=light_full-1;light>=0;--light){
        v.update(input(black,138,light));
        CHECK(v.visible());
        size_t sum=0;
        for(size_t i=0;i<full.size();++i){
            CHECK((v.canvas[i]==clear)==(full[i]==clear));
            if(full[i]!=clear){CHECK(v.canvas[i]==lit(full[i],light));sum+=v.canvas[i]&255u;}
        }
        CHECK(sum<last || light==light_full-1);last=sum;
    }
    CHECK(last==0);
    v.update(input(black,-1,0));CHECK(!v.visible());          // black: the scene behind may change
    // The panel leaves one picture before the scene goes dark (Graszton's story, 5610): out in steps, darker each time.
    v=shown_state(s);v.toggle();for(int i=0;i<12;++i)v.update(input(s));
    v.update(input(s,-1));CHECK(v.shown==slide_frames-State::leave_step);
    for(unsigned i=2;i<=slide_frames/State::leave_step;++i){
        const unsigned left=slide_frames-i*State::leave_step;
        v.update(input(black,-1,light_full+1-static_cast<int>(i)));CHECK(v.shown==left && v.page==left && v.visible()==(left>0));
    }
    // It gets lighter instead: another scene. White, black and a card of ours: gone at once as well.
    for(int light:{light_full+1,0}){
        v=shown_state(s);v.update(input(s,-1));v.update(input(black,-1,light));CHECK(!v.visible());
    }
    v=shown_state(s);v.update(input(s,-1));v.update(input(black,-1,10));CHECK(v.visible());v.update(input(black,-1,11));CHECK(!v.visible());
    v=shown_state(s);v.update(input(s,-1));v.update(input(black,-1,15,false));CHECK(!v.visible());
    CHECK(lit(0xc08040,light_full)==0xc08040 && lit(0xc08040,32)==0xffffff && lit(0xc08040,0)==0);
}
static void panels_with_the_upper_screen(){
    const auto is=[](int upper,int lower,int light,int opacity){const PanelFade f=panel_fade(upper,lower);return f.light==light && f.opacity==opacity;};
    CHECK(is(16,16,16,255) && is(16,0,16,255) && is(16,32,16,255));       // the upper screen does not fade
    for(int v=0;v<=32;++v)CHECK(is(v,v,v,255));                          // both together: the panels go dark or white with the map
    CHECK(is(0,16,16,0) && is(32,16,16,0) && is(8,16,16,127));           // only the upper one, or switched off: see-through, never black
    CHECK(is(12,6,12,255) && is(4,10,10,102) && is(0,10,10,0));          // the map is ahead; the upper screen is ahead
    CHECK(panel_fade(16,16,100).opacity==100 && panel_fade(8,8,100).opacity==100 && panel_fade(8,16,100).opacity==50 && panel_fade(0,16,100).opacity==0);
    CHECK(is(4,24,16,63) && is(0,0,0,255) && is(32,32,32,255));          // opposite ways; both at the end
    for(int l=0;l<=32;++l)for(int u=1;u<=32;++u){                        // no jump from one step of the upper screen to the next
        const PanelFade a=panel_fade(u-1,l),b=panel_fade(u,l);
        const auto shown=[](const PanelFade& f,int map){const int own=static_cast<int>(lit(0x808080,f.light)&255u),under=static_cast<int>(lit(0x808080,map)&255u);
            return (own*f.opacity+under*(255-f.opacity))/255;};
        CHECK(std::abs(shown(a,l)-shown(b,l))<=10);
    }
}
static void keys(){
    CHECK(key_target(true,false)==Key::law && key_target(true,true)==Key::law);
    CHECK(key_target(false,true)==Key::clan && key_target(false,false)==Key::none);
    const Screen s=sheet();
    State v=shown_state(s);
    const Rect b=button_at(area_place(138));
    const int w=1280,h=720;
    const auto px=[&](int cx){return cx*w/width+1;};
    CHECK(v.hit(w,h,px(b.x+10),px(b.y+10))==Hit::toggle);
    CHECK(v.hit(w,h,px(b.x-2),px(b.y+10))==Hit::none && v.hit(w,h,-1,5)==Hit::none && v.hit(0,0,1,1)==Hit::none);
    const Rect t=strip_layout(s.data(),area_place(138)).box;
    CHECK(v.hit(w,h,px(t.x+5),px(t.y+5))==Hit::none);         // a tap on the strip still reaches the map
    CHECK(v.hit(w,h,px(page_rect.x+20),px(100))==Hit::none);
    v.toggle();for(int i=0;i<12;++i)v.update(input(s));
    CHECK(v.hit(w,h,px(page_rect.x+20),px(100))==Hit::toggle && v.hit(w,h,px(page_rect.x-3),px(100))==Hit::block);
    v.toggle();v.update(input(s));                            // moving out: the page's place moves with it
    CHECK(v.page_place().x>page_rect.x);
}
static void key_guard(){
    constexpr uint32_t a=1,b=2,start_select=12,right=16,l=512,r=256;
    const Screen s=sheet();Screen black=s;for(uint32_t& p:black)p=0;
    KeyGuard g;State v=shown_state(s);
    const auto pass=[&](uint32_t now){bool close=false;const uint32_t out=g.pass(now,v.blocks(),close);if(close)v.toggle();return out;};
    CHECK(pass(a|right)==(a|right));                          // closed: everything is the game's
    v.toggle();CHECK(!v.blocks() && pass(right)==right);      // asked for, not in the picture yet
    v.update(input(s));CHECK(v.blocks() && pass(right)==0 && pass(right|a)==0 && v.open);
    CHECK(pass(right|b)==0 && !v.open && !v.blocks());        // B closes the page ...
    for(int i=0;i<30;++i){v.update(input(s));CHECK(pass(right|b)==0);} // ... and, still held, does nothing else; nor does the direction
    CHECK(pass(right)==0 && pass(right|b)==b);                // each counts again after it was released once
    CHECK(pass(0)==0 && pass(right)==right && pass(0)==0);
    // B held since before the page opened does not close it.
    CHECK(pass(b)==b);v.toggle();v.update(input(s));CHECK(pass(b)==0 && v.open && pass(0)==0 && v.open && pass(b)==0 && !v.open && pass(0)==0);
    // The soft reset passes.
    v.toggle();v.update(input(s));CHECK(pass(l|r)==0 && pass(l|r|start_select)==(l|r|start_select) && v.open && pass(0)==0);
    CHECK(pass(l|r)==0 && pass(l|r|b)==0 && !v.open && pass(0)==0); // half of its keys and B: only the page closes
    // Not in the picture any more, for any reason: the block ends with that picture.
    const Input gone[]={input(s,-1),input(s,138,light_full-1),input(black,-1,0),input(s,138,light_full,false)};
    for(const Input& in:gone){
        State p=shown_state(s);p.toggle();for(int i=0;i<12;++i)p.update(input(s));
        CHECK(p.blocks());p.update(in);CHECK(!p.blocks());
        bool close=false;KeyGuard k;CHECK(k.pass(a|b,p.blocks(),close)==(a|b) && !close);
    }
    {State p=shown_state(s);p.toggle();for(int i=0;i<12;++i)p.update(input(s));
     for(int i=0;i<=static_cast<int>(State::hold_frames);++i)p.update(input(black));CHECK(!p.blocks());} // the upper screen shows something else
    {State p=shown_state(s);p.toggle();for(int i=0;i<12;++i)p.update(input(s));p.reset();CHECK(!p.blocks());} // a loaded state
}
// Which page is on screen, from authored game memory: widget lists and one command window, at the measured addresses.
static void spots(){
    namespace memory=viewer_page_memory;
    std::vector<uint8_t> ram(memory::ram_size,0);
    const auto put=[&](uint32_t a,uint32_t v){for(unsigned i=0;i<4;++i)ram[a-memory::ram_base+i]=static_cast<uint8_t>(v>>(8*i));};
    const auto widgets=[&](std::initializer_list<uint32_t> kinds){
        uint32_t i=0;
        for(const uint32_t k:kinds){const uint32_t object=0x02200000u+0x200*i;put(object,k);put(viewer_parts::list+4*i++,object);}
        set_open_part_count(put, i);
    };
    constexpr uint32_t manager=0x02001000,node=0x02002000;
    enum Step{opening,opened,closing};
    const auto window=[&](bool system,Step step,uint32_t row,uint32_t answer){
        put(0x021299ec,manager);put(manager,node);put(0x021299f0,step==opened?node:0);
        put(node+0x10,(4u<<16)|180);put(node+0x14,(system?56u<<16:65u<<16)|72);put(node+0x270,step==opened?0x16:0x20);
        put(node+0x1a0,step==opening?1:step==closing?3:4);put(node+0x68c,0x0303u|row<<16);
        put(node+0x69c,system?0x23462345:0x10000);put(node+0x6a0,system?0x2348:2);put(node+0x830,answer);
    };
    using viewer_clan_spots::SystemCard;
    bool follows=false;
    const auto on=[&](SystemCard card){return viewer_clan_spots::read(ram.data(),card,follows);};
    const auto read=[&](bool config=false){return on(config?SystemCard::config:SystemCard::none);};
    CHECK(viewer_clan_spots::read(nullptr,SystemCard::none,follows)==Spot::none && read()==Spot::none);
    widgets({memory::map_widget_first,memory::map_widget_last});
    CHECK(read()==Spot::none && read(true)==Spot::key); // the map alone; Config over it
    window(false,opened,0,0);CHECK(read()==Spot::world_menu); // the big world map alone: its button keeps its place
    widgets({memory::map_widget_first,memory::map_widget_last,memory::area_map_widget});
    for(const bool system:{false,true}){
        window(system,opening,0,0);CHECK(read()==Spot::menu);
        window(system,opened,0,0);CHECK(read()==Spot::menu);
        for(const auto card:{SystemCard::menu,SystemCard::overlay})CHECK(on(card)==Spot::menu);
        for(const auto card:{SystemCard::cover,SystemCard::slots,SystemCard::quick_save,SystemCard::wide_sheet}) // a full card still hides the menu
            CHECK(on(card)==Spot::none);
    }
    for(const bool system:{false,true}){ // Main Menu -> System Menu, and back: one picture without a window between the two
        window(system,closing,system?0:2,system?2:1);CHECK(read()==Spot::menu && read()==Spot::menu);
        put(node+0x270,0);CHECK(read()==Spot::menu && read()==Spot::none);
        window(!system,opening,0,0);CHECK(read()==Spot::menu);
        window(!system,closing,0,2);put(node+0x270,6);CHECK(read()==(system?Spot::none:Spot::menu));
    }
    window(true,opened,0,0);put(0x021299f0,0);put(node+0x270,6);CHECK(read()==Spot::menu); // complete, not yet asking
    window(false,closing,0,2);CHECK(read()==Spot::none);  // B on the Main Menu
    window(false,closing,2,2);CHECK(read()==Spot::none);  // B with the last command chosen
    window(false,closing,0,1);CHECK(read()==Spot::none);  // Unit Info
    window(true,closing,2,1);CHECK(read()==Spot::none && read(true)==Spot::key); // Config
    window(false,opened,0,0);widgets({memory::map_widget_first});CHECK(read()==Spot::none); // no map under it
    // The Pub: menu, a page on its way in, a list, a notice, back in the list, and the farewell.
    put(memory::scene_addr,viewer_clan_spots::room_scene);
    widgets({0x020def9c,viewer_clan_spots::pub_room});
    const uint32_t room=0x02200200u,page=0x02210000u;
    const auto step=[&](uint32_t s,uint32_t list,uint32_t notice){put(room+0x7c,s);put(room+0xd0,list);put(room+0xd4,notice);return read();};
    CHECK(step(6,0,0)==Spot::menu && step(7,0,0)==Spot::none);
    CHECK(step(8,page,0)==Spot::key && step(9,page,0)==Spot::key && step(10,page,0)==Spot::key);
    for(uint32_t s:{11u,12u,13u})CHECK(step(s,0,page)==Spot::key);
    CHECK(step(8,page,0)==Spot::key && step(10,0,0)==Spot::none && step(4,0,0)==Spot::none && step(21,0,0)==Spot::none);
    // The Shop, in the same scene: its menu in place, on its way out, a page of its own, another command window.
    widgets({viewer_clan_spots::base_widget});CHECK(read()==Spot::none);
    const auto shop=[&](uint32_t y,uint32_t h,uint32_t s){put(node+0x10,y<<16);put(node+0x14,h<<16|76);put(node+0x1a0,s);put(node+0x68c,0x0303);put(node+0x270,6);return read();};
    CHECK(shop(118,68,1)==Spot::menu && shop(118,68,4)==Spot::menu && shop(118,68,3)==Spot::none);
    CHECK(shop(102,68,4)==Spot::none && shop(118,84,4)==Spot::none);
    shop(118,68,4);widgets({viewer_clan_spots::base_widget,0x021071ac});CHECK(read()==Spot::none);
}
// On a menu: only the button, at the bottom right; on a page without room for it the key alone brings the clan page.
static void menus(){
    const Screen s=sheet(114,60),black(256*192,0);
    const auto on=[&](Spot spot){Input i=input(s,-1);i.spot=spot;return i;};
    State v;
    for(unsigned i=0;i<slide_frames;++i)v.update(on(Spot::menu));
    const Rect b=button_at(menu_place);
    CHECK(v.spot()==Spot::menu && v.visible() && !v.blocks() && b.x+b.w==edge_right && b.y+b.h<201); // clear of the Gil bar
    size_t drawn=0,outside=0;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)if(at(v.canvas,x,y)!=clear){++drawn;outside+=!(b.contains(x,y) || b.contains(x,y-2));}
    CHECK(drawn && !outside); // the button with its lower edge, no strip
    CHECK(v.hit(width,height,b.x+3,b.y+3)==Hit::toggle && v.hit(width,height,b.x-3,b.y+3)==Hit::none);
    CHECK(v.toggle());
    for(int i=0;i<12;++i)v.update(on(Spot::menu));
    CHECK(v.blocks() && v.hit(width,height,5,5)!=Hit::none);
    // The page under it changes: out first, then in again at the new place, closed.
    v.update(on(Spot::key));CHECK(!v.blocks() && v.spot()==Spot::menu);
    for(int i=0;i<12;++i)v.update(on(Spot::key));
    CHECK(v.spot()==Spot::key && v.visible() && !v.open);
    CHECK(count_pixels(v.canvas,{0,0,width,height},clear)==static_cast<size_t>(width)*height); // nothing to see
    for(int y=0;y<height;y+=5)for(int x=0;x<width;x+=5)CHECK(v.hit(width,height,x,y)==Hit::none);
    CHECK(v.toggle());for(int i=0;i<12;++i)v.update(on(Spot::key));
    CHECK(v.blocks() && count_pixels(v.canvas,{0,0,width,height},clear)<static_cast<size_t>(width)*height);
    // Another DS upper screen: no page and no key.
    State q;for(int i=0;i<12;++i){Input none=input(black,-1);none.spot=Spot::menu;q.update(none);}
    CHECK(!q.visible() && !q.toggle());
}
static void key_frames(){
    CHECK(KeyFrames(nullptr).at.empty() && KeyFrames("").at.empty());
    const KeyFrames k("12,340, 5");
    CHECK(k.at.size()==3 && k.has(12) && k.has(340) && k.has(5) && !k.has(34));
}
// A settled strip or button must not repeat its entrance after a reload or open the page.
static void restored_map_strip() {
    const Screen upper = sheet(114, 60);
    constexpr uint64_t frame = 100;
    auto& strip = video_resume::map_strip;
    const std::pair<Spot, uint32_t> names[] = {{Spot::area, video_resume::area_strip},
                                               {Spot::world, video_resume::world_strip},
                                               {Spot::menu, video_resume::menu_button},
                                               {Spot::world_menu, video_resume::world_menu_button}};
    for (const auto& [spot, name] : names) {
        strip = {};
        Input map = input(upper, spot == Spot::area ? 137 : -1);
        map.spot = spot;
        State live;
        for (unsigned left = slide_frames; left > 1; --left) {
            live.update(map, frame - left + 1);
            CHECK(strip.flags(frame - left + 1) == 0);
        }
        live.update(map, frame);
        const uint32_t saved = strip.flags(frame);
        CHECK(saved == name);
        CHECK(!strip.flags(frame + 1));
        for (uint64_t first : {frame, frame + 1}) {
            strip.expect(saved, frame);
            State fresh;
            fresh.update(map, first);
            CHECK(fresh.shown == slide_frames && fresh.canvas == live.canvas);
            CHECK(!fresh.open && !fresh.blocks() && !strip.take(first));
        }
        strip.expect(saved, frame);
        State late;
        late.update(map, frame + 2);
        CHECK(late.shown == 1);
        strip.expect(saved ^ video_resume::map_strips, frame);
        State other;
        other.update(map, frame);
        CHECK(other.shown == 1);
        CHECK(live.toggle());
        live.update(map, frame + 1);
        CHECK(!strip.flags(frame + 1));
    }
    strip = {};
}

// L3 stands beside the clan's button while that rests on a map. Only the button takes a click.
static void map_shortcuts() {
    const Screen upper = sheet();
    for (const bool world : {false, true}) {
        Input map = world ? input(upper, -1) : input(upper);
        if (world) map.spot = Spot::world;
        State state;
        const Rect crest_box = button_at(world ? world_place : area_place(map.panel_top));
        const Rect stick = viewer_card_hint::map_box(crest_box, world);
        CHECK(stick.w > 0 && stick.h > 0);
        CHECK(stick.x >= 0 && stick.y >= 0 && stick.x + stick.w <= width && stick.y + stick.h <= height);
        CHECK(world ? stick.y + stick.h < crest_box.y : stick.x + stick.w < crest_box.x);
        const size_t area = static_cast<size_t>(stick.w * stick.h);
        for (unsigned step = 1; step < slide_frames; ++step) {
            state.update(map);
            CHECK(count_pixels(state.canvas, stick, clear) == area);
        }
        state.update(map);
        CHECK(count_pixels(state.canvas, stick, viewer_card_hint::ink) > 0);
        CHECK(state.canvas[stick.y * width + stick.x] == clear); // the cap of a stick is round
        CHECK(state.hit(width, height, crest_box.x + 1, crest_box.y + 1) == Hit::toggle);
        for (int y = stick.y; y < stick.y + stick.h; ++y)
            for (int x = stick.x; x < stick.x + stick.w; ++x)
                CHECK(state.hit(width, height, x, y) == Hit::none);
        map.light = light_full - 1;
        state.update(map);
        CHECK(count_pixels(state.canvas, stick, clear) == area);
    }
}

// In French and Spanish the mark behind the money has two tall letters, and their outline is one row higher than the
// English mark. Both kinds of strip show it, and the digits stand where they stand in English.
static void tall_money_mark() {
    constexpr uint32_t mark = 0x188259, digits = 0x491810;
    constexpr int tall_letters = 5;
    const Screen english = sheet();
    Screen french = english;
    fill(french, 240, 155, tall_letters, 2, mark);
    for (const Place place : {area_place(138), world_place}) {
        Canvas plain(static_cast<size_t>(width) * height, clear), tall = plain;
        const Strip strip = strip_layout(french.data(), place);
        draw_strip(english.data(), plain, strip_layout(english.data(), place));
        draw_strip(french.data(), tall, strip);
        CHECK(count_pixels(tall, strip.box, mark) == count_pixels(plain, strip.box, mark) + 2 * tall_letters);
        for (size_t i = 0; i < plain.size(); ++i) {
            CHECK((plain[i] == digits) == (tall[i] == digits));
        }
    }
}

int main(){
    tall_money_mark();
    map_shortcuts();
    restored_map_strip();
    symbol();places();strip();page();countdown_tail();badges();hint();movement();presence();world_map();fade();panels_with_the_upper_screen();keys();key_guard();spots();menus();key_frames();
    std::puts("dev_window_clan_page: PASS");
}
