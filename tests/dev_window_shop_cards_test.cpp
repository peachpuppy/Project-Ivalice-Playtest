#include "dev_shop_cards.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"Shop card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

int main(){
    using namespace viewer_shop_cards;
    Canvas upper(256*192),lower(256*192,0xa24938),wide(342*192,0x234567);
    std::fill(wide.begin()+80*342,wide.begin()+81*342,0x765432);
    viewer_shop::Tracker merchant;
    viewer_law::Assets assets;
    // No text is derived from a real game. An unused glyph enables the font path.
    assets.font.chars={0x2603};assets.font.width={1};assets.font.image.assign(16,0);
    State state;
    auto set=[&](int x,int y,uint32_t v){lower[y*256+x]=v;};
    auto step=[&]{state.update(upper.data(),lower.data(),wide.data(),342,merchant,assets);};
    auto has_source=[&](int x,int y){
        for(const auto& h:state.hits.pieces)
            if(h.source.x==x && h.source.y==y)return true;
        return false;
    };
    step();CHECK(!state.visible);
    merchant.visit={1,viewer_shop::Mode::buy};step();
    CHECK(state.visible && state.canvas.size()==width*height && state.hits.pieces.empty());
    CHECK(!state.confirm_at(270,200) && state.canvas[width-1]==0x234567);
    CHECK(state.canvas[190*width+270]==0x234567);
    for(int x:{12,245})set(x,120,0xb66141);
    for(int x:{24,60,128})set(x,126,0x4d1c1c);
    step();
    CHECK(moving_list_top(lower.data())==120 && state.canvas[80*width+40]==0x234567);
    CHECK(state.canvas[190*width+40]!=0x234567 && state.hits.pieces.empty());

    // The list can arrive before the upper ITEM page. Six rows are possible
    // when the description is lower. The last, dimmed Sell-style item counts.
    set(12,24,0xb66141);set(240,24,0xb66141);
    for(int x:{24,60,128})set(x,30,0x4d1c1c);
    set(200,140,0xcf6d55);set(254,140,0xcf6d55);set(253,141,0x9e3424);
    set(166,145,0xffcf55);set(250,145,0x551400);
    for(int n=0;n<6;++n)set(32,41+n*17,n==5?0x6d6965:0xdfd7cf);
    set(110,41+5*17,0xff7d4d);
    step();
    CHECK(has_source(13,37) && has_source(13,122) && !state.confirm_at(270,200));
    CHECK(state.canvas[170]==0x765432); // the shop counter remains visible above the card
    merchant.detail_ready=true;step();
    auto stable_border=[&]{CHECK(state.canvas[stock_top*width+40]==0x91623e);};
    stable_border();
    merchant.item.ability_count=3;merchant.item.stat[viewer_shop::attack]=25;
    merchant.item.effect=1;merchant.item.element=1;
    step();stable_border();
    merchant.item={};step();
    CHECK(state.confirm_at(270,200) && !state.confirm_at(270,194));
    bool verified_touch=false;
    for(const auto& piece:state.hits.pieces)if(piece.source.x==13 && piece.source.y==122){
        const auto p=viewer_clan::touch(state.hits,width,height,piece.x+10,piece.y+8);
        CHECK(p.x==23 && p.y==322);verified_touch=true;
    }
    CHECK(verified_touch);

    // A dimmed panel can lose one anchor without ceasing to own the shop. A
    // held layout cannot initiate an old transaction or use an old slot hit.
    for(int x:{12,245})set(x,120,0);
    Canvas steady=state.canvas;set(12,24,0x472112);step();
    CHECK(state.visible && state.canvas==steady && state.hits.pieces.empty() && !state.confirm_at(270,200));
    set(12,24,0xb66141);step();
    set(0,66,0xe7a655);set(250,66,0xe7a655);set(0,100,0xe7a655);set(250,101,0xae652c);
    set(174,84,0x4d140c);set(166,84,0xffefae);
    step();
    stable_border();
    CHECK(state.confirm_at(270,200) && has_source(156,68) && !has_source(13,122));
    for(const auto& piece:state.hits.pieces)if(piece.source.x==156){
        const auto at=viewer_clan::touch(state.hits,width,height,piece.x+8,piece.y+23);
        CHECK(at.x==164 && at.y==283);
        CHECK(state.canvas[(piece.y+16)*width+piece.x+10]==0xffefae);
    }

    // The source guide lines and button shadows must stay off the card.
    Canvas c(width*height,0xabcdef);Layout hits;
    // Native header ink has a real gap on both sides of the middle label.
    for(int x:{146,167,174,210,216,232})set(x,28,0xc78665);
    stock_heading(lower.data(),c,28);
    for(int x:{110,131,140,176,185,201})CHECK(c[31*width+x]==0xc78665);
    for(int x=177;x<185;++x)CHECK(c[31*width+x]==0xabcdef);
    // Keep real numeral ink and a paper-colour shadow, without the blue outline.
    upper[108*256+29]=0xfbfbeb;upper[108*256+30]=0x002849;
    paper_ap(upper.data(),c,{&assets},96,347,70);
    CHECK(c[70*width+350]==0x492923 && c[71*width+351]==0xb38c5f);
    CHECK(c[70*width+351]==0xabcdef);
    viewer_shop::PageArt digits;
    digits.tiles.resize(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
    // Invent two tiny glyphs in the player's small-number slots.
    digits.tiles[(177+3)*32+4]=0x0d;
    digits.tiles[2*32+4]=0xd0;
    Canvas source_numbers(256*192);
    source_numbers[111*256+36]=0xfbfbeb;
    source_numbers[111*256+44]=0xfbfbeb;
    CHECK(ap_value(source_numbers.data(),96,digits)==39);
    source_numbers[112*256+44]=0xfbfbeb;
    CHECK(ap_value(source_numbers.data(),96,digits)==-1);
    // A long native line reflows at the last intact word in the left column.
    Canvas long_line(256*192);
    for(int x=4;x<249;++x)if(x<174 || x>180)long_line[152*256+x]=0xdfd7cf;
    FooterLines f;f.append(long_line.data(),{4,152,245,1},true);
    CHECK(f.count==2 && f.lines[0].w<=190 && f.lines[1].x==181 && f.lines[1].w==68);
    // The first/later settled frames share one crop. A closed drawer returns
    // the room to exactly the original overview without modifying the source.
    Canvas scene(width*height);for(int y=0;y<height;++y)std::fill_n(scene.begin()+y*width,width,y+1);
    Canvas framed=scene;frame_room(framed,scene,0);
    CHECK(framed[0]==1+(height-stock_top)/2);
    const Canvas settled=framed;frame_room(framed,scene,6);CHECK(framed==settled);
    framed=scene;frame_room(framed,scene,height-stock_top);CHECK(framed==scene);
    for(int x=0;x<256;++x){set(x,4,0);set(x,category_border,0);for(int y=category_top;y<category_top+category_rows;++y)set(x,y,0x752c24);} // the game's strip: rule, ground, border
    set(135,3,0xf7961c);category(lower.data(),c,hits,20,4);
    CHECK(c[(4+category_shift+4)*width+50]==0xabcdef && c[(4+category_shift+3)*width+155]==0xf7961c); // rule row 4 not copied; sprite row 3
    for(int x=0;x<34;++x)set(x,190,0);
    set(10,181,0xffffef);shoulders(lower.data(),c,hits,8,48);
    CHECK(c[53*width+20]==0xffffef && c[62*width+20]!=0);
    // Two text runs 13 pixels apart must retain the last line and its descender.
    set(8,155,0xdfd7cf);set(8,156,0xdfd7cf);set(8,168,0xdfd7cf);set(8,169,0xdfd7cf);
    auto desc=find_description(lower.data(),140);
    CHECK(desc.count==2 && desc.lines[1].y==167);
    set(13,153,0x9655ff);paper_line(lower.data(),c,desc.lines[0],30,80,true);
    CHECK(c[80*width+39]==0x9655ff);

    // Info and Help are substates of the same visit. Help cannot leave the
    // underlying ability list touchable. Stale UI must disappear on exit.
    upper[4*256+60]=0x0082a2;upper[4*256+200]=0x00598a;
    upper[68*256+20]=0x00ebdb;upper[70*256+44]=0x3028aa;
    set(115,82,0x2496a6);set(119,82,0x2496a6);set(115,148,0x2496a6);
    set(209,178,0xffffef);set(210,178,0xffffef);
    step();stable_border();CHECK(state.visible && has_source(201,176) && !state.confirm_at(270,200));
    set(8,8,0x963c2c);set(245,45,0x963c2c);
    step();CHECK(state.hits.pieces.size()==1 && has_source(6,6));
    // Keep the actual stock face through both empty halves of a shoulder
    // page change. The rising stock must never reuse the Item Info sheet.
    set(8,8,0);set(245,45,0);set(115,82,0);set(115,148,0);
    step();const Canvas stock_page=state.canvas;
    merchant.stock_info_open=true;
    set(12,24,0);set(240,24,0);set(24,30,0);set(60,30,0);set(128,30,0);
    step();CHECK(state.canvas==stock_page && state.hits.pieces.empty() && !state.confirm_at(270,200));
    set(207,82,0x2496a6);set(211,82,0x2496a6);set(207,148,0x2496a6);
    step();CHECK(state.hits.pieces.empty() && !state.confirm_at(270,200));
    const int stock_x=8+(256-207)*(width-16)/(256-113);
    CHECK(std::equal(stock_page.begin()+stock_body*width+stock_x,stock_page.begin()+stock_body*width+stock_x+90,
                     state.canvas.begin()+stock_body*width+8));
    set(113,82,0x2496a6);set(117,82,0x2496a6);set(113,148,0x2496a6);
    step();CHECK(has_source(201,176) && state.canvas!=stock_page);
    set(113,82,0);set(113,148,0);step();CHECK(state.hits.pieces.empty());
    set(207,82,0);set(207,148,0);step();CHECK(state.canvas==stock_page && state.hits.pieces.empty());
    for(int x:{12,245})set(x,76,0xb66141);
    for(int x:{24,60,128})set(x,82,0x4d1c1c);
    step();CHECK(state.canvas==stock_page && !state.confirm_at(270,200));
    merchant.stock_info_open=false;
    step();CHECK(state.canvas!=stock_page && state.hits.pieces.empty()); // actual shop exit still slides
    merchant.visit={};step();CHECK(!state.visible && state.hits.pieces.empty());
    merchant.visit={2,viewer_shop::Mode::sell};merchant.unit_list=true;step();
    CHECK(!state.visible);
    Canvas fading(256*192,0);
    fading[4*256+60]=0x004051;fading[4*256+200]=0x002c45;
    fading[68*256+20]=0x00756d;fading[70*256+44]=0x181455;
    CHECK(viewer_shop::item_top_light(fading.data())>=124 && viewer_shop::item_top_light(fading.data())<=132);
    fading[68*256+20]=0x808080;CHECK(viewer_shop::item_top_light(fading.data())==0);
    std::vector<uint8_t> memory(viewer_shop::ram_size,0);
    const viewer_shop::Ram source{memory.data()};
    auto put=[&](uint32_t address,uint32_t value){
        std::memcpy(memory.data()+address-viewer_shop::ram_base,&value,sizeof(value));
    };
    const uint32_t list=viewer_shop::ram_base+0x2000,widget=list+0x100;
    put(viewer_shop::list_ptr_addr,list);put(0x021310a8,4);put(0x02130fc8+12,widget);
    put(widget,viewer_shop::list_widget_class);put(list+4,0);
    CHECK(viewer_shop::merchant_visit(source,0,true).list==list);
    put(0x021310a8,3);CHECK(!viewer_shop::merchant_visit(source,0,true).list);
    put(0x021310a8,4);put(list+4,2);CHECK(!viewer_shop::merchant_visit(source,0,true).list);
    put(widget,viewer_shop::stock_info_control);CHECK(viewer_shop::has_widget(source,viewer_shop::stock_info_control));
    put(0x021310a8,29);CHECK(!viewer_shop::has_widget(source,viewer_shop::stock_info_control));
    put(0x021310a8,4);put(0x02130fc8+12,widget+1);CHECK(!viewer_shop::has_widget(source,viewer_shop::stock_info_control));
    {   // Buy quantity: the game's right-aligned TOTAL ends 4 pixels inside the card's inner border (x 206).
        Canvas q(256*192,0x112233),qc(width*height,0x404060);
        for(int y=80;y<91;++y)for(int x=226;x<=235;++x)q[y*256+x]=x%2?0x4d140c:0xffefae;
        viewer_clan::Layout qh;const DrawData d{&assets};
        quantity_card(q.data(),qc,qh,d,60);
        auto ink_at=[&](int x){for(int y=77;y<91;++y){const uint32_t v=qc[y*width+x];
            if(v==0x4d140c || v==0xffefae)return true;}return false;};
        CHECK(ink_at(quantity_total_right) && ink_at(quantity_total_right-9));
        for(int x=quantity_total_right+1;x<width;++x)CHECK(!ink_at(x));
        {   // Category strip: the icons' last game row (19) reaches the card, row 20 (the strip's border) does not.
            auto rules=[](Canvas& f,int border){for(int x=0;x<256;++x){if(border-16>=0)f[(border-16)*256+x]=0;f[border*256+x]=0;}};
            Canvas t(256*192,0x8a4a30),tc(width*height,0x404060);rules(t,20);
            t[19*256+150]=0x1a0800;t[20*256+150]=0x1a0800;t[6*256+150]=0x1a0800;
            t[5*256+12]=0x1a0800;t[4*256+12]=0x1a0800; // the D-pad's top outline (row 5) yes, the black rule (row 4) no
            viewer_clan::Layout th;category(t.data(),tc,th,44,42);
            CHECK(tc[(42-3+19)*width+44+150]==0x1a0800 && tc[(42-3+6)*width+44+150]==0x1a0800);
            CHECK(tc[(42-3+20)*width+44+150]==0x404060);
            CHECK(tc[(42-3+5)*width+44+12]==0x1a0800 && tc[(42-3+4)*width+44+12]==0x404060);
            // Warm scene pixels far apart above the strip are not a selected sprite: nothing of rows 0..4 is copied.
            Canvas w(256*192,0x8a4a30),wc(width*height,0x404060);rules(w,20);w[3*256+130]=0xf78e1c;w[3*256+200]=0xf78e1c;w[3*256+160]=0xffffff;
            viewer_clan::Layout wh;category(w.data(),wc,wh,44,42);
            for(int x=0;x<width;++x)for(int y=0;y<42-3+5;++y)CHECK(wc[y*width+x]==0x404060);
            // The game slides the strip in from above (its border on row 15 here, 20 at rest): its rows are copied where
            // the game has them, clipped to the header bar; the border and the scene below it never are.
            Canvas sl(256*192,0x8a4a30),slc(width*height,0x404060);rules(sl,15);
            for(int y=16;y<192;++y)for(int x=0;x<256;++x)sl[y*256+x]=0x10142c;   // the scene below the sliding strip
            sl[14*256+150]=0x1a0800;sl[1*256+150]=0x1a0800;sl[0*256+150]=0x1a0800;
            viewer_clan::Layout slh;category(sl.data(),slc,slh,44,42);
            CHECK(slc[(42-3+14)*width+44+150]==0x1a0800 && slc[(42-3+1)*width+44+150]==0x1a0800);
            CHECK(slc[(42-3+0)*width+44+150]==0x404060);                                // above the bar: clipped
            for(int y=42-3+15;y<42-3+21;++y)for(int x=44;x<44+256;++x)CHECK(slc[y*width+x]==0x404060); // border, scene
            // A frame without the strip's ground (another screen): nothing of it is copied.
            Canvas g(256*192,0x30a040),gc(width*height,0x404060);viewer_clan::Layout gh;category(g.data(),gc,gh,44,42);
            CHECK(std::all_of(gc.begin(),gc.end(),[](uint32_t v){return v==0x404060;}));
        }
        // A total with no ink leaves the card's TOTAL column empty.
        Canvas e(256*192,0x112233),c2(width*height,0x404060);viewer_clan::Layout h2;
        quantity_card(e.data(),c2,h2,d,60);
        for(int x=140;x<width;++x)for(int y=77;y<91;++y)CHECK(c2[y*width+x]!=0x4d140c);
    }
    return 0;
}
