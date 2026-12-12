#include "dev_fitting_cards.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line) {
    if(!value){std::fprintf(stderr,"Fitting cards check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

static void check_ability_arrows(){
    using namespace viewer_shop;
    std::vector<uint8_t> bytes(ram_size);
    constexpr auto charset=ram_base+64, group=ram_base+512;
    constexpr char symbols[]="\xe2\x86\x91\xe2\x86\x93";
    std::memcpy(bytes.data()+64,charset_head,charset_head_len);
    std::memcpy(bytes.data()+64+charset_head_len,symbols,sizeof(symbols));
    // One name with two characters and a terminator in an authored message group.
    const uint8_t message[]={1,0,3,0,0,0,12,0,0,0,0,0,charset_head_len+1,charset_head_len+2,0};
    std::memcpy(bytes.data()+512,message,sizeof(message));
    char name[8]{};
    decode<viewer_law::panel_character>(Ram{bytes.data()},charset,group,0,name,sizeof(name));
    CHECK(name[0]==viewer_law::ch_up && name[1]==viewer_law::ch_down && !name[2]);
    viewer_law::Assets assets;
    assets.font.chars={0x2191,0x2193};
    assets.font.width={5,7};
    // Two one-row glyphs: one ink pixel at x=0 for up and at x=1 for down.
    assets.font.image={2,0,10,0,0,0,18,0,0,0,8,0,0,0,3,0,0,0,8,0,0,0,12,0,0,0};
    viewer_clan::DrawData draw{&assets};
    viewer_fitting_cards::Canvas pixels(viewer_clan::width*viewer_clan::height);
    CHECK(viewer_shop_cards::advance(draw,name)==12);
    const int end=viewer_clan::label(pixels,draw,2,0,name,1,2,3);
    CHECK(end==14 && pixels[2]==3 && pixels[8]==3);
}

int main(){
    check_ability_arrows();
    using namespace viewer_fitting_cards;
    Canvas up(256*192),lo(256*192,0xb8be83);
    Tracker unit;
    viewer_law::Assets assets;
    assets.font.chars={0x2603};assets.font.width={1};assets.font.image.resize(16);
    viewer_shop::IconMemory icons;
    State state;
    auto set=[&](int x,int y,uint32_t v){lo[y*256+x]=v;};
    auto top=[&](int x,int y,uint32_t v){up[y*256+x]=v;};
    auto step=[&](bool owned=true){state.update(up.data(),lo.data(),nullptr,0,unit,assets,icons,owned,nullptr);};
    step(false);CHECK(!state.visible);
    step();CHECK(state.visible && state.canvas.size()==width*height && !state.key_at(340,190));
    // The guest's actual slot name is definitive even if its hovered item ID
    // still refers to a just-removed item in the same frame.
    set(130,81,0x0c0c24);set(131,81,0x34beff);set(132,28,0x3c6dd7);set(252,97,0x3c6dd7);set(235,10,0x3c6dd7);
    set(137,24,0xffcf55);set(165,26,0xcfe7df);
    unit.active=true;unit.step=Step::choose_slot;unit.shown.ok=true;
    step();CHECK(state.page==Page::slots && state.key_at(170,190)==DEV_BUTTON_X);
    CHECK(state.key_at(280,190)==DEV_BUTTON_Y && state.key_at(340,190)==DEV_BUTTON_B);
    set(165,26,0x3c6dd7);step();
    CHECK(state.page==Page::slots && state.key_at(170,190)==0);
    // The original centered multi-line tooltip owns focus throughout its life.
    for(int y=7;y<65;++y)for(int x=8;x<249;++x)set(x,y,0x247d86);
    for(int x=20;x<=45;x+=2)set(x,15,0xcfe7df);
    set(38,34,0xcfe7df);
    step();CHECK(state.page==Page::help && !state.key_at(280,190));
    CHECK(std::count(state.canvas.begin(),state.canvas.end(),0x563323u)>=2);
    std::fill(lo.begin(),lo.end(),0x424d54);
    // Jobs replace the upper unit page. The list and its complete amount mark
    // the comparison screen independently from the fading upper page.
    set(60,30,0x4d1c1c);set(128,30,0x4d1c1c);
    set(239,107,0xc75d24);set(250,109,0x551400);set(250,114,0x551400);
    // v0.4.3 (owner playtest #6): while the list (band 3 rows low) and its description panel still slide in,
    // the last page stays; rows are copied only once both have landed.
    const auto before=state.page;
    for(int y=28;y<38;++y){set(60,y,0x4d1c1c);set(200,y,0x4d1c1c);}
    unit.active=false;step();CHECK(state.page==before && state.page!=Page::compare && !list_landed(lo.data(),107));
    auto land=[&](int t){
        for(int y=24;y<38;++y){set(60,y,y>=25 && y<35?0x4d1c1c:0x424d54);set(200,y,y>=25 && y<35?0x4d1c1c:0x424d54);}
        set(4,t+6,0x24241c);set(4,t+8,0);set(4,t+9,0x965134);
    };
    for(int y=25;y<35;++y){set(60,y,0x4d1c1c);set(200,y,0x4d1c1c);}
    step();CHECK(state.page==before && !list_landed(lo.data(),107)); // band home, description panel not yet
    land(107);CHECK(list_landed(lo.data(),107));
    step();CHECK(state.page==Page::compare);
    for(int j=174;j<190;++j)for(int i=0;i<256;++i)top(i,j,0x001841);
    for(int j=177;j<=185;++j)for(int i=24;i<=224;++i)if(i%3==0)top(i,j,0xfbdb79);
    top(60,4,0x001841);
    for(int j:{80,120})for(int i:{63,127,191})top(i,j,0x184159);
    top(2,7,0xd35138);top(3,7,0xfbdb79);
    step();CHECK(state.page==Page::jobs && state.key_at(190,190)==DEV_BUTTON_L && state.key_at(229,190)==DEV_BUTTON_R);
    const Canvas grid=up;
    set(239,107,0);set(239,141,0xc75d24);set(250,143,0x551400);set(250,148,0x551400);land(141);
    set(240,37,0xf7961c);set(240,138,0xf7961c);
    for(int i=0;i<6;++i){
        const int y=37+17*i+4;
        for(int x=29;x<124;++x)if(x<74 || x>79)set(x,y,0xcfe7df);
        set(123,y,0x65716d);
        for(int x=140;x<170;++x)set(x,y+1,0xffffe7);
    }
    auto touch=[&](int x,int y){return viewer_clan::touch(state.hits,width,height,x,y);};
    for(int selected:{4,5}){
        const int sy=37+17*selected;
        set(110,sy+7,0xff7d4d);
        std::fill(up.begin(),up.end(),0);
        step();CHECK(state.page==Page::compare);
        CHECK(StockWindow(lo.data(),141).first==selected-3);
        CHECK(touch(24,74+3*16+4).y==192+sy+4);
        CHECK(touch(214,74+4*16-1).y==192+138);
        CHECK(state.canvas[(74+3*16+4)*width+127]==0x65716d);
        CHECK(state.canvas[(74+3*16+5)*width+161]==0xffffe7);
        up=grid;step();CHECK(state.page==Page::jobs);
        const int last_y=58+3*27;
        CHECK(touch(40,last_y+4).y==192+sy+4);
        CHECK(touch(40,last_y+20).y==192+sy+4);
        CHECK(touch(21,49).y==192+37 && touch(21,173).y==192+138);
        CHECK(std::count(state.canvas.begin()+(last_y+16)*width+35,
                         state.canvas.begin()+(last_y+16)*width+107,0x65716du)==1);
        set(110,sy+7,0x424d54);
    }
    // Dark transitions hold the panel with no stale mouse targets.
    std::fill(lo.begin(),lo.end(),0);
    std::fill(up.begin(),up.end(),0);step();
    CHECK(state.visible && state.hits.pieces.empty() && !state.key_at(340,190));
    CHECK(std::all_of(state.canvas.begin(),state.canvas.end(),[](uint32_t v){return v==0;}));
    CHECK(screen_black(up.data()));
    up.back()=0x000001;CHECK(!screen_black(up.data()));
    // The common unit bar survives compare-to-slot transitions. A roster
    // requires both of its original panel edges and its fully landed Back.
    unit.active=true;unit.step=Step::choose_unit;
    top(60,4,0x0082a2);top(200,4,0x00598a);top(128,20,0x002830);
    step();CHECK(state.page==Page::jobs && state.hits.pieces.empty());
    top(220,6,0x000830);top(135,46,0x69bafb);top(220,94,0x000830);top(220,95,0x38f3fb);
    set(249,0,0x652c0c);set(249,1,0xffcf55);set(229,8,0);
    const Canvas full_top=up,full_lower=lo;
    for(int bright=1;bright<=16;++bright){
        int other=17-bright;
        std::transform(full_top.begin(),full_top.end(),up.begin(),[&](uint32_t p){return native_fade(p,bright);});
        std::transform(full_lower.begin(),full_lower.end(),lo.begin(),[&](uint32_t p){return native_fade(p,other);});
        const auto level=roster_light(up.data(),lo.data());
        CHECK(level.upper==bright && level.lower==other);
        if(other<16){
            set(249,0,0);set(249,1,0);set(229,8,0x202020);
            set(4,4,native_fade(0xaeb67d,other));set(20,4,native_fade(0x929a69,other));
            set(4,34,native_fade(0x869265,other));set(20,84,native_fade(0x718661,other));
            CHECK(roster_light(up.data(),lo.data()).lower==other);
            set(4,34,0xffffff);CHECK(roster_light(up.data(),lo.data()).lower==0);
        }
    }
    up=full_top;lo=full_lower;
    for(int x=107;x<145;++x)set(x,22,0x75dfd7);
    CHECK(roster_ready(up.data(),lo.data()) && roster_banner(lo.data()));
    step();CHECK(state.page==Page::jobs && state.hits.pieces.empty());
    for(int x=107;x<145;++x)set(x,22,0xab9572);
    step();CHECK(state.page==Page::roster && state.key_at(340,201)==DEV_BUTTON_B);
    CHECK(state.key_at(340,190)==0);
    // Verify both the outline and the adjacent game pixel in every corner.
    // A fade redraw uses the same mask even when it has no active touch map.
    Canvas faded(width*height,0x112233);
    roster_picture(faded,lo.data());
    for(int j:{0,1,2,roster_scene.h-3,roster_scene.h-2,roster_scene.h-1}){
        const int distance=std::min(j,roster_scene.h-1-j);
        const int inset=distance==0?4:(distance==1?2:1);
        for(int i:{inset-1,inset,roster_scene.w-1-inset,roster_scene.w-inset}){
            const int x=roster_scene_x+i,y=roster_scene_y+j;
            const bool clipped=i<inset || i>=roster_scene.w-inset;
            const int sx=roster_scene.x+i;
            const auto game=px(lo.data(),sx>=222 && j<20?sx-192:sx,j);
            CHECK(faded[y*width+x]==(clipped?0x112233u:game));
            if(clipped)CHECK(state.canvas[y*width+x]!=game);
            else CHECK(state.canvas[y*width+x]==game);
            const auto mapped=touch(x,y);
            if(clipped || (sx>=222 && j<20))CHECK(mapped.x<0);
            else CHECK(mapped.x==sx && mapped.y==192+j);
        }
    }
    CHECK(touch(roster_scene_x+230-roster_scene.x,roster_scene_y+8).x<0);
    const Canvas empty_slots=state.canvas;
    std::snprintf(unit.ability_line[2].data(),unit.ability_line[2].size(),"Reaction");
    std::snprintf(unit.ability_line[3].data(),unit.ability_line[3].size(),"Passive");
    step();
    CHECK(std::equal(state.canvas.begin(),state.canvas.begin()+159*width,empty_slots.begin()));
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto put=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    put(viewer_fitting_room::fitting_room_flag_addr,1);put(viewer_fitting_room::fitting_room_step_addr,1);
    CHECK(guest_owner(ram.data(),true) && !guest_owner(ram.data(),false));
    put(viewer_fitting_room::fitting_room_step_addr,0);CHECK(!guest_owner(ram.data(),true));
    put(viewer_fitting_room::fitting_room_flag_addr,0);put(viewer_fitting_room::fitting_room_step_addr,1);
    CHECK(!guest_owner(ram.data(),true));
    // Current unit/slot data remains authoritative even if the old stat panel
    // has stopped drawing because it could not read a separate stat yet.
    std::fill(lo.begin(),lo.end(),0x424d54);
    set(130,81,0x0c0c24);set(131,81,0x34beff);set(132,28,0x3c6dd7);set(252,97,0x3c6dd7);set(235,10,0x3c6dd7);
    unit.active=false;unit.unit.ok=true;unit.unit.record=viewer_fitting_room::roster_addr;
    unit.shown.id=25;put(viewer_fitting_room::unit_ptr_addr,unit.unit.record);
    put(viewer_shop::selected_item_addr,25);put(viewer_fitting_room::fitting_room_step_addr,2);
    state.update(up.data(),lo.data(),nullptr,0,unit,assets,icons,true,ram.data());
    CHECK(state.page==Page::slots && state.key_at(340,190)==DEV_BUTTON_B);
    // The fifth and sixth rows still follow selection in a shorter viewport.
    // A wide native line preserves its last word when the decoder is absent.
    std::fill(lo.begin(),lo.end(),0);
    for(int x=5;x<189;++x)set(x,136,0xcfe7df);
    for(int x=205;x<235;++x)set(x,136,0xcfe7df);
    const auto lines=description_raster(lo.data(),107,200);
    CHECK(lines.size()==2 && lines.back().x+lines.back().w==235 && lines.back().w==30);
    // A visit to Item Info may clear the legacy replacement ID. The game
    // continues trying equipment in the previously selected physical slot.
    unit.was_id=0;
    unit.unit.equipment={12,37,0,0,0};
    viewer_shop::Item worn,trial;
    worn.ok=true;worn.id=12;worn.stat[viewer_shop::attack]=22;
    trial.ok=true;trial.id=37;trial.stat[viewer_shop::attack]=20;trial.stat[viewer_shop::evasion]=2;
    unit.equipment={worn,trial,{},{},{}};
    CHECK(equipped_at(unit,-1)==nullptr && equipped_at(unit,5)==nullptr);
    CHECK(replacement_change(worn,*equipped_at(unit,0),viewer_shop::attack)==0);
    CHECK(replacement_change(trial,*equipped_at(unit,0),viewer_shop::attack)==-2);
    CHECK(replacement_change(trial,*equipped_at(unit,0),viewer_shop::evasion)==2);
    CHECK(replacement_change(trial,*equipped_at(unit,1),viewer_shop::evasion)==0);
    CHECK(replacement_change(worn,*equipped_at(unit,2),viewer_shop::attack)==22);
    unit.equipment[0]={};CHECK(equipped_at(unit,0)==nullptr);
    // With no known slot, only a signed value present in the source may draw.
    Canvas fallback(width*height,0x2b3541);
    std::fill(up.begin(),up.end(),0x081828);
    native_change(fallback,up.data(),4,366,120);
    CHECK(std::all_of(fallback.begin(),fallback.end(),[](uint32_t v){return v==0x2b3541;}));
    top(115,137,0xeb8271);native_change(fallback,up.data(),4,366,120);
    CHECK(fallback[124*width+360]==0xffb188);
    step(false);CHECK(!state.visible && state.canvas.empty());

    // A sliding amount strip with a truncated currency suffix must never
    // overwrite a previous complete balance. Use invented digits and colours.
    Money wallet;
    std::fill(lo.begin(),lo.end(),0);
    int y=181;set(252,y-1,0xcf6d55);set(198,y,0x9e3424);set(198,y+9,0x9e3424);
    set(250,y+2,0x551400);set(250,y+7,0x551400);set(218,y+5,0xffe7a6);
    wallet.observe(lo.data());CHECK(wallet.have_gil);
    auto saved=wallet.gil;
    set(250,y+2,0);set(218,y+5,0);set(230,y+4,0xffe7a6);
    wallet.observe(lo.data());CHECK(wallet.gil==saved);
    // A complete sliding Help badge is hit-testable at its native position.
    Layout help_hits;
    Canvas help_card(width*height);
    CHECK(!info_help(lo.data(),help_card,help_hits));
    constexpr int help_x=208;
    set(help_x+5,178,0xaeae96);set(help_x+6,178,0xffffef);set(help_x+7,178,0xffffef);
    set(help_x+8,178,0xaeae96);set(help_x+4,177,0);set(help_x+2,182,0xffffef);set(help_x+10,181,0xffffef);
    CHECK(info_help(lo.data(),help_card,help_hits));
    const auto help_target=viewer_clan::touch(help_hits,width,height,306,185);
    CHECK(help_target.x==help_x+2 && help_target.y==192+178);
    {   // A list that never shows the landed pattern is still drawn after settle_frames (nothing sticks).
        State s2;Canvas l2(256*192,0x424d54),u2(256*192);Tracker t2;
        auto put=[&](int x,int y,uint32_t v){l2[y*256+x]=v;};
        put(60,30,0x4d1c1c);put(128,30,0x4d1c1c);put(239,107,0xc75d24);put(250,109,0x551400);put(250,114,0x551400);
        unsigned held=0;
        for(unsigned i=0;i<State::settle_frames+2;++i){s2.update(u2.data(),l2.data(),nullptr,0,t2,assets,icons,true,nullptr);held+=s2.page!=Page::compare;}
        CHECK(s2.page==Page::compare && held==State::settle_frames);
    }
    {   // AP gauge: copied only under an ability the game is teaching this job (no stray badge edge).
        Canvas u3(256*192,0x08b2b2);
        CHECK(!ap_gauge(u3.data(),89));
        for(int y=89+18;y<89+21;++y)for(int x=186;x<229;++x)u3[y*256+x]=0x082051; // the job badge's top edge
        CHECK(!ap_gauge(u3.data(),89));
        for(int y=89+13;y<89+21;++y)for(int x=150;x<229;++x)u3[y*256+x]=0x71cb71; // a gauge
        CHECK(ap_gauge(u3.data(),89));
    }
}

