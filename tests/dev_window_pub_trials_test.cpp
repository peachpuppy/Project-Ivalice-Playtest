// v0.4.3 gap 7: Pub > Clan Trials card (dev_pub_trials.hpp). Authored memory and screens only (no
// game data): the layout of the game's widget list, the Pub room widget and its list / notice
// children as measured on the spare laptop (report v043-gap7).
#include "dev_pub_trials.hpp"
#include "open_parts_fixture.hpp"
#include <cstdio>
#include <vector>

namespace tr=viewer_pub_trials;
#define CHECK(condition) do{if(!(condition)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#condition);return 1;}}while(false)
int main(){
    std::vector<uint8_t> ram(4*1024*1024);
    const auto put=[&](uint32_t a,uint32_t value){
        for(unsigned b=0;b<4;++b)ram[a-0x02000000+b]=static_cast<uint8_t>(value>>(b*8));
    };
    using P=tr::Page;
    CHECK(tr::trials_page(nullptr)==P::none);
    CHECK(tr::trials_page(ram.data())==P::none); // empty memory
    // The Pub room as measured: other widgets first, then the room (0x020F8434).
    constexpr uint32_t room=0x021e85a0,list=0x021d5060,notice=0x021e8160;
    set_open_part_count(put,7);
    put(0x02130fc8,0x021d4ee0);put(0x021d4ee0,0x020def9c);
    put(0x02130fcc,0x021d5000);put(0x021d5000,0x020e40bc);
    put(0x02130fd0,room);put(room,tr::room_widget);
    put(list,tr::list_widget);put(notice,viewer_pub_notice::widget);
    // The Pub menu: no list, no notice.
    CHECK(tr::trials_page(ram.data())==P::none);
    // The Clan Trials list (kind 3); the same list widget for Quest Roster (1) and Rumors (0) is not.
    put(room+0xd0,list);put(list+0x84,3);
    CHECK(tr::trials_page(ram.data())==P::list);
    put(list+0x84,0x00000103);CHECK(tr::trials_page(ram.data())==P::list); // only the low byte is the kind
    put(list+0x84,0x00040001);CHECK(tr::trials_page(ram.data())==P::none); // Quest Roster
    put(list+0x84,0x00030000);CHECK(tr::trials_page(ram.data())==P::none); // Rumors
    put(list+0x84,3);
    // A trial's notice (kind 6, the trial's number in the high half); the room swaps the pointers in
    // one frame and the notice need not be in the widget list yet.
    put(room+0xd0,0);put(room+0xd4,notice);put(notice+0x84,0x005f0006);
    CHECK(tr::trials_page(ram.data())==P::notice);
    put(notice+0x84,0x005f0206);CHECK(tr::trials_page(ram.data())==P::notice); // the frame after B (spare 8961)
    put(notice+0x84,0x00c90001);CHECK(tr::trials_page(ram.data())==P::none); // a quest's notice
    put(notice+0x84,0x00c90201);CHECK(tr::trials_page(ram.data())==P::none);
    put(notice+0x84,0x00600006);CHECK(tr::trials_page(ram.data())==P::notice);
    // A notice that the clan has accepted (kind 4) is a trial or a quest: the type in the game's record says which.
    // Numbers and types as measured on Dec 30: trials 85 to 98 have type 4, quest 390 has type 2, quest 210 type 5.
    constexpr uint32_t table=0x022a7260;
    const auto set_type=[&](uint32_t number,uint8_t type){ram[table-0x02000000+number*100]=type;};
    set_type(85,4);set_type(98,4);set_type(390,2);set_type(210,5);
    put(notice+0x84,0x00550004);CHECK(tr::trials_page(ram.data())==P::none); // no table: the game's own page stays
    put(0x021314b0,table);
    CHECK(tr::trials_page(ram.data())==P::notice);
    put(notice+0x84,0x00620104);CHECK(tr::trials_page(ram.data())==P::notice);
    for(const uint32_t quest:{390u,210u}){
        put(notice+0x84,quest<<16|4);CHECK(tr::trials_page(ram.data())==P::none);
    }
    put(notice+0x84,0x00550008);CHECK(tr::trials_page(ram.data())==P::none); // Dispatch
    put(notice+0x84,0x00550004);put(0x021314b0,table+1);CHECK(tr::trials_page(ram.data())==P::none);
    put(0x021314b0,0x023ffff0);CHECK(tr::trials_page(ram.data())==P::none);
    put(0x021314b0,table);
    // Back to the list, then out to the Pub menu.
    put(room+0xd4,0);put(room+0xd0,list);CHECK(tr::trials_page(ram.data())==P::list);
    put(room+0xd0,0);CHECK(tr::trials_page(ram.data())==P::none);
    // Broken or foreign state never opens the card.
    put(room+0xd0,list);
    put(list,0x02135ca4);CHECK(tr::trials_page(ram.data())==P::none);      // not the list widget
    put(list,tr::list_widget);
    put(room+0xd0,list+2);CHECK(tr::trials_page(ram.data())==P::none);     // misaligned pointer
    put(room+0xd0,0x03000000);CHECK(tr::trials_page(ram.data())==P::none); // outside main memory
    put(room+0xd0,list);CHECK(tr::trials_page(ram.data())==P::list);
    // The Pub's room is found wherever it stands in the game's list.
    move_open_part(put, room, 2, 9);
    CHECK(tr::trials_page(ram.data()) == P::list);
    set_open_part_count(put,2);CHECK(tr::trials_page(ram.data())==P::none);         // the room not listed
    put(0x021310a8,90);CHECK(tr::trials_page(ram.data())==P::none);        // a broken count
    set_open_part_count(put,0);CHECK(tr::trials_page(ram.data())==P::none);
    set_open_part_count(put,7);put(0x02130fd0,room);put(room,0x020f6d58);CHECK(tr::trials_page(ram.data())==P::none); // another widget
    put(room,tr::room_widget);CHECK(tr::trials_page(ram.data())==P::list);

    // ---- The card ----
    std::vector<uint32_t> upper(256*192,tr::sheet_paper),lower(256*192);
    for(int i=0;i<256*192;++i)lower[i]=0x100000u+static_cast<uint32_t>(i);
    // The sheet's block: a heading pixel, a bar pixel and a CP pixel on the sheet's paper.
    upper[20*256+160]=0x9a4130;upper[80*256+200]=0xffae24;upper[150*256+180]=0x381818;
    upper[10*256+160]=0x123456;  // above the block: never copied
    upper[100*256+150]=0x654321; // left of the block: never copied
    upper[155*256+244]=0x123456; // the dots of "gils", the French and Spanish line under the block: never copied
    tr::Card card;
    card.draw(upper.data(),lower.data(),true);
    CHECK(card.canvas.size()==static_cast<size_t>(tr::width*tr::height));
    const auto at=[&](int x,int y){return card.canvas[static_cast<size_t>(y)*tr::width+x]&0xffffffu;};
    // The game's whole lower screen, unscaled, in the frame.
    for(int y=0;y<192;y+=7)for(int x=0;x<256;x+=5)CHECK(at(tr::page_x+x,tr::page_y+y)==(lower[y*256+x]&0xffffffu));
    CHECK(at(tr::page_x-1,tr::page_y+50)==tr::frame_rim && at(tr::page_x+256,tr::page_y+50)==tr::frame_rim);
    // The talents block beside it at game size; the sheet's paper becomes card paper.
    const auto sheet_at=[&](int sx,int sy){return at(tr::sheet_x+sx-tr::sheet.x,tr::sheet_y+sy-tr::sheet.y);};
    CHECK(sheet_at(160,20)==0x9a4130 && sheet_at(200,80)==0xffae24 && sheet_at(180,150)==0x381818);
    CHECK(sheet_at(170,60)==0xe8cc90);
    for(int y=0;y<tr::height;++y)for(int x=262;x<tr::width;++x){
        const uint32_t v=at(x,y);
        CHECK(v!=0x123456 && v!=0x654321 && v!=tr::sheet_paper);
    }
    CHECK(tr::sheet_x+tr::sheet.w<=tr::width-5 && tr::sheet_y>=4 && tr::sheet_y+tr::sheet.h<=tr::height-4);
    CHECK(tr::sheet_x>=tr::page_x+256+4);
    // Stylus: the frame maps to the game's lower screen (DS y 192..383); the talents column does not.
    const auto tap=[&](int cx,int cy){return viewer_clan::touch(card.hits,tr::width*4,tr::height*4,cx*4+1,cy*4+1);};
    {const auto p=tap(tr::page_x+100,tr::page_y+40);CHECK(p.x==100 && p.y==192+40);}
    {const auto p=tap(tr::page_x,tr::page_y);CHECK(p.x==0 && p.y==192);}
    {const auto p=tap(tr::page_x+255,tr::page_y+191);CHECK(p.x==255 && p.y==192+191);}
    {const auto p=tap(tr::sheet_x+20,tr::sheet_y+40);CHECK(p.x==-1 && p.y==-1);}
    // Not the clan sheet on the upper screen: plain card paper in the talents column.
    card.draw(upper.data(),lower.data(),false);
    CHECK(sheet_at(160,20)==0xe8cc90 && sheet_at(200,80)==0xe8cc90);
    CHECK(at(tr::page_x+10,tr::page_y+10)==(lower[10*256+10]&0xffffffu));
    // A new frame replaces the old picture completely.
    lower[0]=0x777777;card.draw(upper.data(),lower.data(),true);
    CHECK(at(tr::page_x,tr::page_y)==0x777777 && sheet_at(160,20)==0x9a4130);
    // The first card frame, drawn while the HUD still moved the edge pieces: each moved group comes
    // back from the widened picture to its DS place; groups that did not move and scene groups stay.
    {
        constexpr int stride=342,side=(stride-256)/2;
        std::vector<uint32_t> wide(static_cast<size_t>(stride)*192,0x202020);
        for(int y=170;y<=186;++y)for(int x=226;x<=255;++x)wide[static_cast<size_t>(y)*stride+x+43+side]=0xb0b0b0; // B pill moved right
        for(int y=180;y<=191;++y)for(int x=0;x<=60;++x)wide[static_cast<size_t>(y)*stride+x-43+side]=0xc0c0c0;   // PAGE strip moved left
        viewer_hud::UiLayout ui;
        const int groups[]={226,170,255,186,43, 0,180,60,191,-43, 100,100,120,110,0, 10,10,40,40,5+viewer_hud::scene_group_tag};
        viewer_hud::set_groups(ui,groups,4,stride);
        card.draw(upper.data(),lower.data(),true,wide.data(),stride,&ui);
        CHECK(at(tr::page_x+230,tr::page_y+175)==0xb0b0b0 && at(tr::page_x+255,tr::page_y+186)==0xb0b0b0);
        CHECK(at(tr::page_x+5,tr::page_y+185)==0xc0c0c0 && at(tr::page_x+60,tr::page_y+191)==0xc0c0c0);
        CHECK(at(tr::page_x+110,tr::page_y+105)==(lower[105*256+110]&0xffffffu)); // dx 0: untouched
        CHECK(at(tr::page_x+20,tr::page_y+20)==(lower[20*256+20]&0xffffffu));     // a scene group: untouched
        CHECK(at(tr::page_x+225,tr::page_y+175)==(lower[175*256+225]&0xffffffu)); // outside the box
        // Not widened (256) or no groups: the lower screen as it is.
        card.draw(upper.data(),lower.data(),true,wide.data(),256,&ui);
        CHECK(at(tr::page_x+230,tr::page_y+175)==(lower[175*256+230]&0xffffffu));
        card.draw(upper.data(),lower.data(),true,wide.data(),stride,nullptr);
        CHECK(at(tr::page_x+230,tr::page_y+175)==(lower[175*256+230]&0xffffffu));
    }
    card.draw(upper.data(),nullptr,true);
    CHECK(card.canvas.empty() && card.hits.pieces.empty());
    std::puts("dev_window_pub_trials: PASS");
    return 0;
}
